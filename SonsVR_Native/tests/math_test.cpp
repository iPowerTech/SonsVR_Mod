// Checks the coordinate conversions and, above all, that the shared culling frustum really contains
// everything either eye can see, on parallel and on canted headsets.

#include "haptics.h"
#include "height.h"
#include "xr_math.h"

#include <cstdio>
#include <cstdlib>

using namespace sonsvr;

static int g_failures = 0;

static void expect(bool condition, const char* what) {
    if (!condition) {
        printf("FAILED: %s\n", what);
        ++g_failures;
    }
}

static bool isNear(float a, float b, float tolerance = 1e-3f) {
    return std::fabs(a - b) <= tolerance;
}

static Vec3 transform(const Mat4& m, Vec3 p, float& w) {
    const auto row = [&](int r) { return m.at(r, 0) * p.x + m.at(r, 1) * p.y + m.at(r, 2) * p.z + m.at(r, 3); };
    w = row(3);
    return {row(0), row(1), row(2)};
}

static Quat yaw(float degrees) {
    const float half = degrees * 3.14159265f / 360.0f;
    return {0, std::sin(half), 0, std::cos(half)};
}

static float randomIn(float low, float high) {
    return low + (high - low) * static_cast<float>(rand()) / static_cast<float>(RAND_MAX);
}

static void containsBothEyes(const char* name, const EyeView (&eyes)[2]) {
    const SharedFrustum shared = combineEyes(eyes);
    const Mat4 view = viewMatrix(Pose{{0, 0, -shared.setback}, {}});
    const Mat4 projection = projectionMatrix(shared.tangents, 0.05f, 2000.0f);
    int outside = 0;
    for (int i = 0; i < 200000; ++i) {
        const EyeView& eye = eyes[i & 1];
        const Tangents& t = eye.tangents;
        const float depth = std::pow(10.0f, randomIn(-1.3f, 3.0f));
        const Vec3 local{randomIn(t.left, t.right) * depth, randomIn(t.down, t.up) * depth, depth};
        float w;
        const Vec3 fromApex = transform(view, (eye.pose * Pose{local, {}}).position, w);
        const Vec3 clip = transform(projection, fromApex, w);
        const float limit = w * 1.0001f + 1e-4f;
        if (w <= 0 || std::fabs(clip.x) > limit || std::fabs(clip.y) > limit) {
            ++outside;
        }
    }
    printf("%-18s setback %.3f m, tangents %.2f %.2f %.2f %.2f, %d points outside\n", name, shared.setback,
           shared.tangents.left, shared.tangents.right, shared.tangents.down, shared.tangents.up, outside);
    expect(outside == 0, name);
    expect(shared.setback < 0.15f, "setback stays small");
}

int main() {
    // OpenXR looks down -Z, Unity down +Z; a turn to the right must stay a turn to the right.
    const Vec3 right = rotate(rotationFromXr(0, std::sin(-0.25f), 0, std::cos(-0.25f)), {0, 0, 1});
    expect(isNear(right.x, std::sin(0.5f)), "right turn keeps its direction");
    const Vec3 up = rotate(rotationFromXr(std::sin(0.25f), 0, 0, std::cos(0.25f)), {0, 0, 1});
    expect(isNear(up.y, std::sin(0.5f)), "looking up keeps its direction");

    const Pose pose{{1, 2, 3}, yaw(40)};
    const Pose identity = inverse(pose) * pose;
    expect(isNear(length(identity.position), 0) && isNear(std::fabs(identity.rotation.w), 1), "inverse");
    const Vec3 heading = rotate(yawOnly(yaw(40) * Quat{std::sin(0.3f), 0, 0, std::cos(0.3f)}), {0, 0, 1});
    expect(isNear(heading.y, 0) && isNear(std::atan2(heading.x, heading.z), 40 * 3.14159265f / 180), "heading only");
    // Looking at the floor while the head rolls and shakes a little, up to a head that is bent beyond straight down.
    for (int pitch = 40; pitch <= 100; pitch += 5) {
        for (int roll = -10; roll <= 10; roll += 5) {
            const float off = wrapDegrees(yawOf(fromEuler(static_cast<float>(pitch), 40, static_cast<float>(roll))) - 40);
            expect(std::fabs(off) < (pitch <= 90 ? 11.0f : 14.0f), "looking down keeps the heading");
        }
    }
    const Vec3 before{0.3f, 0.1f, 0.9f}, after{-0.2f, 0.5f, 0.7f};
    expect(isNear(length(rotate(turnBetween(before, after), normalized(before)) - normalized(after)), 0), "turn between directions");
    expect(isNear(angleBetween(yaw(10), blend(yaw(10), yaw(50), 0.5f)), 20 * kDegrees), "half way between rotations");

    float w;
    const Vec3 seen = transform(viewMatrix(pose), (pose * Pose{{0.5f, 0.25f, 4}, {}}).position, w);
    expect(isNear(seen.x, 0.5f) && isNear(seen.y, 0.25f) && isNear(seen.z, -4), "view matrix looks down -Z");
    const Tangents t{-1.2f, 0.9f, -1.1f, 1.0f};
    const Vec3 corner = transform(projectionMatrix(t, 0.1f, 100), {0.9f * 2, 1.0f * 2, -2}, w);
    expect(isNear(corner.x / w, 1) && isNear(corner.y / w, 1), "projection maps the corner to the corner");

    for (const Quat q : {yaw(40), yaw(175), Quat{0.5f, 0.5f, 0.5f, 0.5f}, Quat{1, 0, 0, 0}, Quat{0, 0, 1, 0},
                         yaw(120) * Quat{std::sin(1.3f), 0, 0, std::cos(1.3f)}}) {
        const Quat back = fromAxes(rotate(q, {1, 0, 0}), rotate(q, {0, 1, 0}), rotate(q, {0, 0, 1}));
        expect(isNear(std::fabs(q.x * back.x + q.y * back.y + q.z * back.z + q.w * back.w), 1), "rotation from axes");
    }

    expect(isNear(yawOf(yaw(-130)), -130, 0.01f) && isNear(wrapDegrees(350), -10) && isNear(wrapDegrees(-190), 170),
           "headings in degrees");
    const Vec3 down = rotate(fromEuler(30, 0, 0), {0, 0, 1});
    expect(isNear(down.y, -0.5f), "a positive pitch looks down, as in the engine");
    const Vec3 leaning = rotate(fromEuler(0, 0, 90), {1, 0, 0});
    expect(isNear(leaning.y, 1), "a positive roll lifts the right side, as in the engine");
    const Vec3 turned = rotate(fromEuler(30, 90, 0), {0, 0, 1});
    expect(isNear(turned.x, std::cos(kDegrees * 30)) && isNear(turned.y, -0.5f), "yaw is applied last");
    const Vec3 wanted{0.48f, -0.6f, 0.64f};
    const Quat looking = lookAlong(wanted);
    expect(isNear(length(rotate(looking, {0, 0, 1}) - wanted), 0) && isNear(rotate(looking, {1, 0, 0}).y, 0),
           "looks along a direction without leaning");

    const Pose panel = Pose{{3, 1, -2}, yaw(70)};
    Vec2 at;
    Vec3 hit;
    expect(hitPanel(panel * Pose{{-0.6f, 0.375f, -2}, {}}, panel, 2.4f, 1.5f, at, hit) && isNear(at.x, 0.25f) &&
               isNear(at.y, 0.25f) && isNear(length(hit - (panel * Pose{{-0.6f, 0.375f, 0}, {}}).position), 0),
           "ray hits the upper left of the panel");
    expect(!hitPanel(panel * Pose{{-1.3f, 0, -2}, {}}, panel, 2.4f, 1.5f, at, hit), "ray beside the panel misses");
    expect(!hitPanel(panel * Pose{{0, 0, 2}, yaw(180)}, panel, 2.4f, 1.5f, at, hit), "the back cannot be hit");

    const Vec3 from{0.2f, -0.3f, 0.1f}, to{-0.8f, -0.6f, 2}, eye{0, 0, 0};
    const Pose strip = stripFacing(from, to, eye);
    const Vec3 end = (strip * Pose{{0, length(to - from) * 0.5f, 0}, {}}).position;
    expect(isNear(length(end - to), 0), "the top of the strip is its far end");
    expect(rotate(conjugate(strip.rotation), eye - strip.position).z < 0, "the strip shows its front to the eye");
    expect(isNear(rotate(conjugate(strip.rotation), eye - strip.position).x, 0), "the strip is turned to the eye");

    const EyeView parallel[2] = {{{{-0.036f, 0, 0}, {}}, {-1.04f, 1.04f, -0.95f, 0.95f}},
                                 {{{0.036f, 0, 0}, {}}, {-1.04f, 1.04f, -0.95f, 0.95f}}};
    const EyeView asymmetric[2] = {{{{-0.032f, 0, 0}, {}}, {-1.38f, 0.84f, -1.43f, 0.97f}},
                                   {{{0.032f, 0, 0}, {}}, {-0.84f, 1.38f, -1.43f, 0.97f}}};
    const EyeView canted5[2] = {{{{-0.032f, 0, 0.004f}, yaw(-5)}, {-1.25f, 0.95f, -1.2f, 1.0f}},
                                {{{0.032f, 0, 0.004f}, yaw(5)}, {-0.95f, 1.25f, -1.2f, 1.0f}}};
    const EyeView canted10[2] = {{{{-0.035f, 0, 0}, yaw(-10)}, {-1.5f, 0.9f, -1.2f, 1.2f}},
                                 {{{0.035f, 0, 0}, yaw(10)}, {-0.9f, 1.5f, -1.2f, 1.2f}}};
    containsBothEyes("parallel", parallel);
    containsBothEyes("asymmetric", asymmetric);
    containsBothEyes("canted 5 degrees", canted5);
    containsBothEyes("canted 10 degrees", canted10);

    haptics::Mixer mixer;
    expect(!mixer.next(1000).send, "nothing to feel");
    mixer.add(0.2f, 100);
    mixer.add(0.8f, 40);
    auto felt = mixer.next(1000);
    expect(felt.send && isNear(felt.strength, 0.8f) && isNear(felt.ms, 40), "the strongest pulse comes first");
    mixer.add(0.1f, 20);
    expect(!mixer.next(1014).send, "a weak one does not cut it short");
    felt = mixer.next(1050);
    expect(felt.send && isNear(felt.strength, 0.2f) && isNear(felt.ms, 50), "the rest of the longer one follows");
    mixer.add(0.2f, 100);
    expect(mixer.next(1060).send, "the same again is felt again");
    mixer.next(1200);
    expect(!mixer.next(1210).send, "silence afterwards");

    height::Calibration calibration;
    expect(!calibration.update(false, 0.75f, 1000) && calibration.progress() == 0, "nothing pressed");
    expect(!calibration.update(true, 0.75f, 1100), "just pressed");
    expect(!calibration.update(true, 0.77f, 2500), "not long enough");
    expect(calibration.update(true, 0.76f, 2600) && isNear(calibration.height(), 0.76f), "height of the headset");
    calibration.update(true, 1.70f, 5000);
    calibration.update(false, 1.70f, 5900);
    expect(!calibration.update(true, 1.70f, 6600), "let go in between, starts again");
    expect(!calibration.update(true, 1.60f, 8000), "moved, starts again");
    expect(calibration.update(true, 1.60f, 9600) && isNear(calibration.height(), 1.60f), "still after all");
    expect(isNear(rollOf(fromYaw(70)), 70, 0.01f) && isNear(rollOf(fromYaw(-120) * fromEuler(25, 0, 0)), -120, 0.01f),
           "a bent wrist has the same roll");
    height::Crouch crouch;
    expect(!crouch.update(0.78f) && crouch.update(0.74f) && crouch.update(0.79f) && !crouch.update(0.82f), "crouching");

    if (g_failures == 0) {
        puts("ALL PASSED");
    } else {
        printf("%d FAILURES\n", g_failures);
    }
    return g_failures;
}
