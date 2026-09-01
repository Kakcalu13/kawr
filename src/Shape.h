// kawr — sketch strokes and closed extruded shapes. Apache-2.0.
#pragma once

#include <vector>

#include "SketchPlane.h"
#include "Vec3.h"

// Lavender fill/outline color shared across closed shapes.
inline constexpr float LAVENDER[3] = {0.78f, 0.70f, 0.96f};

// An open polyline (drawn in progress or a stroke that never closed).
// Points are plane-local; `plane` places them in the world.
struct Stroke {
    std::vector<Vec3> pts;
    SketchPlane plane;
    bool closed = false;
    void draw(bool inProgress) const;
};

// Even-odd point-in-polygon test on the XZ plane. `poly` may be closed
// (last == first); degenerate edges don't affect the crossing count.
bool pointInPolyXZ(const std::vector<Vec3>& poly, double x, double z);

// A closed shape extruded into a band: `loop` is the closed outline
// (last point == first) on the sketch plane; the front and back panels
// float ±gap/2 to either side of it, and side faces span the two — the
// connected surface a cloth would use.
struct Shape {
    std::vector<Vec3> loop;   // plane-local, closed (last == first)

    // The plane this panel was sketched on. Loop/lattice/hole points
    // are local to it; draw and export transform through it (WYSIWYG:
    // a panel drawn standing in front view exports standing).
    SketchPlane plane;

    // Front/back panel gap (metres), CENTERED on the sketch plane —
    // the extrusion grows ±gap/2 along the plane normal.
    double gap = 0.8;
    Vec3 frontOffset() const { return plane.normal() * (gap * 0.5); }
    Vec3 backOffset() const { return plane.normal() * (-gap * 0.5); }

    // Interior cutouts (necklines, head holes): closed loops subtracted
    // from the lattice fill. Their rims become extra boundary loops, so
    // front/back sewing and opening marks apply to them automatically.
    std::vector<std::vector<Vec3>> holes;

    // Filled lattice mesh of the front face (y = 0): grid nodes inside the
    // outline, joined into quads. The back face is these vertices + offset.
    // This is the connected, cloth-ready mesh (and it fills concave shapes
    // cleanly, unlike a centroid fan).
    std::vector<Vec3> meshVerts;
    std::vector<int> quadIdx;  // 4 vertex indices per quad

    // Ordered closed chains of lattice-boundary vertices (indices into
    // meshVerts) — a boundary edge belongs to exactly one quad. These are
    // where the front and back panels sew together at export; opening marks
    // (Openings.h) exclude runs of them. Rebuilt with the lattice.
    std::vector<std::vector<int>> boundaryLoops;

    // (Re)generate meshVerts/quadIdx from loop. `divisions` = grid cells across
    // the shape's largest dimension (higher = finer subdivision).
    void buildMesh(int divisions);
    Vec3 centroid() const;
    void draw() const;
};
