// kawr — garment openings implementation. Apache-2.0.
#include "Openings.h"

#include <cmath>

#include "GL.h"

namespace {

// Marks live on the sketch plane but boundary rims float ±gap/2 off it
// — compare in-plane (x/z of the local frame) so both panels' rims
// match the same mark.
double distXZ(const Vec3& a, const Vec3& b) {
    const double dx = a.x - b.x, dz = a.z - b.z;
    return std::sqrt(dx * dx + dz * dz);
}

}  // namespace

bool OpeningSet::toggle(const Vec3& p, double radius,
                        const SketchPlane& plane,
                        const std::vector<Shape>& shapes) {
    int best = -1;
    double bestDist = 0;
    for (size_t i = 0; i < m_marks.size(); ++i) {
        if (!(m_marks[i].plane == plane)) continue;
        double d = distXZ(m_marks[i].pos, p);
        if (d <= m_marks[i].radius && (best < 0 || d < bestDist)) {
            best = int(i);
            bestDist = d;
        }
    }
    if (best >= 0) {
        m_marks.erase(m_marks.begin() + best);
        return false;
    }
    for (const Shape& sh : shapes) {
        if (!(sh.plane == plane)) continue;
        for (const std::vector<int>& lp : sh.boundaryLoops) {
            size_t n = lp.size();
            for (size_t k = 0; k < n; ++k) {
                Vec3 mid = (sh.meshVerts[lp[k]] +
                            sh.meshVerts[lp[(k + 1) % n]]) * 0.5;
                if (distXZ(mid, p) <= radius) {
                    m_marks.push_back({p, plane, radius});
                    return true;
                }
            }
        }
    }
    return false;  // covers no boundary edge — refuse the dead mark
}

bool OpeningSet::isOpen(const Vec3& edgeMidpoint,
                        const SketchPlane& plane) const {
    for (const OpeningMark& m : m_marks) {
        if (!(m.plane == plane)) continue;
        if (distXZ(m.pos, edgeMidpoint) <= m.radius) return true;
    }
    return false;
}

void OpeningSet::draw(const std::vector<Shape>& shapes) const {
    // Boundary edges: sewn green, open red — front panel and back panel.
    glLineWidth(2.5f);
    glBegin(GL_LINES);
    for (const Shape& sh : shapes) {
        const Vec3 nrm = sh.plane.normal();
        const Vec3 fo = sh.frontOffset() + nrm * 0.015;
        const Vec3 bo = sh.backOffset() - nrm * 0.015;
        for (const std::vector<int>& lp : sh.boundaryLoops) {
            size_t n = lp.size();
            for (size_t k = 0; k < n; ++k) {
                const Vec3& a = sh.meshVerts[lp[k]];
                const Vec3& b = sh.meshVerts[lp[(k + 1) % n]];
                Vec3 mid = (a + b) * 0.5;
                if (isOpen(mid, sh.plane))
                    glColor3f(0.95f, 0.30f, 0.30f);
                else
                    glColor3f(0.35f, 0.90f, 0.45f);
                Vec3 af = sh.plane.toWorld(a) + fo;
                Vec3 bf = sh.plane.toWorld(b) + fo;
                glVertex3f(float(af.x), float(af.y), float(af.z));
                glVertex3f(float(bf.x), float(bf.y), float(bf.z));
                Vec3 a2 = sh.plane.toWorld(a) + bo;
                Vec3 b2 = sh.plane.toWorld(b) + bo;
                glVertex3f(float(a2.x), float(a2.y), float(a2.z));
                glVertex3f(float(b2.x), float(b2.y), float(b2.z));
            }
        }
    }
    glEnd();

    // Mark rings, each on its own plane.
    glLineWidth(1.5f);
    glColor3f(0.95f, 0.45f, 0.45f);
    for (const OpeningMark& m : m_marks) {
        const Vec3 lift = m.plane.normal() * 0.015;
        glBegin(GL_LINE_LOOP);
        const int N = 24;
        for (int i = 0; i < N; ++i) {
            double t = double(i) / N * 6.28318530718;
            Vec3 l = m.pos + Vec3(std::cos(t) * m.radius, 0.0,
                                  std::sin(t) * m.radius);
            Vec3 w = m.plane.toWorld(l) + lift;
            glVertex3f(float(w.x), float(w.y), float(w.z));
        }
        glEnd();
    }
}
