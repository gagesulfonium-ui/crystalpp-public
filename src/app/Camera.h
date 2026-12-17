// crystal++ — orbit camera with smooth programmatic transitions.
#pragma once

#include "core/Math.h"

namespace cx {

class Camera {
public:
    void SetViewport(int widthPixels, int heightPixels, float dpiScale);
    void SetBounds(const Aabb& bounds, bool animate);
    // Updates centre/radius without touching the current view (used when the
    // scene is rebuilt by a parameter change rather than a new document).
    void SetBoundsPassive(const Aabb& bounds);

    // Mouse interaction (positions in physical pixels).
    void Orbit(float dxPixels, float dyPixels);
    void Pan(float dxPixels, float dyPixels);
    void Zoom(float wheelNotches, const Vec2& cursorPixels);
    void Focus(const Vec3& target, float distance, bool animate);

    void ResetView(bool animate);
    void SetAxisView(int axis, bool animate);  // 0 +a, 1 +b, 2 +c, 3 -a, 4 -b, 5 -c
    void OrientAlong(const Vec3& direction, bool animate);  // look from +direction towards target
    void SetIsometric(bool animate);
    void SetOrthographic(bool ortho) {
        ortho_ = ortho;
        RecomputePlanes();
    }
    bool Orthographic() const { return ortho_; }

    void Update(float deltaSeconds);
    bool Animating() const { return animating_; }

    Mat4 ViewMatrix() const;
    Mat4 ProjectionMatrix() const;
    Mat4 ViewProjection() const { return ProjectionMatrix() * ViewMatrix(); }
    Frustum GetFrustum() const { return Frustum::FromMatrix(ViewProjection()); }

    Vec3 Eye() const;
    Vec3 Target() const { return target_; }
    Vec3 Forward() const;
    Vec3 Right() const;
    Vec3 Up() const;
    float Distance() const { return distance_; }
    float Yaw() const { return yaw_; }
    float Pitch() const { return pitch_; }
    float FieldOfView() const { return fovY_; }

    Ray RayFromScreen(const Vec2& pixels) const;
    bool ProjectToScreen(const Vec3& world, Vec2& screenPixels, float* depth = nullptr) const;
    float PixelsPerUnit(const Vec3& world) const;
    float WorldLengthForPixels(float pixels) const;
    float NearPlane() const { return near_; }
    float FarPlane() const { return far_; }
    int ViewportWidth() const { return viewportWidth_; }
    int ViewportHeight() const { return viewportHeight_; }

    void SetFieldOfView(float degrees);

private:
    void RecomputePlanes();
    Vec3 OrbitDirection() const;
    void BeginTransition(const Vec3& target, float yaw, float pitch, float distance);
    void CancelTransition() { animating_ = false; }
    float FitDistance(float radius) const;

    Vec3 target_{0, 0, 0};
    Vec3 sceneCenter_{0, 0, 0};
    float sceneRadius_ = 8.0f;
    float distance_ = 18.0f;
    float yaw_ = 0.62f;
    float pitch_ = 0.38f;
    float fovY_ = 32.0f * kPiF / 180.0f;
    bool ortho_ = false;
    int viewportWidth_ = 1280;
    int viewportHeight_ = 800;
    float dpiScale_ = 1.0f;
    float near_ = 0.05f;
    float far_ = 2000.0f;

    bool animating_ = false;
    float animTime_ = 0.0f;
    float animDuration_ = 0.45f;
    Vec3 fromTarget_{0, 0, 0}, toTarget_{0, 0, 0};
    float fromYaw_ = 0.62f, toYaw_ = 0.62f;
    float fromPitch_ = 0.38f, toPitch_ = 0.38f;
    float fromDistance_ = 18.0f, toDistance_ = 18.0f;
};

}  // namespace cx
