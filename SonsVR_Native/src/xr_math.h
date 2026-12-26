#pragma once

// Conversions between OpenXR and Unity, and the frustum shared by both eyes.
//
// OpenXR is right handed with -Z forward, Unity is left handed with +Z forward. Everything here is
// in Unity axes unless the name says otherwise. Matrices are column major, as Unity stores them.

#include <algorithm>
#include <cmath>

namespace sonsvr {

struct Vec2 {
    float x = 0, y = 0;
};

struct Vec3 {
    float x = 0, y = 0, z = 0;
};

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};

struct Rect {
    float x = 0, y = 0, width = 0, height = 0;
};

struct Mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    float& at(int row, int column) { return m[column * 4 + row]; }
    float at(int row, int column) const { return m[column * 4 + row]; }
};

struct Pose {
    Vec3 position;
    Quat rotation;
};

// Tangents of the half angles, signed: left and down are normally negative.
struct Tangents {
    float left = -1, right = 1, down = -1, up = 1;
};

struct EyeView {
    Pose pose; // relative to the head
    Tangents tangents;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float length(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

inline Quat conjugate(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }

inline Quat operator*(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

inline Vec3 rotate(Quat q, Vec3 v) {
    const Vec3 u{q.x, q.y, q.z};
    const Vec3 t{2 * (u.y * v.z - u.z * v.y), 2 * (u.z * v.x - u.x * v.z), 2 * (u.x * v.y - u.y * v.x)};
    return {v.x + q.w * t.x + (u.y * t.z - u.z * t.y), v.y + q.w * t.y + (u.z * t.x - u.x * t.z),
            v.z + q.w * t.z + (u.x * t.y - u.y * t.x)};
}

inline Pose operator*(const Pose& parent, const Pose& child) {
    return {parent.position + rotate(parent.rotation, child.position), parent.rotation * child.rotation};
}

inline Pose inverse(const Pose& p) {
    const Quat r = conjugate(p.rotation);
    return {rotate(r, p.position) * -1.0f, r};
}

// Keeps only the rotation around the vertical axis.
inline Quat yawOnly(Quat q) {
    // Looking at the floor the forward axis hardly has a heading and swings around with every small movement of the
    // head, while the up axis then points ahead. Each counts for as much as it is level.
    const Vec3 forward = rotate(q, {0, 0, 1}), up = rotate(q, {0, 1, 0});
    const float yaw = std::atan2(forward.x - up.x * forward.y, forward.z - up.z * forward.y);
    return {0, std::sin(yaw * 0.5f), 0, std::cos(yaw * 0.5f)};
}

inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

// The rotation that turns the coordinate axes into these three, which must be orthonormal.
inline Quat fromAxes(Vec3 x, Vec3 y, Vec3 z) {
    const float w = std::sqrt(std::max(0.0f, 1 + x.x + y.y + z.z)) * 0.5f;
    const float a = std::sqrt(std::max(0.0f, 1 + x.x - y.y - z.z)) * 0.5f;
    const float b = std::sqrt(std::max(0.0f, 1 - x.x + y.y - z.z)) * 0.5f;
    const float c = std::sqrt(std::max(0.0f, 1 - x.x - y.y + z.z)) * 0.5f;
    // The largest component is the one safe to divide by.
    if (w >= a && w >= b && w >= c) {
        const float s = 0.25f / w;
        return {(y.z - z.y) * s, (z.x - x.z) * s, (x.y - y.x) * s, w};
    }
    if (a >= b && a >= c) {
        const float s = 0.25f / a;
        return {a, (x.y + y.x) * s, (z.x + x.z) * s, (y.z - z.y) * s};
    }
    if (b >= c) {
        const float s = 0.25f / b;
        return {(x.y + y.x) * s, b, (y.z + z.y) * s, (z.x - x.z) * s};
    }
    const float s = 0.25f / c;
    return {(z.x + x.z) * s, (y.z + z.y) * s, c, (x.y - y.x) * s};
}

inline Vec3 normalized(Vec3 v) { return v * (1.0f / std::max(length(v), 1e-6f)); }

// Looking along `forward`, with `up` as nearly up as that allows.
inline Quat lookRotation(Vec3 forward, Vec3 up) {
    const Vec3 z = normalized(forward), x = normalized(cross(up, z));
    return fromAxes(x, cross(z, x), z);
}

// The smallest turn that brings one direction to the other.
inline Quat turnBetween(Vec3 from, Vec3 to) {
    const Vec3 a = normalized(from), b = normalized(to), axis = cross(a, b);
    const float w = 1 + dot(a, b);
    if (w < 1e-4f) {
        return {}; // opposite: no smallest one
    }
    const float s = 1.0f / std::sqrt(w * w + dot(axis, axis));
    return {axis.x * s, axis.y * s, axis.z * s, w * s};
}

inline float angleBetween(Quat a, Quat b) { // radians
    const Quat turn = conjugate(a) * b;
    return 2 * std::atan2(length({turn.x, turn.y, turn.z}), std::abs(turn.w));
}

inline Quat blend(Quat a, Quat b, float t) {
    const float s = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -t : t, r = 1 - t;
    const Quat q{a.x * r + b.x * s, a.y * r + b.y * s, a.z * r + b.z * s, a.w * r + b.w * s};
    const float l = 1.0f / std::sqrt(std::max(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w, 1e-9f));
    return {q.x * l, q.y * l, q.z * l, q.w * l};
}

// Where a ray lands on a flat panel seen from its front: 0 to 1 from the top left corner.
inline bool hitPanel(const Pose& ray, const Pose& panel, float width, float height, Vec2& at, Vec3& point) {
    const Pose local = inverse(panel) * ray;
    const Vec3 direction = rotate(local.rotation, {0, 0, 1});
    if (local.position.z >= 0 || direction.z < 1e-4f) {
        return false;
    }
    const Vec3 hit = local.position + direction * (-local.position.z / direction.z);
    const Vec2 uv{hit.x / width + 0.5f, 0.5f - hit.y / height};
    if (uv.x < 0 || uv.x > 1 || uv.y < 0 || uv.y > 1) {
        return false;
    }
    at = uv;
    point = panel.position + rotate(panel.rotation, hit);
    return true;
}

// A flat strip from one point to another, turned about its length to face the eye. Its y axis runs
// along the strip and, as for every panel, the viewer is on the negative side of z.
inline Pose stripFacing(Vec3 from, Vec3 to, Vec3 eye) {
    const Vec3 middle = (from + to) * 0.5f;
    const Vec3 along = to - from;
    const Vec3 y = along * (1.0f / std::max(length(along), 1e-6f));
    Vec3 z = middle - eye;
    z = z - y * dot(z, y);
    if (length(z) < 1e-4f) { // looking exactly along it: any side will do
        z = std::abs(y.y) < 0.9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
        z = z - y * dot(z, y);
    }
    z = z * (1.0f / length(z));
    return {middle, fromAxes(cross(y, z), y, z)};
}

constexpr float kDegrees = 3.14159265358979f / 180.0f;

inline float yawOf(Quat q) { // degrees
    const Quat y = yawOnly(q);
    return 2.0f * std::atan2(y.y, y.w) / kDegrees;
}
inline Quat fromYaw(float degrees) {
    return {0, std::sin(degrees * 0.5f * kDegrees), 0, std::cos(degrees * 0.5f * kDegrees)};
}
inline float rollOf(Quat q) { return 2.0f * std::atan2(q.y, q.w) / kDegrees; } // about y, the way bones point
inline float wrapDegrees(float a) { return a - 360.0f * std::floor((a + 180.0f) / 360.0f); } // -180 to 180

// The order of Quaternion.Euler: roll first, then pitch, then yaw.
inline Quat fromEuler(float pitch, float yaw, float roll) {
    const Quat x{std::sin(pitch * 0.5f * kDegrees), 0, 0, std::cos(pitch * 0.5f * kDegrees)};
    const Quat z{0, 0, std::sin(roll * 0.5f * kDegrees), std::cos(roll * 0.5f * kDegrees)};
    return fromYaw(yaw) * x * z;
}

// Faces along a direction with the head up, as Quaternion.LookRotation does.
inline Quat lookAlong(Vec3 forward) {
    const Vec3 z = forward * (1.0f / std::max(length(forward), 1e-6f));
    Vec3 x = cross({0, 1, 0}, z);
    if (length(x) < 1e-4f) {
        x = {1, 0, 0};
    }
    x = x * (1.0f / length(x));
    return fromAxes(x, cross(z, x), z);
}

inline Vec3 positionFromXr(float x, float y, float z) { return {x, y, -z}; }
inline Quat rotationFromXr(float x, float y, float z, float w) { return {-x, -y, z, w}; }

// World to camera, in the convention of Camera.worldToCameraMatrix: the camera looks down -Z.
inline Mat4 viewMatrix(const Pose& camera) {
    const Quat r = conjugate(camera.rotation);
    const Vec3 t = rotate(r, camera.position) * -1.0f;
    const Vec3 x = rotate(r, {1, 0, 0}), y = rotate(r, {0, 1, 0}), z = rotate(r, {0, 0, 1});
    Mat4 out;
    const Vec3 columns[4] = {x, y, z, t};
    for (int c = 0; c < 4; ++c) {
        out.at(0, c) = columns[c].x;
        out.at(1, c) = columns[c].y;
        out.at(2, c) = -columns[c].z;
        out.at(3, c) = c == 3 ? 1.0f : 0.0f;
    }
    return out;
}

// Off axis projection in the OpenGL convention Unity uses for Camera.projectionMatrix.
//
// Building it from tangents is exact here, unlike with OpenVR: OpenXR defines an eye as these four
// angles plus a pose, so the canting of a headset such as the Quest 3 is carried by the rotation of
// the pose and is never folded into the projection.
inline Mat4 projectionMatrix(const Tangents& t, float nearClip, float farClip) {
    Mat4 out;
    std::fill(std::begin(out.m), std::end(out.m), 0.0f);
    const float width = t.right - t.left, height = t.up - t.down;
    out.at(0, 0) = 2.0f / width;
    out.at(1, 1) = 2.0f / height;
    out.at(0, 2) = (t.right + t.left) / width;
    out.at(1, 2) = (t.up + t.down) / height;
    out.at(2, 2) = -(farClip + nearClip) / (farClip - nearClip);
    out.at(2, 3) = -2.0f * farClip * nearClip / (farClip - nearClip);
    out.at(3, 2) = -1.0f;
    return out;
}

struct SharedFrustum {
    float setback = 0; // metres behind the head
    Tangents tangents;
};

// Smallest head aligned frustum that contains both eye frusta, canted displays included.
//
// The directions are covered by taking the widest tangent among the corners of both eyes, rotated
// into head space. The apex is then moved straight back until both eyes fall inside: a convex cone
// that contains a point and a set of directions contains every ray from that point along them.
inline SharedFrustum combineEyes(const EyeView (&eyes)[2]) {
    SharedFrustum out;
    out.tangents = {1e9f, -1e9f, 1e9f, -1e9f};
    for (const EyeView& eye : eyes) {
        for (int corner = 0; corner < 4; ++corner) {
            const float x = (corner & 1) ? eye.tangents.right : eye.tangents.left;
            const float y = (corner & 2) ? eye.tangents.up : eye.tangents.down;
            const Vec3 d = rotate(eye.pose.rotation, {x, y, 1});
            const float z = std::max(d.z, 0.05f);
            out.tangents.left = std::min(out.tangents.left, d.x / z);
            out.tangents.right = std::max(out.tangents.right, d.x / z);
            out.tangents.down = std::min(out.tangents.down, d.y / z);
            out.tangents.up = std::max(out.tangents.up, d.y / z);
        }
    }
    for (const EyeView& eye : eyes) {
        const Vec3 p = eye.pose.position;
        for (float needed : {p.x / out.tangents.right, p.x / out.tangents.left, p.y / out.tangents.up,
                             p.y / out.tangents.down}) {
            out.setback = std::max(out.setback, needed - p.z);
        }
    }
    return out;
}

} // namespace sonsvr
