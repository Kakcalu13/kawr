// kawr — stroke and shape rendering. Apache-2.0.
#include "Shape.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <utility>

#include "GL.h"

bool pointInPolyXZ(const std::vector<Vec3>& poly, double x, double z) {
    bool in = false;
    int n = int(poly.size());
    for (int i = 0, j = n - 1; i < n; j = i++) {
        double xi = poly[i].x, zi = poly[i].z;
        double xj = poly[j].x, zj = poly[j].z;
        if (((zi > z) != (zj > z)) &&
            (x < (xj - xi) * (z - zi) / (zj - zi) + xi))
            in = !in;
    }
    return in;
}

// Boundary edges (used by exactly one quad) walked into ordered closed
// loops. Ordered containers throughout so the result — and therefore the
// exported vertex chains — is deterministic for a given lattice.
static std::vector<std::vector<int>> traceBoundary(
    const std::vector<int>& quadIdx) {
    auto key = [](int a, int b) {
        return a < b ? std::make_pair(a, b) : std::make_pair(b, a);
    };
    std::map<std::pair<int, int>, int> count;
    for (size_t q = 0; q + 4 <= quadIdx.size(); q += 4)
        for (int k = 0; k < 4; ++k)
            ++count[key(quadIdx[q + k], quadIdx[q + (k + 1) % 4])];

    std::map<int, std::vector<int>> adj;
    std::set<std::pair<int, int>> unused;
    for (const auto& [e, c] : count) {
        if (c != 1) continue;
        adj[e.first].push_back(e.second);
        adj[e.second].push_back(e.first);
        unused.insert(e);
    }

    std::vector<std::vector<int>> loops;
    while (!unused.empty()) {
        auto e0 = *unused.begin();
        unused.erase(unused.begin());
        std::vector<int> lp = {e0.first, e0.second};
        int prev = e0.first, cur = e0.second;
        while (true) {
            int next = -1;
            for (int nb : adj[cur]) {
                if (nb == prev) continue;
                if (unused.count(key(cur, nb))) { next = nb; break; }
            }
            if (next < 0) break;
            unused.erase(key(cur, next));
            if (next == lp.front()) break;  // loop closed
            lp.push_back(next);
            prev = cur;
            cur = next;
        }
        if (lp.size() >= 3) loops.push_back(std::move(lp));
    }
    return loops;
}

void Shape::buildMesh(int divisions) {
    meshVerts.clear();
    quadIdx.clear();
    boundaryLoops.clear();
    if (loop.size() < 3) return;

    double minx = loop[0].x, maxx = loop[0].x;
    double minz = loop[0].z, maxz = loop[0].z;
    for (const Vec3& p : loop) {
        minx = std::min(minx, p.x); maxx = std::max(maxx, p.x);
        minz = std::min(minz, p.z); maxz = std::max(maxz, p.z);
    }
    double maxDim = std::max(maxx - minx, maxz - minz);
    if (maxDim < 1e-6) return;
    int div = std::max(1, divisions);
    double cell = std::max(maxDim / double(div), 0.02);

    int nx = int(std::ceil((maxx - minx) / cell)) + 1;
    int nz = int(std::ceil((maxz - minz) / cell)) + 1;
    if (nx < 2 || nz < 2) return;

    // Grid nodes strictly inside the outline become mesh vertices.
    std::vector<int> idx(size_t(nx) * size_t(nz), -1);
    for (int j = 0; j < nz; ++j) {
        for (int i = 0; i < nx; ++i) {
            double x = minx + i * cell;
            double z = minz + j * cell;
            if (pointInPolyXZ(loop, x, z)) {
                bool inHole = false;
                for (const std::vector<Vec3>& h : holes) {
                    if (pointInPolyXZ(h, x, z)) {
                        inHole = true;
                        break;
                    }
                }
                if (inHole) continue;
                idx[j * nx + i] = int(meshVerts.size());
                meshVerts.push_back(Vec3(x, 0.0, z));
            }
        }
    }
    // A cell whose four corners are all inside becomes a quad.
    for (int j = 0; j + 1 < nz; ++j) {
        for (int i = 0; i + 1 < nx; ++i) {
            int a = idx[j * nx + i];
            int b = idx[j * nx + i + 1];
            int c = idx[(j + 1) * nx + i + 1];
            int d = idx[(j + 1) * nx + i];
            if (a >= 0 && b >= 0 && c >= 0 && d >= 0) {
                quadIdx.push_back(a); quadIdx.push_back(b);
                quadIdx.push_back(c); quadIdx.push_back(d);
            }
        }
    }
    boundaryLoops = traceBoundary(quadIdx);
}

void Stroke::draw(bool inProgress) const {
    const Vec3 lift = plane.normal() * 0.01;
    if (pts.size() < 2) {
        // Lone starting dot so the click reads as registered.
        if (pts.size() == 1) {
            glPointSize(6.0f);
            glColor3f(1.0f, 0.95f, 0.6f);
            glBegin(GL_POINTS);
            Vec3 w = plane.toWorld(pts[0]) + lift;
            glVertex3f(float(w.x), float(w.y), float(w.z));
            glEnd();
        }
        return;
    }

    glLineWidth(inProgress ? 2.5f : 2.0f);
    glColor3f(1.0f, 0.93f, 0.55f);  // warm yellow while open
    glBegin(GL_LINE_STRIP);
    for (const Vec3& p : pts) {
        Vec3 w = plane.toWorld(p) + lift;
        glVertex3f(float(w.x), float(w.y), float(w.z));
    }
    glEnd();
}

Vec3 Shape::centroid() const {
    Vec3 c;
    for (const Vec3& p : loop) c = c + p;
    if (!loop.empty()) c = c * (1.0 / double(loop.size()));
    return c;
}

void Shape::draw() const {
    const std::vector<Vec3>& f = loop;
    size_t n = f.size();
    if (n < 3) return;

    const Vec3 nrm = plane.normal();
    const Vec3 fo = frontOffset();
    const Vec3 bo = backOffset();
    // Emit a plane-local point at ±gap/2 (off) with a small anti-z-fight
    // lift along the plane normal.
    auto emit = [&](const Vec3& local, const Vec3& off, double lift) {
        Vec3 w = plane.toWorld(local) + off + nrm * lift;
        glVertex3f(float(w.x), float(w.y), float(w.z));
    };

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);  // translucent: test depth but don't write it

    glColor4f(LAVENDER[0], LAVENDER[1], LAVENDER[2], 0.20f);
    if (!quadIdx.empty()) {
        // Lattice fill: front face, then back face (±gap/2).
        glBegin(GL_QUADS);
        for (size_t q = 0; q + 4 <= quadIdx.size(); q += 4)
            for (int k = 0; k < 4; ++k)
                emit(meshVerts[quadIdx[q + k]], fo, 0.005);
        for (size_t q = 0; q + 4 <= quadIdx.size(); q += 4)
            for (int k = 0; k < 4; ++k)
                emit(meshVerts[quadIdx[q + k]], bo, -0.005);
        glEnd();

        // Faint lattice wireframe so it reads as a mesh.
        glColor4f(LAVENDER[0], LAVENDER[1], LAVENDER[2], 0.22f);
        glLineWidth(1.0f);
        glBegin(GL_LINES);
        for (size_t q = 0; q + 4 <= quadIdx.size(); q += 4)
            for (int k = 0; k < 4; ++k) {
                emit(meshVerts[quadIdx[q + k]], fo, 0.006);
                emit(meshVerts[quadIdx[q + (k + 1) % 4]], fo, 0.006);
            }
        glEnd();
    } else {
        // Fallback for tiny/degenerate shapes with no interior cells.
        glBegin(GL_TRIANGLE_FAN);
        emit(centroid(), fo, 0.005);
        for (const Vec3& p : f) emit(p, fo, 0.005);
        glEnd();
        glBegin(GL_TRIANGLE_FAN);
        emit(centroid(), bo, -0.005);
        for (const Vec3& p : f) emit(p, bo, -0.005);
        glEnd();
    }

    // Connecting side band — one quad per edge, spanning front to back.
    glColor4f(LAVENDER[0], LAVENDER[1], LAVENDER[2], 0.34f);
    glBegin(GL_QUADS);
    for (size_t i = 0; i + 1 < n; ++i) {
        emit(f[i], fo, 0.0);
        emit(f[i + 1], fo, 0.0);
        emit(f[i + 1], bo, 0.0);
        emit(f[i], bo, 0.0);
    }
    glEnd();

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    // Front and back outlines.
    glLineWidth(3.0f);
    glColor3f(LAVENDER[0], LAVENDER[1], LAVENDER[2]);
    glBegin(GL_LINE_STRIP);
    for (const Vec3& p : f) emit(p, fo, 0.01);
    glEnd();
    glBegin(GL_LINE_STRIP);
    for (const Vec3& p : f) emit(p, bo, -0.01);
    glEnd();

    // Hole rims, front and back.
    glLineWidth(2.0f);
    for (const std::vector<Vec3>& h : holes) {
        glBegin(GL_LINE_STRIP);
        for (const Vec3& p : h) emit(p, fo, 0.01);
        glEnd();
        glBegin(GL_LINE_STRIP);
        for (const Vec3& p : h) emit(p, bo, -0.01);
        glEnd();
    }

    // Cross-gap seams linking each pair of corresponding vertices.
    glLineWidth(1.2f);
    glColor3f(LAVENDER[0] * 0.75f, LAVENDER[1] * 0.75f, LAVENDER[2] * 0.85f);
    glBegin(GL_LINES);
    for (size_t i = 0; i + 1 < n; ++i) {
        emit(f[i], fo, 0.01);
        emit(f[i], bo, -0.01);
    }
    glEnd();
}
