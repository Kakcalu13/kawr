// kawr — garment openings: boundary runs excluded from sewing. Apache-2.0.
#pragma once

#include <cstddef>
#include <vector>

#include "Shape.h"
#include "Vec3.h"

// A mark painted on one sketch plane. Every lattice-boundary edge (of a
// shape on the SAME plane) whose midpoint falls inside the mark becomes
// an OPENING — exported UNSEWN (neckline, hem, cuff). Marks are
// plane-local geometry, not vertex ids, so they survive lattice
// rebuilds (subdivide / gap changes) and re-resolve at export time.
struct OpeningMark {
    Vec3 pos;             // plane-local (x, 0, z)
    SketchPlane plane;
    double radius = 0;
};

class OpeningSet {
public:
    // Click toggle on `plane`: removes the nearest same-plane mark
    // covering `p`, else adds a new mark of `radius` there — but only if
    // that mark would cover at least one boundary edge of a same-plane
    // shape (a mark touching no boundary can never open anything, so
    // the click was a miss; refuse the noise). Returns true on add.
    bool toggle(const Vec3& p, double radius, const SketchPlane& plane,
                const std::vector<Shape>& shapes);

    // True when a boundary-edge midpoint (local to `plane`) lies inside
    // any mark on that plane.
    bool isOpen(const Vec3& edgeMidpoint, const SketchPlane& plane) const;

    std::size_t count() const { return m_marks.size(); }
    void clear() { m_marks.clear(); }

    // Opening-mode overlay: every shape's boundary edges drawn green when
    // sewn / red when open (front and back panels), plus the mark rings.
    void draw(const std::vector<Shape>& shapes) const;

private:
    std::vector<OpeningMark> m_marks;
};
