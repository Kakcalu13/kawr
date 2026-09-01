// kawr — axis-aligned sketch planes. Apache-2.0.
#pragma once

#include <cmath>

#include "Vec3.h"

// A canonical drawing plane. Stroke/Shape points stay in PLANE-LOCAL
// coordinates (x, 0, z) — the exact layout the ground-only sketch used —
// so all 2D geometry (snap, weld, closure, lattice fill, seams) is
// untouched; only picking, rendering, and export transform through the
// plane. The view keys pick the active plane: top view sketches on the
// ground, front view on a vertical XY plane, side views on YZ.
struct SketchPlane {
    enum class Axis : int { Y = 0, Z, X };  // the plane NORMAL axis
    Axis axis = Axis::Y;    // Y: ground (top), Z: front, X: side
    double offset = 0.0;    // plane position along its normal

    Vec3 normal() const {
        switch (axis) {
            case Axis::Y: return Vec3(0, 1, 0);
            case Axis::Z: return Vec3(0, 0, 1);
            default:      return Vec3(1, 0, 0);
        }
    }

    // Plane-local (x, 0, z) → world. Local +z maps to world "up the
    // screen" of the matching view (ground: away; front/side: up).
    Vec3 toWorld(const Vec3& l) const {
        switch (axis) {
            case Axis::Y: return Vec3(l.x, offset, l.z);
            case Axis::Z: return Vec3(l.x, l.z, offset);
            default:      return Vec3(offset, l.z, l.x);
        }
    }

    Vec3 toLocal(const Vec3& w) const {
        switch (axis) {
            case Axis::Y: return Vec3(w.x, 0, w.z);
            case Axis::Z: return Vec3(w.x, 0, w.y);
            default:      return Vec3(w.z, 0, w.y);
        }
    }

    bool operator==(const SketchPlane& o) const {
        return axis == o.axis && std::fabs(offset - o.offset) < 1e-9;
    }

    const char* name() const {
        switch (axis) {
            case Axis::Y: return "ground";
            case Axis::Z: return "front";
            default:      return "side";
        }
    }
};
