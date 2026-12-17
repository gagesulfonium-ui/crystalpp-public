#include "gfx/Renderer.h"

#include "core/Text.h"
#include "platform/Png.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <vector>

namespace cx::gfx {

namespace {

constexpr float kBoundaryAlpha = 0.26f;

const ElementStyle& StyleForElement(const std::array<ElementStyle, 119>& styles, int z) {
    const int index = (z >= 0 && z < 119) ? z : 0;
    return styles[static_cast<size_t>(index)];
}

void SetEnvironmentUniforms(Shader* shader, const RenderSettings& settings) {
    shader->Set("uEnvTop", settings.envTop);
    shader->Set("uEnvHorizon", settings.envHorizon);
    shader->Set("uEnvBottom", settings.envBottom);
    shader->Set("uEnvAccent", settings.envAccent);
}

void SetBlendMode() {
    glEnable(GL_BLEND);
    if (gl::api.BlendFuncSeparate) {
        gl::api.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    } else {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
}

}  // namespace

// ---------------------------------------------------------------------- helpers
float Renderer::ComputeAtomRadius(const SceneAtom& atom) const {
    const ElementInfo& element = GetElement(atom.z);
    const ElementStyle& style = elementStyles_[(atom.z >= 0 && atom.z < 119) ? static_cast<size_t>(atom.z) : 0];
    float baseRadius = 0.0f;
    if (settings_.style == kStyleSpaceFill) {
        baseRadius = element.vdwRadius;
    } else if (settings_.style == kStylePolyhedral) {
        baseRadius = element.vdwRadius * std::min(settings_.atomScale, 0.20f);
    } else {
        baseRadius = element.vdwRadius * settings_.atomScale;
    }
    return std::max(0.02f, baseRadius * style.radiusScale);
}

Vec3 Renderer::BackgroundFogColor() const {
    switch (settings_.backgroundPreset) {
        case 1: return Vec3(3.80f, 3.92f, 4.08f);  // Publication White
        case 2: return Vec3(0.018f, 0.042f, 0.078f);  // Sapphire Studio
        case 3: return Vec3(0.040f, 0.036f, 0.032f);  // Warm Gallery
        case 4: return Vec3(3.30f, 3.16f, 2.88f);     // Lab Parchment
        default: return Vec3(0.028f, 0.038f, 0.052f); // Obsidian Studio
    }
}

// ---------------------------------------------------------------------- frame
void Renderer::Render(const Camera& camera, float timeSeconds) {
    if (!initialized_) return;
    elapsed_ = timeSeconds;
    double measured = 0.0;
    if (sceneTimer_.Poll(measured)) stats_.gpuSceneMs = measured;
    if (postTimer_.Poll(measured)) stats_.gpuPostMs = measured;

    EnsureTargets(width_, height_);
    if (!sceneFbo_.valid() || !ldrFbo_.valid()) return;

    const bool transparentGems = settings_.gemShading && atomInstanceCount_ <= 4096;
    const Vec3 eye = camera.Eye();
    const bool needGemResort =
        transparentGems && (atomBuffersDirty_ || !gemSortedUploaded_ || LengthSq(eye - lastSortEye_) > 1e-6f);
    if (needGemResort) {
        sortedAtoms_ = atomInstances_;
        std::sort(sortedAtoms_.begin(), sortedAtoms_.end(), [&eye](const AtomInstance& a, const AtomInstance& b) {
            return LengthSq(a.position - eye) > LengthSq(b.position - eye);
        });
        if (!sortedAtoms_.empty()) {
            atomBuffer_.Upload(sortedAtoms_.data(), sortedAtoms_.size() * sizeof(AtomInstance), GL_DYNAMIC_DRAW);
        }
        if (!boundaryInstances_.empty()) {
            sortedBoundary_ = boundaryInstances_;
            std::sort(sortedBoundary_.begin(), sortedBoundary_.end(),
                      [&eye](const AtomInstance& a, const AtomInstance& b) {
                          return LengthSq(a.position - eye) > LengthSq(b.position - eye);
                      });
            boundaryBuffer_.Upload(sortedBoundary_.data(), sortedBoundary_.size() * sizeof(AtomInstance),
                                   GL_DYNAMIC_DRAW);
        }
        lastSortEye_ = eye;
        gemSortedUploaded_ = true;
        atomBuffersDirty_ = false;
    } else if (!transparentGems && (atomBuffersDirty_ || gemSortedUploaded_)) {
        if (!atomInstances_.empty()) {
            atomBuffer_.Upload(atomInstances_.data(), atomInstances_.size() * sizeof(AtomInstance),
                               GL_DYNAMIC_DRAW);
        }
        if (!boundaryInstances_.empty()) {
            boundaryBuffer_.Upload(boundaryInstances_.data(),
                                   boundaryInstances_.size() * sizeof(AtomInstance), GL_DYNAMIC_DRAW);
        }
        gemSortedUploaded_ = false;
        atomBuffersDirty_ = false;
    }
    if (bondBuffersDirty_) {
        if (!bondInstances_.empty())
            bondBuffer_.Upload(bondInstances_.data(), bondInstances_.size() * sizeof(BondInstance), GL_DYNAMIC_DRAW);
        bondBuffersDirty_ = false;
    }
    if (polyBuffersDirty_) {
        if (!polyVertices_.empty())
            polyBuffer_.Upload(polyVertices_.data(), polyVertices_.size() * sizeof(PolyVertex), GL_STATIC_DRAW);
        polyBuffersDirty_ = false;
    }
    if (planeBuffersDirty_) {
        if (!planeVertices_.empty())
            planeBuffer_.Upload(planeVertices_.data(), planeVertices_.size() * sizeof(PlaneVertex), GL_DYNAMIC_DRAW);
        planeBuffersDirty_ = false;
    }
    RebuildDecorationsIfNeeded();
    gl::api.BindBufferBase(GL_UNIFORM_BUFFER, 0, materialUBO_.id());

    const auto start = std::chrono::steady_clock::now();
    drawCalls_ = 0;

    sceneFbo_.Bind();
    glViewport(0, 0, width_, height_);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, transparentPass_ ? 0.0f : 1.0f);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    sceneTimer_.Begin();
    RenderBackground(camera, timeSeconds);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    if (hasScene_) {
        const bool transparentAtoms = settings_.gemShading && atomInstanceCount_ <= 4096;
        if (!transparentAtoms) RenderAtoms(camera, timeSeconds, atomInstanceCount_, false);
        if (settings_.showBonds && bondInstanceCount_ > 0) RenderBonds(camera, timeSeconds);
        if (!transparentAtoms && settings_.showBoundaryAtoms && boundaryInstanceCount_ > 0)
            RenderAtoms(camera, timeSeconds, boundaryInstanceCount_, true);
        if (polyVertexCount_ > 0) RenderPolyhedra(camera, timeSeconds);
        if (planeVertexCount_ > 0) RenderLatticePlanes(camera);
        if (transparentAtoms) {
            RenderAtoms(camera, timeSeconds, atomInstanceCount_, false);
            if (settings_.showBoundaryAtoms && boundaryInstanceCount_ > 0)
                RenderAtoms(camera, timeSeconds, boundaryInstanceCount_, true);
        }
    }
    if (sceneLineCount_ > 0) RenderDecorations(camera, sceneLineCount_, false);
    if (overlayLineCount_ > 0) RenderDecorations(camera, overlayLineCount_, true);
    sceneTimer_.End();

    const auto geometryDone = std::chrono::steady_clock::now();
    RenderPost(camera, timeSeconds);
    const auto postDone = std::chrono::steady_clock::now();

    stats_.cpuSceneMs = std::chrono::duration<double, std::milli>(geometryDone - start).count();
    stats_.cpuPostMs = std::chrono::duration<double, std::milli>(postDone - geometryDone).count();
    stats_.drawCalls = drawCalls_;
    stats_.atomInstances = atomInstanceCount_;
    stats_.boundaryInstances = boundaryInstanceCount_;
    stats_.bondInstances = bondInstanceCount_;
    stats_.polyTriangles = polyVertexCount_ / 3;
    stats_.lineInstances = sceneLineCount_ + overlayLineCount_;
    stats_.gpuBytes = gpuBytes_;
    stats_.width = width_;
    stats_.height = height_;
    stats_.msaa = sceneFbo_.samples();
}

void Renderer::RenderBackground(const Camera& camera, float time) {
    if (transparentPass_) return;  // framebuffer already cleared to transparent alpha=0
    Shader* shader = shaders_.Get("background");
    if (!shader || !shader->valid()) return;
    Mat4 inverseViewProj;
    if (!camera.ViewProjection().Inverse(inverseViewProj)) return;
    shader->Bind();
    shader->Set("uInvViewProj", inverseViewProj);
    shader->Set("uCameraPos", camera.Eye());
    shader->Set("uViewport", Vec2(static_cast<float>(width_), static_cast<float>(height_)));
    shader->Set("uTime", time);
    shader->Set("uFloorY", floorY_);
    shader->Set("uFloorRadius", std::max(12.0f, sceneRadius_ * 2.6f));
    shader->Set("uSceneCenter", sceneCenter_);
    shader->Set("uSceneRadius", sceneRadius_);
    shader->Set("uBgIntensity", settings_.backgroundIntensity);
    shader->Set("uVignette", settings_.vignette * 0.75f);
    shader->Set("uFloorGrid", settings_.floorGrid);
    shader->Set("uFloorShadow", settings_.floorShadow);
    shader->Set("uHazeStrength", settings_.haze);
    shader->Set("uGemBackground", settings_.gemShading ? 1 : 0);
    shader->Set("uBgPreset", settings_.backgroundPreset);
    shader->Set("uTransparentBg", 0);
    SetEnvironmentUniforms(shader, settings_);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    gl::api.BindVertexArray(fullscreenVAO_.id());
    gl::api.DrawArrays(GL_TRIANGLES, 0, 3);
    ++drawCalls_;
}

void Renderer::RenderAtoms(const Camera& camera, float time, int count, bool boundary) {
    if (count <= 0) return;
    Shader* shader = shaders_.Get("gem");
    if (!shader || !shader->valid()) return;
    Mat4 inverseViewProj;
    if (!camera.ViewProjection().Inverse(inverseViewProj)) return;
    const float centerDist = Length(camera.Eye() - sceneCenter_);
    const float depthRef = std::max(0.5f, centerDist - sceneRadius_ * 0.75f);
    const float depthSpan = std::max(2.0f, sceneRadius_ * 2.4f);

    shader->Bind();
    shader->Set("uViewProj", camera.ViewProjection());
    shader->Set("uInvViewProj", inverseViewProj);
    shader->Set("uCameraPos", camera.Eye());
    shader->Set("uCameraRight", camera.Right());
    shader->Set("uCameraUp", camera.Up());
    shader->Set("uViewport", Vec2(static_cast<float>(width_), static_cast<float>(height_)));
    shader->Set("uPixelAngle",
                2.0f * std::tan(camera.FieldOfView() * 0.5f) / static_cast<float>(std::max(1, height_)));
    shader->Set("uTime", time);
    shader->Set("uAtomScale", 1.0f);
    shader->Set("uMinPixelRadius", settings_.atomMinPixels);
    shader->Set("uClipEnabled", settings_.clipEnabled ? 1 : 0);
    shader->Set("uClipPlane", settings_.clipPlane);
    shader->Set("uClipThickness", settings_.clipThickness);
    const bool transparentGems = settings_.gemShading && atomInstanceCount_ <= 4096;
    shader->Set("uGemPolish", settings_.gemPolish);
    shader->Set("uGemShading", settings_.gemShading ? 1 : 0);
    shader->Set("uGemTransparent", transparentGems ? 1 : 0);
    shader->Set("uRefractionStrength", settings_.refraction);
    shader->Set("uBoundaryAlpha", kBoundaryAlpha);
    shader->Set("uSelectionColor", settings_.selectionColor);
    shader->Set("uHoverColor", settings_.hoverColor);
    shader->Set("uAnchorColor", settings_.anchorColor);
    shader->Set("uAtmosphere", settings_.haze);
    shader->Set("uDepthCue", transparentPass_ ? 0.0f : settings_.depthCue);
    shader->Set("uFogColor", BackgroundFogColor());
    shader->Set("uDepthRef", depthRef);
    shader->Set("uDepthSpan", depthSpan);
    shader->Set("uLightBg", IsLightBackground() ? 1 : 0);
    SetEnvironmentUniforms(shader, settings_);

    SetBlendMode();
    if (boundary) {
        glDepthMask(GL_FALSE);
        gl::api.BindVertexArray(boundaryVAO_.id());
        gl::api.DrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, count);
        glDepthMask(GL_TRUE);
    } else {
        glDepthMask(transparentGems ? GL_FALSE : GL_TRUE);
        gl::api.BindVertexArray(atomVAO_.id());
        gl::api.DrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, count);
        glDepthMask(GL_TRUE);
    }
    glDisable(GL_BLEND);
    ++drawCalls_;
}

void Renderer::RenderBonds(const Camera& camera, float time) {
    Shader* shader = shaders_.Get("bond");
    if (!shader || !shader->valid()) return;
    const float centerDist = Length(camera.Eye() - sceneCenter_);
    const float depthRef = std::max(0.5f, centerDist - sceneRadius_ * 0.75f);
    const float depthSpan = std::max(2.0f, sceneRadius_ * 2.4f);

    shader->Bind();
    shader->Set("uViewProj", camera.ViewProjection());
    shader->Set("uCameraPos", camera.Eye());
    shader->Set("uCameraRight", camera.Right());
    shader->Set("uCameraUp", camera.Up());
    shader->Set("uViewport", Vec2(static_cast<float>(width_), static_cast<float>(height_)));
    shader->Set("uBondScale", 1.0f);
    shader->Set("uMinPixels", 0.65f);
    shader->Set("uBondSaturation", 0.95f);
    shader->Set("uBoundaryAlpha", kBoundaryAlpha);
    shader->Set("uTime", time);
    shader->Set("uNeutralColor", IsLightBackground() ? Vec3(0.30f, 0.34f, 0.40f) : Vec3(0.52f, 0.55f, 0.60f));
    shader->Set("uColorByElement", settings_.bondColorMode == 0 ? 1 : 0);
    shader->Set("uClipEnabled", settings_.clipEnabled ? 1 : 0);
    shader->Set("uClipPlane", settings_.clipPlane);
    shader->Set("uClipThickness", settings_.clipThickness);
    shader->Set("uDepthCue", transparentPass_ ? 0.0f : settings_.depthCue);
    shader->Set("uFogColor", BackgroundFogColor());
    shader->Set("uDepthRef", depthRef);
    shader->Set("uDepthSpan", depthSpan);
    shader->Set("uLightBg", IsLightBackground() ? 1 : 0);
    SetEnvironmentUniforms(shader, settings_);
    SetBlendMode();
    glDepthMask(GL_FALSE);
    gl::api.BindVertexArray(bondVAO_.id());
    gl::api.DrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, bondInstanceCount_);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    ++drawCalls_;
}

void Renderer::RenderPolyhedra(const Camera& camera, float time) {
    if (polyVertexCount_ <= 0) return;
    Shader* shader = shaders_.Get("poly");
    if (!shader || !shader->valid()) return;
    const float centerDist = Length(camera.Eye() - sceneCenter_);
    const float depthRef = std::max(0.5f, centerDist - sceneRadius_ * 0.75f);
    const float depthSpan = std::max(2.0f, sceneRadius_ * 2.4f);

    shader->Bind();
    shader->Set("uViewProj", camera.ViewProjection());
    shader->Set("uCameraPos", camera.Eye());
    shader->Set("uTime", time);
    shader->Set("uPolyAlpha", settings_.polyhedronAlpha);
    shader->Set("uClipEnabled", settings_.clipEnabled ? 1 : 0);
    shader->Set("uClipPlane", settings_.clipPlane);
    shader->Set("uClipThickness", settings_.clipThickness);
    shader->Set("uDepthCue", transparentPass_ ? 0.0f : settings_.depthCue);
    shader->Set("uFogColor", BackgroundFogColor());
    shader->Set("uDepthRef", depthRef);
    shader->Set("uDepthSpan", depthSpan);
    shader->Set("uLightBg", IsLightBackground() ? 1 : 0);
    SetEnvironmentUniforms(shader, settings_);
    SetBlendMode();
    glDepthMask(GL_FALSE);
    gl::api.BindVertexArray(polyVAO_.id());
    gl::api.DrawArrays(GL_TRIANGLES, 0, polyVertexCount_);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    ++drawCalls_;
}

void Renderer::RenderLatticePlanes(const Camera& camera) {
    if (planeVertexCount_ <= 0) return;
    Shader* shader = shaders_.Get("plane");
    if (!shader || !shader->valid()) return;
    shader->Bind();
    shader->Set("uViewProj", camera.ViewProjection());
    shader->Set("uCameraPos", camera.Eye());
    shader->Set("uLightBg", IsLightBackground() ? 1 : 0);
    SetBlendMode();
    glDepthMask(GL_FALSE);
    gl::api.BindVertexArray(planeVAO_.id());
    gl::api.DrawArrays(GL_TRIANGLES, 0, planeVertexCount_);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    ++drawCalls_;
}

void Renderer::RenderDecorations(const Camera& camera, int count, bool overlay) {
    if (count <= 0) return;
    Shader* shader = shaders_.Get("line");
    if (!shader || !shader->valid()) return;
    shader->Bind();
    shader->Set("uViewProj", camera.ViewProjection());
    shader->Set("uViewport", Vec2(static_cast<float>(width_), static_cast<float>(height_)));
    shader->Set("uDepthBias", overlay ? 0.0f : -0.00035f);
    shader->Set("uGlowStrength", (overlay && !IsLightBackground()) ? 1.0f : 0.10f);

    gl::VertexArray& vao = overlay ? overlayLineVAO_ : lineVAO_;
    SetBlendMode();
    glDepthMask(GL_FALSE);
    if (overlay) {
        glDisable(GL_DEPTH_TEST);
    } else {
        glEnable(GL_DEPTH_TEST);
    }
    gl::api.BindVertexArray(vao.id());
    gl::api.DrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(count));
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    ++drawCalls_;
}

void Renderer::RenderPost(const Camera& camera, float time) {
    sceneFbo_.Resolve();
    postTimer_.Begin();

    const bool aoEnabled = settings_.ambientOcclusion && settings_.quality >= 1 && !transparentPass_;
    if (aoEnabled && aoFbo_.valid() && aoBlurFbo_.valid()) {
        Shader* ssao = shaders_.Get("ssao");
        Mat4 inverseProjection;
        const bool haveInverse = camera.ProjectionMatrix().Inverse(inverseProjection);
        if (ssao && ssao->valid() && haveInverse) {
            aoFbo_.Bind();
            glViewport(0, 0, aoFbo_.width(), aoFbo_.height());
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_BLEND);
            ssao->Bind();
            ssao->Set("uDepth", 0);
            ssao->Set("uInvProjection", inverseProjection);
            ssao->Set("uProjection", camera.ProjectionMatrix());
            ssao->Set("uTexel", Vec2(1.0f / static_cast<float>(aoFbo_.width()),
                                     1.0f / static_cast<float>(aoFbo_.height())));
            ssao->Set("uViewport", Vec2(static_cast<float>(aoFbo_.width()),
                                        static_cast<float>(aoFbo_.height())));
            ssao->Set("uRadius", std::max(0.8f, sceneRadius_ * 0.035f));
            ssao->Set("uBias", 0.02f);
            ssao->Set("uIntensity", 1.15f);
            ssao->Set("uSamples", settings_.quality >= 2 ? 16 : 8);
            ssao->Set("uFar", camera.FarPlane());
            gl::api.ActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, sceneFbo_.depthTexture());
            gl::api.BindVertexArray(fullscreenVAO_.id());
            gl::api.DrawArrays(GL_TRIANGLES, 0, 3);
            ++drawCalls_;

            Shader* blur = shaders_.Get("ao_blur");
            if (blur && blur->valid()) {
                aoBlurFbo_.Bind();
                glViewport(0, 0, aoBlurFbo_.width(), aoBlurFbo_.height());
                blur->Bind();
                blur->Set("uSource", 0);
                blur->Set("uDepth", 1);
                blur->Set("uTexel", Vec2(1.0f / static_cast<float>(aoBlurFbo_.width()),
                                         1.0f / static_cast<float>(aoBlurFbo_.height())));
                gl::api.ActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, aoFbo_.colorTexture());
                gl::api.ActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, sceneFbo_.depthTexture());
                gl::api.BindVertexArray(fullscreenVAO_.id());
                gl::api.DrawArrays(GL_TRIANGLES, 0, 3);
                ++drawCalls_;
            }
        }
    }

    const bool bloomEnabled = settings_.bloom && settings_.bloomStrength > 0.001f && !transparentPass_;
    if (bloomEnabled) {
        Shader* down = shaders_.Get("bloom_down");
        Shader* up = shaders_.Get("bloom_up");
        if (down && down->valid() && up && up->valid()) {
            GLuint source = sceneFbo_.colorTexture();
            int sourceWidth = width_;
            int sourceHeight = height_;
            for (int i = 0; i < 4; ++i) {
                if (!bloomFbos_[i].valid()) break;
                bloomFbos_[i].Bind();
                glViewport(0, 0, bloomWidths_[i], bloomHeights_[i]);
                glDisable(GL_DEPTH_TEST);
                glDisable(GL_BLEND);
                down->Bind();
                down->Set("uSource", 0);
                down->Set("uTexel", Vec2(1.0f / static_cast<float>(sourceWidth),
                                         1.0f / static_cast<float>(sourceHeight)));
                down->Set("uThreshold", i == 0 ? 1.0f : 0.0f);
                down->Set("uKnee", i == 0 ? 0.5f : 0.02f);
                gl::api.ActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, source);
                gl::api.BindVertexArray(fullscreenVAO_.id());
                gl::api.DrawArrays(GL_TRIANGLES, 0, 3);
                ++drawCalls_;
                source = bloomFbos_[i].colorTexture();
                sourceWidth = bloomWidths_[i];
                sourceHeight = bloomHeights_[i];
            }
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE);
            for (int i = 2; i >= 0; --i) {
                bloomFbos_[i].Bind();
                glViewport(0, 0, bloomWidths_[i], bloomHeights_[i]);
                up->Bind();
                up->Set("uSource", 0);
                up->Set("uTexel", Vec2(1.0f / static_cast<float>(bloomWidths_[i + 1]),
                                       1.0f / static_cast<float>(bloomHeights_[i + 1])));
                gl::api.ActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, bloomFbos_[i + 1].colorTexture());
                gl::api.BindVertexArray(fullscreenVAO_.id());
                gl::api.DrawArrays(GL_TRIANGLES, 0, 3);
                ++drawCalls_;
            }
            glDisable(GL_BLEND);
        }
    }

    Shader* composite = shaders_.Get("composite");
    if (!composite || !composite->valid()) {
        postTimer_.End();
        return;
    }
    ldrFbo_.Bind();
    glViewport(0, 0, width_, height_);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    composite->Bind();
    composite->Set("uHdr", 0);
    composite->Set("uBloom", 1);
    composite->Set("uAo", 2);
    composite->Set("uViewport", Vec2(static_cast<float>(width_), static_cast<float>(height_)));
    composite->Set("uExposure", settings_.exposure);
    composite->Set("uBloomStrength", bloomEnabled ? settings_.bloomStrength : 0.0f);
    composite->Set("uAoStrength", aoEnabled ? settings_.aoStrength : 0.0f);
    composite->Set("uVignette", settings_.vignette);
    composite->Set("uGrain", settings_.grain);
    composite->Set("uSaturation", settings_.saturation);
    composite->Set("uContrast", settings_.contrast);
    composite->Set("uTime", time);
    composite->Set("uGradeShadow", Vec3(0.95f, 0.985f, 1.035f));
    composite->Set("uGradeHighlight", Vec3(1.030f, 1.005f, 0.970f));
    composite->Set("uLightBg", IsLightBackground() ? 1 : 0);
    composite->Set("uTransparentBg", transparentPass_ ? 1 : 0);

    gl::api.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneFbo_.colorTexture());
    gl::api.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, (bloomEnabled && bloomFbos_[0].valid()) ? bloomFbos_[0].colorTexture()
                                                                         : blackTexture_.id());
    gl::api.ActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, (aoEnabled && aoBlurFbo_.valid()) ? aoBlurFbo_.colorTexture()
                                                                   : whiteTexture_.id());
    gl::api.BindVertexArray(fullscreenVAO_.id());
    gl::api.DrawArrays(GL_TRIANGLES, 0, 3);
    ++drawCalls_;
    postTimer_.End();
}

void Renderer::Present(int x, int y, int width, int height, int windowHeight) {
    gl::api.BindFramebuffer(GL_FRAMEBUFFER, 0);
    PresentTo(x, y, width, height, windowHeight);
}

void Renderer::PresentTo(int x, int y, int width, int height, int windowHeight) {
    if (!initialized_ || !ldrFbo_.valid() || !ldrFbo_.colorTexture()) return;
    const int glY = windowHeight - (y + height);
    glViewport(x, glY, width, height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    Shader* blit = shaders_.Get("blit");
    if (!blit || !blit->valid()) return;
    blit->Bind();
    blit->Set("uSource", 0);
    blit->Set("uTexel", Vec2(1.0f / static_cast<float>(width_), 1.0f / static_cast<float>(height_)));
    blit->Set("uSharpen", settings_.sharpness);
    gl::api.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, ldrFbo_.colorTexture());
    gl::api.BindVertexArray(fullscreenVAO_.id());
    gl::api.DrawArrays(GL_TRIANGLES, 0, 3);
    ++drawCalls_;
}

int Renderer::PickAtom(const Camera& camera, const Vec2& mousePixels, float* hitDistance) const {
    if (!hasScene_) return -1;
    const Ray ray = camera.RayFromScreen(mousePixels);
    float best = std::numeric_limits<float>::max();
    int bestIndex = -1;
    for (size_t i = 0; i < scene_.atoms.size(); ++i) {
        const int group = sceneGroup_[i];
        if (group == 1 && !settings_.showBoundaryAtoms) continue;
        const int instanceIndex = sceneInstanceIndex_[i];
        if (instanceIndex < 0) continue;
        const Vec3 center = scene_.atoms[i].pos;
        if (settings_.clipEnabled) {
            const float sd = Dot(center, settings_.clipPlane.xyz()) - settings_.clipPlane.w;
            const bool clipped =
                settings_.clipThickness > 0.001f ? (std::fabs(sd) > settings_.clipThickness * 0.5f) : (sd > 0.0f);
            if (clipped) continue;
        }
        const float radius = (group == 1) ? boundaryInstances_[static_cast<size_t>(instanceIndex)].radius
                                          : atomInstances_[static_cast<size_t>(instanceIndex)].radius;
        const float t = Dot(center - ray.origin, ray.dir);
        if (t <= 0.0f) continue;
        const Vec3 closest = ray.origin + ray.dir * t;
        const float d2 = LengthSq(closest - center);
        if (d2 > radius * radius) continue;
        const float hit = t - std::sqrt(std::max(0.0f, radius * radius - d2));
        if (hit > 0.0f && hit < best) {
            best = hit;
            bestIndex = static_cast<int>(i);
        }
    }
    if (hitDistance) *hitDistance = bestIndex >= 0 ? best : 0.0f;
    return bestIndex;
}

GLuint Renderer::ResultTexture() const { return ldrFbo_.colorTexture(); }

bool Renderer::ReloadShaders(std::string* error) {
    std::string reloadError;
    const bool ok = shaders_.ReloadAll(&reloadError);
    if (!ok) {
        shaderError_ = reloadError;
        if (error) *error = reloadError;
    } else {
        shaderError_.clear();
    }
    return ok;
}

// ---------------------------------------------------------------------- cached decorations
void Renderer::RebuildDecorationsIfNeeded() {
    if (!decorationsDirty_) return;
    decorationsDirty_ = false;
    sceneLines_.clear();
    overlayLines_.clear();

    const bool lightBg = IsLightBackground();
    const auto addLine = [](std::vector<LineInstance>& out, const Vec3& a, const Vec3& b, float width,
                            const Color& ca, const Color& cb, uint32_t flags = 0, uint32_t dashCount = 0,
                            uint32_t dashDuty = 62) {
        LineInstance line;
        line.a = a;
        line.widthPx = width;
        line.b = b;
        line.colorA = Vec4(ca.r, ca.g, ca.b, ca.a);
        line.colorB = Vec4(cb.r, cb.g, cb.b, cb.a);
        line.flags = flags;
        line.dashCount = dashCount;
        line.dashDuty = dashDuty;
        out.push_back(line);
    };

    if (cellValid_ && settings_.showCell) {
        const DVec3 blockCenter =
            cell_.ToCart(DVec3(supercell_.x * 0.5, supercell_.y * 0.5, supercell_.z * 0.5));
        const auto world = [&](double fx, double fy, double fz) {
            const DVec3 p = cell_.ToCart(DVec3(fx, fy, fz)) - blockCenter;
            return Vec3(static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z));
        };
        const int totalCells = supercell_.x * supercell_.y * supercell_.z;
        const bool drawInterior = totalCells <= 27 && totalCells > 1;
        if (drawInterior && settings_.showSubcellLines) {
            for (int cz = 0; cz < supercell_.z; ++cz) {
                for (int cy = 0; cy < supercell_.y; ++cy) {
                    for (int cx = 0; cx < supercell_.x; ++cx) {
                        const bool primary = (cx == 0 && cy == 0 && cz == 0);
                        const Color color = lightBg
                                                ? (primary ? Color(0.18f, 0.24f, 0.32f, 0.30f)
                                                           : Color(0.24f, 0.30f, 0.38f, 0.13f))
                                                : (primary ? Color(0.50f, 0.56f, 0.64f, 0.22f)
                                                           : Color(0.44f, 0.50f, 0.58f, 0.075f));
                        const float width = primary ? 1.1f : 0.8f;
                        const double x0 = cx, x1 = cx + 1.0, y0 = cy, y1 = cy + 1.0, z0 = cz, z1 = cz + 1.0;
                        const Vec3 c000 = world(x0, y0, z0), c100 = world(x1, y0, z0);
                        const Vec3 c010 = world(x0, y1, z0), c110 = world(x1, y1, z0);
                        const Vec3 c001 = world(x0, y0, z1), c101 = world(x1, y0, z1);
                        const Vec3 c011 = world(x0, y1, z1), c111 = world(x1, y1, z1);
                        addLine(sceneLines_, c000, c100, width, color, color);
                        addLine(sceneLines_, c100, c110, width, color, color);
                        addLine(sceneLines_, c110, c010, width, color, color);
                        addLine(sceneLines_, c010, c000, width, color, color);
                        addLine(sceneLines_, c001, c101, width, color, color);
                        addLine(sceneLines_, c101, c111, width, color, color);
                        addLine(sceneLines_, c111, c011, width, color, color);
                        addLine(sceneLines_, c011, c001, width, color, color);
                        addLine(sceneLines_, c000, c001, width, color, color);
                        addLine(sceneLines_, c100, c101, width, color, color);
                        addLine(sceneLines_, c110, c111, width, color, color);
                        addLine(sceneLines_, c010, c011, width, color, color);
                    }
                }
            }
        }
        const double nx = supercell_.x, ny = supercell_.y, nz = supercell_.z;
        const Color outer = lightBg ? Color(0.14f, 0.19f, 0.26f, totalCells > 1 ? 0.54f : 0.68f)
                                    : Color(0.56f, 0.63f, 0.72f, totalCells > 1 ? 0.38f : 0.48f);
        const float outerWidth = totalCells > 1 ? 1.25f : 1.4f;
        const Vec3 o000 = world(0, 0, 0), o100 = world(nx, 0, 0), o010 = world(0, ny, 0), o110 = world(nx, ny, 0);
        const Vec3 o001 = world(0, 0, nz), o101 = world(nx, 0, nz), o011 = world(0, ny, nz), o111 = world(nx, ny, nz);
        addLine(overlayLines_, o000, o100, outerWidth, outer, outer);
        addLine(overlayLines_, o100, o110, outerWidth, outer, outer);
        addLine(overlayLines_, o110, o010, outerWidth, outer, outer);
        addLine(overlayLines_, o010, o000, outerWidth, outer, outer);
        addLine(overlayLines_, o001, o101, outerWidth, outer, outer);
        addLine(overlayLines_, o101, o111, outerWidth, outer, outer);
        addLine(overlayLines_, o111, o011, outerWidth, outer, outer);
        addLine(overlayLines_, o011, o001, outerWidth, outer, outer);
        addLine(overlayLines_, o000, o001, outerWidth, outer, outer);
        addLine(overlayLines_, o100, o101, outerWidth, outer, outer);
        addLine(overlayLines_, o110, o111, outerWidth, outer, outer);
        addLine(overlayLines_, o010, o011, outerWidth, outer, outer);
    }

    if (cellValid_ && settings_.showAxes) {
        const DVec3 blockCenter =
            cell_.ToCart(DVec3(supercell_.x * 0.5, supercell_.y * 0.5, supercell_.z * 0.5));
        const DVec3 origin = cell_.ToCart(DVec3(0, 0, 0)) - blockCenter;
        const DVec3 axes[3] = {cell_.av * 0.62, cell_.bv * 0.62, cell_.cv * 0.62};
        const Color colors[3] = {
            lightBg ? Color(0.76f, 0.22f, 0.24f, 0.92f) : Color(0.78f, 0.46f, 0.46f, 0.85f),
            lightBg ? Color(0.18f, 0.56f, 0.28f, 0.92f) : Color(0.50f, 0.72f, 0.56f, 0.85f),
            lightBg ? Color(0.20f, 0.42f, 0.76f, 0.92f) : Color(0.52f, 0.64f, 0.80f, 0.85f),
        };
        for (int axis = 0; axis < 3; ++axis) {
            const Vec3 start(static_cast<float>(origin.x), static_cast<float>(origin.y),
                             static_cast<float>(origin.z));
            const Vec3 end = start + Vec3(static_cast<float>(axes[axis].x), static_cast<float>(axes[axis].y),
                                          static_cast<float>(axes[axis].z));
            addLine(sceneLines_, start, end, 1.45f, colors[axis], colors[axis], 0);
            // World-space 4-fin arrowhead (independent of camera angle -> zero per-frame rebuild).
            const Vec3 dir = Normalize(end - start);
            const Vec3 ref = std::fabs(dir.y) < 0.9f ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
            const Vec3 u = Normalize(Cross(dir, ref));
            const Vec3 v = Cross(dir, u);
            const float head = std::min(0.28f, Length(end - start) * 0.24f);
            const Vec3 back = end - dir * head;
            const float fin = head * 0.48f;
            addLine(sceneLines_, end, back + u * fin, 1.2f, colors[axis], colors[axis]);
            addLine(sceneLines_, end, back - u * fin, 1.2f, colors[axis], colors[axis]);
            addLine(sceneLines_, end, back + v * fin, 1.2f, colors[axis], colors[axis]);
            addLine(sceneLines_, end, back - v * fin, 1.2f, colors[axis], colors[axis]);
        }
    }

    if (!scene_.polyhedra.empty() && settings_.showPolyhedronEdges) {
        for (const ScenePolyhedron& poly : scene_.polyhedra) {
            const Color edgeColor = StyleForElement(elementStyles_, poly.centerZ).color;
            const Color neutral = lightBg ? Lerp(edgeColor, Color(0.14f, 0.16f, 0.20f, 1.0f), 0.55f)
                                          : Lerp(edgeColor, Color(0.26f, 0.30f, 0.35f, 1.0f), 0.65f);
            const Color col = neutral.WithAlpha(lightBg ? 0.52f : 0.40f);
            for (size_t e = 0; e + 1 < poly.edges.size(); e += 2) {
                const uint32_t i0 = poly.edges[e];
                const uint32_t i1 = poly.edges[e + 1];
                if (i0 >= poly.vertices.size() || i1 >= poly.vertices.size()) continue;
                addLine(sceneLines_, poly.vertices[i0], poly.vertices[i1], 0.85f, col, col);
            }
        }
    }

    // Crisp perimeter outlines around Miller lattice planes (hkl).
    for (const LatticePlaneMesh& plane : latticePlanes_) {
        if (plane.polygon.size() < 3) continue;
        const Color border = plane.color.WithAlpha(std::min(1.0f, plane.color.a + 0.52f));
        for (size_t i = 0; i < plane.polygon.size(); ++i) {
            const Vec3& a = plane.polygon[i];
            const Vec3& b = plane.polygon[(i + 1) % plane.polygon.size()];
            addLine(sceneLines_, a, b, 1.6f, border, border);
        }
    }

    for (const TopologySegment& segment : topologySegments_) {
        const Color underlay = lightBg ? Color(1.0f, 1.0f, 1.0f, 0.55f) : Color(0.01f, 0.015f, 0.02f, 0.45f);
        addLine(overlayLines_, segment.a, segment.b, 3.6f, underlay, underlay, 0u);
        addLine(overlayLines_, segment.a, segment.b, 2.0f, segment.color, segment.color, 0u);
    }
    if (topologyTrace_.size() >= 2) {
        const Color traceColor = lightBg ? Color(0.06f, 0.52f, 0.66f, 0.98f) : Color(0.46f, 0.90f, 0.96f, 0.96f);
        const Color traceUnder = lightBg ? Color(1.0f, 1.0f, 1.0f, 0.65f) : Color(0.015f, 0.020f, 0.025f, 0.55f);
        const size_t count = topologyTrace_.size();
        const size_t segmentCount = topologyTraceLoop_ ? count : count - 1;
        for (size_t i = 0; i < segmentCount; ++i) {
            const Vec3& a = topologyTrace_[i];
            const Vec3& b = topologyTrace_[(i + 1) % count];
            addLine(overlayLines_, a, b, 4.4f, traceUnder, traceUnder, 0u);
            addLine(overlayLines_, a, b, 2.6f, traceColor, traceColor, 0u);
        }
    }
    if (settings_.showMeasurements) {
        for (const MeasureVisual& measure : measurements_) {
            const Color gold = lightBg
                                   ? (measure.pending ? Color(0.76f, 0.46f, 0.06f, 0.65f)
                                                      : Color(0.78f, 0.48f, 0.05f, 0.98f))
                                   : (measure.pending ? Color(1.0f, 0.78f, 0.34f, 0.55f)
                                                      : Color(1.0f, 0.80f, 0.36f, 0.98f));
            const Color underlay = lightBg ? Color(1.0f, 1.0f, 1.0f, 0.65f)
                                           : Color(0.015f, 0.020f, 0.025f, measure.pending ? 0.35f : 0.55f);
            if (measure.kind == 0) {
                addLine(overlayLines_, measure.a, measure.b, 4.2f, underlay, underlay, 0u);
                addLine(overlayLines_, measure.a, measure.b, 2.0f, gold, gold, 1u, 12, 58);
            } else if (measure.kind == 1) {
                addLine(overlayLines_, measure.b, measure.a, 4.2f, underlay, underlay, 0u);
                addLine(overlayLines_, measure.b, measure.c, 4.2f, underlay, underlay, 0u);
                addLine(overlayLines_, measure.b, measure.a, 2.0f, gold, gold, 1u, 12, 58);
                addLine(overlayLines_, measure.b, measure.c, 2.0f, gold, gold, 1u, 12, 58);
                const Vec3 da = Normalize(measure.a - measure.b);
                const Vec3 dc = Normalize(measure.c - measure.b);
                const float lengthA = Length(measure.a - measure.b);
                const float lengthC = Length(measure.c - measure.b);
                const float radius = std::min({lengthA, lengthC, 1.2f}) * 0.42f;
                const float angle = std::acos(Clamp(Dot(da, dc), -1.0f, 1.0f));
                Vec3 axis = Cross(da, dc);
                if (LengthSq(axis) < 1e-6f) axis = Vec3(0, 1, 0);
                axis = Normalize(axis);
                const int segments = 24;
                Vec3 previous = measure.b + da * radius;
                for (int i = 1; i <= segments; ++i) {
                    const float t = static_cast<float>(i) / static_cast<float>(segments);
                    const float theta = angle * t;
                    const Vec3 rotated = da * std::cos(theta) + Cross(axis, da) * std::sin(theta) +
                                         axis * (Dot(axis, da) * (1.0f - std::cos(theta)));
                    const Vec3 point = measure.b + rotated * radius;
                    addLine(overlayLines_, previous, point, 1.6f, gold, gold);
                    previous = point;
                }
            } else {
                // 4-atom dihedral / torsion angle A-B-C-D.
                const Color cyan = lightBg ? Color(0.08f, 0.50f, 0.68f, 0.96f) : Color(0.36f, 0.84f, 0.96f, 0.96f);
                addLine(overlayLines_, measure.a, measure.b, 4.2f, underlay, underlay, 0u);
                addLine(overlayLines_, measure.b, measure.c, 4.6f, underlay, underlay, 0u);
                addLine(overlayLines_, measure.c, measure.d, 4.2f, underlay, underlay, 0u);
                addLine(overlayLines_, measure.a, measure.b, 2.0f, gold, gold, 1u, 10, 60);
                addLine(overlayLines_, measure.b, measure.c, 2.4f, cyan, cyan, 0u);
                addLine(overlayLines_, measure.c, measure.d, 2.0f, gold, gold, 1u, 10, 60);
            }
        }
    }

    sceneLineCount_ = static_cast<int>(sceneLines_.size());
    overlayLineCount_ = static_cast<int>(overlayLines_.size());
    if (sceneLineCount_ > 0) {
        lineBuffer_.Upload(sceneLines_.data(), sceneLines_.size() * sizeof(LineInstance), GL_DYNAMIC_DRAW);
    }
    if (overlayLineCount_ > 0) {
        overlayLineBuffer_.Upload(overlayLines_.data(), overlayLines_.size() * sizeof(LineInstance), GL_DYNAMIC_DRAW);
    }
}

// ---------------------------------------------------------------------- capture
bool Renderer::CaptureHighResolution(const Camera& camera, float timeSeconds, int width, int height,
                                     const std::wstring& path, std::string* error) {
    if (!initialized_) {
        if (error) *error = "renderer not initialized";
        return false;
    }
    GLint maxTexture = 16384;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexture);
    const int targetWidth = std::max(1, std::min(width, static_cast<int>(maxTexture)));
    const int targetHeight = std::max(1, std::min(height, static_cast<int>(maxTexture)));

    const int oldWidth = width_;
    const int oldHeight = height_;
    const int oldSamples = settings_.msaaSamples;
    const size_t pixelCount = static_cast<size_t>(targetWidth) * targetHeight;
    if (pixelCount > 6000000) settings_.msaaSamples = 1;
    else if (pixelCount > 2500000) settings_.msaaSamples = std::min(2, settings_.msaaSamples);

    Camera copy = camera;
    copy.SetViewport(targetWidth, targetHeight, 1.0f);
    CreateTargets(targetWidth, targetHeight);
    if (!ldrFbo_.valid()) {
        settings_.msaaSamples = oldSamples;
        width_ = oldWidth;
        height_ = oldHeight;
        CreateTargets(oldWidth, oldHeight);
        if (error) *error = "cannot allocate capture targets";
        return false;
    }
    transparentPass_ = settings_.transparentExport;
    Render(copy, timeSeconds);
    transparentPass_ = false;

    std::vector<uint8_t> rgba(pixelCount * 4);
    ldrFbo_.Bind();
    gl::api.ReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, targetWidth, targetHeight, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    gl::api.BindFramebuffer(GL_FRAMEBUFFER, 0);

    settings_.msaaSamples = oldSamples;
    width_ = oldWidth;
    height_ = oldHeight;
    CreateTargets(oldWidth, oldHeight);

    std::string saveError;
    const bool ok = platform::SavePng(path, targetWidth, targetHeight, rgba.data(), &saveError);
    if (!ok && error) *error = saveError;
    return ok;
}

}  // namespace cx::gfx
