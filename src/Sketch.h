// kawr — sketch model: strokes, grid snap, edge weld, closure into shapes.
// Apache-2.0.
#pragma once

#include <vector>

#include "Openings.h"
#include "Shape.h"
#include "Vec3.h"

// Holds the sketch state: the in-progress stroke, finished open strokes, and
// closed shapes. Owns the snap/weld behavior and decides when a stroke closes.
class Sketch {
public:
    void startStroke();
    void addSample(const Vec3& groundPt);
    bool endStroke();  // returns true if a new closed Shape was formed
    bool drawing() const { return m_drawing; }

    // The plane new strokes/shapes/marks land on (the App switches it
    // with the view keys). Ignored mid-stroke. Welds, shared edges, and
    // hole containment only apply between shapes on the SAME plane.
    void setPlane(const SketchPlane& p) {
        if (!m_drawing) m_plane = p;
    }
    // Slide the active plane along its normal (grid-step increments) —
    // to sketch above/behind/beside existing work instead of only
    // through the origin.
    void shiftPlane(double delta) {
        if (!m_drawing) m_plane.offset += delta;
    }
    const SketchPlane& plane() const { return m_plane; }

    // Grid snap + weld onto a nearby existing shape edge. Reports weld via
    // `welded`.
    Vec3 snapPoint(const Vec3& groundPt, bool* welded = nullptr) const;

    bool snapEnabled() const { return m_snap; }
    void toggleSnap() { m_snap = !m_snap; }
    double gridStep() const { return m_gridStep; }
    void nudgeGrid(double delta);

    // Mesh resolution: double / halve the lattice density on every shape.
    void subdivide(bool finer);
    int subdiv() const { return m_meshDiv; }

    // Panel gap: distance between the front and back sides of every shape,
    // along the drawing-plane normal (Y). Scales by `factor` per call.
    void changeThickness(double factor);
    double thickness() const { return m_thickness; }

    void clear();

    // Revert the last committed action — stroke, shape, hole, opening
    // toggle, or clear. Returns false when there is nothing to undo.
    bool undo();

    // Toggle an opening mark (undoable). A rejected dead mark creates
    // no undo step.
    bool toggleOpening(const Vec3& p, double radius);

    // Garment openings (unsewn boundary runs) authored on the shapes —
    // mutate via toggleOpening() so the change is undoable.
    const OpeningSet& openings() const { return m_openings; }

    const std::vector<Stroke>& strokes() const { return m_strokes; }
    const std::vector<Shape>& shapes() const { return m_shapes; }
    const Stroke& current() const { return m_current; }

private:
    // A point projected onto an existing shape's boundary.
    struct BoundaryHit {
        int shape = -1;  // index into m_shapes
        int edge = 0;    // edge index within that shape's loop
        double t = 0;    // parameter [0,1] along the edge
        Vec3 point;      // the closest boundary point (y = 0)
        double dist = 0;
    };

    // Undo: full-state snapshots taken just before each mutation —
    // the sketch data is small enough that copies beat command objects.
    struct State {
        std::vector<Stroke> strokes;
        std::vector<Shape>  shapes;
        OpeningSet          openings;
    };
    void pushUndo();

    Vec3 snapToGrid(const Vec3& p) const;
    bool nearestShapeBoundary(const Vec3& p, double tol, BoundaryHit& out) const;
    // Append the shorter boundary arc between two hits on the same shape to the
    // current stroke, forming a shared edge.
    void appendSharedArc(const BoundaryHit& from, const BoundaryHit& to);
    void rebuildAllMeshes();

    std::vector<Stroke> m_strokes;  // open polylines
    std::vector<Shape> m_shapes;    // closed shapes
    Stroke m_current;               // stroke in progress
    OpeningSet m_openings;          // unsewn boundary runs
    SketchPlane m_plane;            // active drawing plane
    bool m_drawing = false;

    bool m_snap = true;
    double m_gridStep = 1.0;
    int m_meshDiv = 16;        // lattice cells across a shape's largest dimension
    double m_thickness = 0.8;  // gap between the front and back panels (in Y)

    static constexpr double GRID_MIN = 0.25;
    static constexpr double GRID_MAX = 4.0;
    static constexpr double MIN_SPACING = 0.08;  // freehand point spacing
    static constexpr int SUBDIV_MIN = 2;
    static constexpr int SUBDIV_MAX = 128;
    static constexpr double THICK_MIN = 0.05;
    static constexpr double THICK_MAX = 20.0;

    std::vector<State> m_undo;
    static constexpr size_t UNDO_MAX = 32;
};
