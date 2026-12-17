#include "app/Camera.h"

#include <algorithm>

namespace cx {

namespace {
constexpr float kMinPitch = -1.5533f;  // ~ -89 degrees
constexpr float kMaxPitch = 1.5533f;
constexpr float kMinDistance = 0.35f;
constexpr float kMaxDistance = 6000.0f;

float EaseInOutCubic(float t) {
    if (t < 0.5f) return 4.0f * t * t * t;
    const float f = -2.0f * t + 2.0f;
    return 1.0f - f * f * f * 0.5f;
}
}  // namespace

void Camera::SetViewport(int widthPixels, int heightPixels, float dpiScale) {
    viewportWidth_ = std::max(1, widthPixels);
    viewportHeight_ = std::max(1, heightPixels);
    dpiScale_ = dpiScale > 0.0f ? dpiScale : 1.0f;
    RecomputePlanes();
}

float Camera::FitDistance(float radius) const {
    const float safeRadius = std::max(radius, 0.35f);
    const float aspect = static_cast<float>(viewportWidth_) / static_cast<float>(std::max(1, viewportHeight_));
    const float halfV = fovY_ * 0.5f;
    const float halfH = std::atan(std::tan(halfV) * aspect);
    const float halfAngle = std::max(0.02f, std::min(halfV, halfH));
    return safeRadius / std::sin(halfAngle) * 1.08f;
}

void Camera::SetBounds(const Aabb& bounds, bool animate) {
    if (!bounds.Valid()) return;
    sceneCenter_ = bounds.Center();
    sceneRadius_ = std::max(0.5f, bounds.Radius());
    const float fit = Clamp(FitDistance(sceneRadius_), kMinDistance, kMaxDistance);
    if (animate) {
        BeginTransition(sceneCenter_, yaw_, pitch_, fit);
    } else {
        CancelTransition();
        target_ = sceneCenter_;
        distance_ = fit;
    }
    RecomputePlanes();
}

void Camera::SetBoundsPassive(const Aabb& bounds) {
    if (!bounds.Valid()) return;
    sceneCenter_ = bounds.Center();
    sceneRadius_ = std::max(0.5f, bounds.Radius());
    RecomputePlanes();
}

void Camera::ResetView(bool animate) {
    const float distance = Clamp(FitDistance(sceneRadius_), kMinDistance, kMaxDistance);
    if (animate) {
        BeginTransition(sceneCenter_, 0.62f, 0.38f, distance);
    } else {
        CancelTransition();
        target_ = sceneCenter_;
        yaw_ = 0.62f;
        pitch_ = 0.38f;
        distance_ = distance;
    }
    RecomputePlanes();
}

void Camera::SetAxisView(int axis, bool animate) {
    float yaw = yaw_;
    float pitch = pitch_;
    switch (axis) {
        case 0: yaw = kPiF * 0.5f; pitch = 0.0f; break;      // +a
        case 1: yaw = kPiF; pitch = 0.0f; break;             // +b
        case 2: yaw = 0.0f; pitch = kMaxPitch; break;        // +c
        case 3: yaw = -kPiF * 0.5f; pitch = 0.0f; break;     // -a
        case 4: yaw = 0.0f; pitch = 0.0f; break;             // -b
        case 5: yaw = 0.0f; pitch = kMinPitch; break;        // -c
        default: return;
    }
    const float distance = Clamp(FitDistance(sceneRadius_), kMinDistance, kMaxDistance);
    if (animate) {
        BeginTransition(sceneCenter_, yaw, pitch, distance);
    } else {
        CancelTransition();
        target_ = sceneCenter_;
        yaw_ = yaw;
        pitch_ = Clamp(pitch, kMinPitch, kMaxPitch);
        distance_ = distance;
        RecomputePlanes();
    }
}

void Camera::SetIsometric(bool animate) {
    const float distance = Clamp(FitDistance(sceneRadius_) * 0.92f, kMinDistance, kMaxDistance);
    if (animate) {
        BeginTransition(sceneCenter_, 0.66f, 0.44f, distance);
    } else {
        CancelTransition();
        target_ = sceneCenter_;
        yaw_ = 0.66f;
        pitch_ = 0.44f;
        distance_ = distance;
        RecomputePlanes();
    }
}

void Camera::OrientAlong(const Vec3& direction, bool animate) {
    const float len = Length(direction);
    if (len < 1e-6f) return;
    const Vec3 d = direction / len;
    const float pitch = Clamp(std::asin(Clamp(d.y, -1.0f, 1.0f)), kMinPitch, kMaxPitch);
    const float yaw = (std::fabs(d.x) < 1e-5f && std::fabs(d.z) < 1e-5f) ? 0.0f : std::atan2(d.x, d.z);
    const float distance = Clamp(FitDistance(sceneRadius_), kMinDistance, kMaxDistance);
    if (animate) {
        BeginTransition(sceneCenter_, yaw, pitch, distance);
    } else {
        CancelTransition();
        target_ = sceneCenter_;
        yaw_ = yaw;
        pitch_ = pitch;
        distance_ = distance;
        RecomputePlanes();
    }
}

void Camera::Focus(const Vec3& target, float distance, bool animate) {
    const float clamped = Clamp(distance, kMinDistance, kMaxDistance);
    if (animate) {
        BeginTransition(target, yaw_, pitch_, clamped);
    } else {
        CancelTransition();
        target_ = target;
        distance_ = clamped;
        RecomputePlanes();
    }
}

void Camera::Orbit(float dxPixels, float dyPixels) {
    CancelTransition();
    const float sensitivity = 0.0072f / std::max(0.5f, dpiScale_);
    yaw_ -= dxPixels * sensitivity;
    pitch_ += dyPixels * sensitivity;
    pitch_ = Clamp(pitch_, kMinPitch, kMaxPitch);
    if (yaw_ > kPiF * 2.0f) yaw_ -= kPiF * 2.0f;
    if (yaw_ < -kPiF * 2.0f) yaw_ += kPiF * 2.0f;
}

void Camera::Pan(float dxPixels, float dyPixels) {
    CancelTransition();
    const float worldPerPixel = WorldLengthForPixels(1.0f);
    target_ -= Right() * (dxPixels * worldPerPixel);
    target_ += Up() * (dyPixels * worldPerPixel);
}

void Camera::Zoom(float wheelNotches, const Vec2& cursorPixels) {
    CancelTransition();
    if (std::fabs(wheelNotches) < 1e-4f) return;
    const float newDistance = Clamp(distance_ * std::exp(-wheelNotches * 0.16f), kMinDistance, kMaxDistance);
    const float ratio = newDistance / distance_;
    // Zoom towards the point under the cursor on the target plane.
    const Vec3 fwd = Forward();
    const Ray ray = RayFromScreen(cursorPixels);
    const float t = Dot(target_ - ray.origin, fwd) / std::max(1e-4f, Dot(ray.dir, fwd));
    if (t > 0.0f && std::isfinite(t)) {
        const Vec3 point = ray.origin + ray.dir * t;
        target_ = point + (target_ - point) * ratio;
    }
    distance_ = newDistance;
    RecomputePlanes();
}

void Camera::BeginTransition(const Vec3& target, float yaw, float pitch, float distance) {
    fromTarget_ = target_;
    fromYaw_ = yaw_;
    fromPitch_ = pitch_;
    fromDistance_ = distance_;
    toTarget_ = target;
    toYaw_ = yaw;
    toPitch_ = Clamp(pitch, kMinPitch, kMaxPitch);
    toDistance_ = Clamp(distance, kMinDistance, kMaxDistance);
    // Use the shortest angular path.
    while (toYaw_ - fromYaw_ > kPiF) toYaw_ -= kPiF * 2.0f;
    while (toYaw_ - fromYaw_ < -kPiF) toYaw_ += kPiF * 2.0f;
    animTime_ = 0.0f;
    animating_ = true;
}

void Camera::Update(float deltaSeconds) {
    if (!animating_) return;
    animTime_ += std::max(0.0f, deltaSeconds);
    const float raw = Clamp(animTime_ / animDuration_, 0.0f, 1.0f);
    const float t = EaseInOutCubic(raw);
    target_ = Lerp(fromTarget_, toTarget_, t);
    yaw_ = fromYaw_ + (toYaw_ - fromYaw_) * t;
    pitch_ = fromPitch_ + (toPitch_ - fromPitch_) * t;
    distance_ = std::exp(std::log(fromDistance_) + (std::log(toDistance_) - std::log(fromDistance_)) * t);
    RecomputePlanes();
    if (raw >= 1.0f) animating_ = false;
}

void Camera::SetFieldOfView(float degrees) {
    fovY_ = Clamp(degrees, 12.0f, 80.0f) * kPiF / 180.0f;
    RecomputePlanes();
}

void Camera::RecomputePlanes() {
    near_ = std::max(0.02f, distance_ * 0.002f);
    far_ = std::max(50.0f, distance_ * 6.0f + sceneRadius_ * 12.0f);
}

Vec3 Camera::OrbitDirection() const {
    const float cosPitch = std::cos(pitch_);
    return {cosPitch * std::sin(yaw_), std::sin(pitch_), cosPitch * std::cos(yaw_)};
}

Vec3 Camera::Eye() const { return target_ + OrbitDirection() * distance_; }

Vec3 Camera::Forward() const { return Normalize(target_ - Eye()); }

Vec3 Camera::Right() const {
    const Vec3 forward = Forward();
    Vec3 right = Normalize(Cross(forward, Vec3(0, 1, 0)));
    if (LengthSq(right) < 1e-8f) right = Vec3(1, 0, 0);
    return right;
}

Vec3 Camera::Up() const { return Normalize(Cross(Right(), Forward())); }

Mat4 Camera::ViewMatrix() const { return Mat4::LookAt(Eye(), target_, Vec3(0, 1, 0)); }

Mat4 Camera::ProjectionMatrix() const {
    const float aspect = static_cast<float>(viewportWidth_) / static_cast<float>(std::max(1, viewportHeight_));
    if (ortho_) {
        const float halfHeight = distance_ * std::tan(fovY_ * 0.5f);
        const float halfWidth = halfHeight * aspect;
        return Mat4::Orthographic(-halfWidth, halfWidth, -halfHeight, halfHeight, -far_, far_);
    }
    return Mat4::Perspective(fovY_, aspect, near_, far_);
}

Ray Camera::RayFromScreen(const Vec2& pixels) const {
    const Mat4 vp = ViewProjection();
    Mat4 inverse;
    if (!vp.Inverse(inverse)) return {Eye(), Forward()};
    const float ndcX = 2.0f * pixels.x / static_cast<float>(viewportWidth_) - 1.0f;
    const float ndcY = 1.0f - 2.0f * pixels.y / static_cast<float>(viewportHeight_);
    const Vec4 nearPoint = inverse * Vec4(ndcX, ndcY, -1.0f, 1.0f);
    const Vec4 farPoint = inverse * Vec4(ndcX, ndcY, 1.0f, 1.0f);
    Vec3 near3 = nearPoint.xyz() / (std::fabs(nearPoint.w) > 1e-8f ? nearPoint.w : 1.0f);
    Vec3 far3 = farPoint.xyz() / (std::fabs(farPoint.w) > 1e-8f ? farPoint.w : 1.0f);
    Ray ray;
    ray.origin = near3;
    ray.dir = Normalize(far3 - near3);
    return ray;
}

bool Camera::ProjectToScreen(const Vec3& world, Vec2& screenPixels, float* depth) const {
    const Mat4 vp = ViewProjection();
    const Vec4 clip = vp * Vec4(world, 1.0f);
    if (clip.w <= 1e-6f) return false;
    const float invW = 1.0f / clip.w;
    const float ndcX = clip.x * invW;
    const float ndcY = clip.y * invW;
    const float ndcZ = clip.z * invW;
    if (ndcZ < -1.0f || ndcZ > 1.0f) return false;
    screenPixels.x = (ndcX * 0.5f + 0.5f) * static_cast<float>(viewportWidth_);
    screenPixels.y = (1.0f - (ndcY * 0.5f + 0.5f)) * static_cast<float>(viewportHeight_);
    if (depth) *depth = ndcZ;
    return true;
}

float Camera::PixelsPerUnit(const Vec3& world) const {
    const float viewDepth = ortho_ ? distance_ : std::max(0.001f, Dot(world - Eye(), Forward()));
    const float halfHeight = viewDepth * std::tan(fovY_ * 0.5f);
    const float worldHeight = 2.0f * std::max(0.001f, halfHeight);
    return static_cast<float>(viewportHeight_) / worldHeight;
}

float Camera::WorldLengthForPixels(float pixels) const {
    const float worldHeight = 2.0f * distance_ * std::tan(fovY_ * 0.5f);
    return pixels * worldHeight / static_cast<float>(std::max(1, viewportHeight_));
}

}  // namespace cx
