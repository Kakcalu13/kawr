// kawr — mesh export to binary glTF (.glb). Apache-2.0.
#include "MeshExport.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

void putU32(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(uint8_t(v & 0xff));
    b.push_back(uint8_t((v >> 8) & 0xff));
    b.push_back(uint8_t((v >> 16) & 0xff));
    b.push_back(uint8_t((v >> 24) & 0xff));
}

void putF32(std::vector<uint8_t>& b, float f) {
    uint32_t u;
    std::memcpy(&u, &f, sizeof(u));
    putU32(b, u);
}

// EXPORT_CONTRACT.md §2: the engine's cloth solver costs about
// 0.35 + 1.05·nodes/1000 ms — panels beyond ~3k verts recreate the
// perf ceiling it just escaped. A shape sketched denser than the cap
// re-meshes to the target FOR THE EXPORT ONLY (the on-screen lattice
// keeps the user's [ ] setting); coarser shapes export as sketched —
// a deliberately coarse lattice is not a mistake.
constexpr int kExportVertCap = 3000;
constexpr int kExportVertTarget = 2200;

// A copy of `sh` rebuilt so its lattice lands near `target` verts.
// Deterministic — same outline + target gives the same lattice, so
// exported vertex ids stay stable (contract §1) no matter what
// density the shape was sketched at.
Shape remeshedToTarget(const Shape& sh, int target) {
    Shape copy = sh;
    int div = 32;
    for (int it = 0; it < 6; ++it) {
        copy.buildMesh(div);
        const int n = int(copy.meshVerts.size());
        if (n <= 0) {
            div *= 2;
            continue;
        }
        // Verts scale with div² (a 2D lattice) — step by the root of
        // the miss and stop within ±10% of the target.
        const double ratio = std::sqrt(double(target) / double(n));
        if (ratio > 0.90 && ratio < 1.10) break;
        const int next = std::max(2, int(std::lround(div * ratio)));
        if (next == div) break;
        div = next;
    }
    return copy;
}

struct Panel {
    std::vector<float> pos;     // x,y,z per vertex
    std::vector<float> nrm;     // x,y,z per vertex (±Y, matches winding)
    std::vector<float> uv;      // u,v per vertex (planar over the panel bbox)
    std::vector<uint32_t> idx;  // triangle indices, local to this panel
    float lo[3] = {0, 0, 0};
    float hi[3] = {0, 0, 0};
    size_t posByteOffset = 0;
    size_t nrmByteOffset = 0;
    size_t uvByteOffset = 0;
    size_t idxByteOffset = 0;
    std::string name;
};

// One sewing run: `chainA[k]` on panelA sews to `chainB[k]` on panelB.
// Front↔back seams of one shape have identical chains (matching
// topology); cross-shape seams pair different vertex lists.
struct Seam {
    int panelA = 0;
    int panelB = 0;
    std::vector<int> chainA;
    std::vector<int> chainB;
};

// Build front + back panels for one shape, triangulating each quad. Front
// winding faces +Y, back faces −Y (garment outside on both), and the
// normals state the same. UVs are planar over the front bbox — identical
// on both panels since the topologies match.
void addPanels(const Shape& sh, size_t s, std::vector<Panel>& out) {
    if (sh.meshVerts.empty() || sh.quadIdx.empty()) return;

    double minx = sh.meshVerts[0].x, maxx = minx;
    double minz = sh.meshVerts[0].z, maxz = minz;
    for (const Vec3& v : sh.meshVerts) {
        minx = std::min(minx, v.x); maxx = std::max(maxx, v.x);
        minz = std::min(minz, v.z); maxz = std::max(maxz, v.z);
    }
    const double w = std::max(maxx - minx, 1e-9);
    const double d = std::max(maxz - minz, 1e-9);

    for (int side = 0; side < 2; ++side) {
        Panel p;
        p.name = "shape" + std::to_string(s) + (side == 0 ? "_front" : "_back");
        // WYSIWYG (EXPORT_CONTRACT.md §4): panels export exactly as
        // placed in kawr — the sketch plane carries the orientation,
        // panels sit ±gap/2 along its normal, normals face outward.
        const Vec3 off = (side == 0) ? sh.frontOffset() : sh.backOffset();
        const Vec3 nrm = sh.plane.normal() * ((side == 0) ? 1.0 : -1.0);
        for (const Vec3& v0 : sh.meshVerts) {
            Vec3 v = sh.plane.toWorld(v0) + off;
            p.pos.push_back(float(v.x));
            p.pos.push_back(float(v.y));
            p.pos.push_back(float(v.z));
            p.nrm.push_back(float(nrm.x));
            p.nrm.push_back(float(nrm.y));
            p.nrm.push_back(float(nrm.z));
            p.uv.push_back(float((v0.x - minx) / w));
            p.uv.push_back(float((v0.z - minz) / d));
        }
        // Triangle winding must FACE the stated normal; the plane's
        // (u, v) handedness decides which of the two windings does
        // (front-plane frames are left-handed, the others right).
        const bool flip = (sh.plane.axis == SketchPlane::Axis::Z);
        const bool windA = (side == 0) != flip;
        for (size_t q = 0; q + 4 <= sh.quadIdx.size(); q += 4) {
            uint32_t a = sh.quadIdx[q], b = sh.quadIdx[q + 1];
            uint32_t c = sh.quadIdx[q + 2], dd = sh.quadIdx[q + 3];
            if (windA)
                p.idx.insert(p.idx.end(), {a, c, b, a, dd, c});
            else
                p.idx.insert(p.idx.end(), {a, b, c, a, c, dd});
        }
        // Bounding box (required by glTF for POSITION accessors).
        for (int k = 0; k < 3; ++k) { p.lo[k] = p.pos[k]; p.hi[k] = p.pos[k]; }
        for (size_t i = 0; i < p.pos.size(); i += 3)
            for (int k = 0; k < 3; ++k) {
                float c = p.pos[i + k];
                if (c < p.lo[k]) p.lo[k] = c;
                if (c > p.hi[k]) p.hi[k] = c;
            }
        out.push_back(std::move(p));
    }
}

// Sewn runs of one shape's boundary loops: every boundary edge not inside
// an opening mark sews front to back. A run's chain includes both edge
// endpoints; a fully-sewn loop is one chain with each vertex once.
void addSeams(const Shape& sh, const OpeningSet& openings, int frontPanel,
              int backPanel, std::vector<Seam>& out) {
    for (const std::vector<int>& lp : sh.boundaryLoops) {
        const int n = int(lp.size());
        std::vector<bool> open(size_t(n), false);
        bool anyOpen = false, anySewn = false;
        for (int k = 0; k < n; ++k) {
            const Vec3& a = sh.meshVerts[lp[size_t(k)]];
            const Vec3& b = sh.meshVerts[lp[size_t((k + 1) % n)]];
            open[size_t(k)] = openings.isOpen((a + b) * 0.5, sh.plane);
            (open[size_t(k)] ? anyOpen : anySewn) = true;
        }
        if (!anySewn) continue;
        // Matching topology: the same index list serves both sides of a
        // front↔back seam.
        auto push = [&](Seam&& s) {
            s.chainB = s.chainA;
            out.push_back(std::move(s));
        };
        if (!anyOpen) {
            Seam s;
            s.panelA = frontPanel;
            s.panelB = backPanel;
            s.chainA.assign(lp.begin(), lp.end());
            push(std::move(s));
            continue;
        }
        // Start at a sewn edge whose predecessor is open, so no run is
        // split by the scan origin; walk the full cycle collecting runs.
        int k0 = 0;
        for (int k = 0; k < n; ++k) {
            if (!open[size_t(k)] && open[size_t((k - 1 + n) % n)]) {
                k0 = k;
                break;
            }
        }
        Seam run;
        for (int step = 0; step < n; ++step) {
            const int k = (k0 + step) % n;
            if (open[size_t(k)]) {
                if (!run.chainA.empty()) {
                    push(std::move(run));
                    run = Seam();
                }
                continue;
            }
            if (run.chainA.empty()) {
                run.panelA = frontPanel;
                run.panelB = backPanel;
                run.chainA.push_back(lp[size_t(k)]);
            }
            run.chainA.push_back(lp[size_t((k + 1) % n)]);
        }
        if (!run.chainA.empty()) push(std::move(run));
    }
}

// ---- shape-to-shape seams (sleeve → torso) --------------------------------

double dot3(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

// Distance from `p` to segment ab.
double distPointSeg(const Vec3& p, const Vec3& a, const Vec3& b) {
    Vec3 ab = b - a;
    double len2 = dot3(ab, ab);
    double s = len2 > 1e-12 ? dot3(p - a, ab) / len2 : 0.0;
    s = std::max(0.0, std::min(1.0, s));
    return ((a + ab * s) - p).length();
}

// Closest approach of `p` to the arc polyline: distance out, arclength
// parameter of the closest point returned.
double arcClosest(const std::vector<Vec3>& arc, const Vec3& p,
                  double* dist) {
    double bestD = 1e30, bestParam = 0, prefix = 0;
    for (size_t i = 0; i + 1 < arc.size(); ++i) {
        Vec3 ab = arc[i + 1] - arc[i];
        double len = ab.length();
        double len2 = len * len;
        double s = len2 > 1e-12 ? dot3(p - arc[i], ab) / len2 : 0.0;
        s = std::max(0.0, std::min(1.0, s));
        double d = ((arc[i] + ab * s) - p).length();
        if (d < bestD) {
            bestD = d;
            bestParam = prefix + s * len;
        }
        prefix += len;
    }
    if (dist) *dist = bestD;
    return bestParam;
}

// Distance from `p` to a closed loop polyline (last == first or not).
double distToLoop(const std::vector<Vec3>& loop, const Vec3& p) {
    double best = 1e30;
    size_t n = loop.size();
    for (size_t i = 0; i < n; ++i)
        best = std::min(best,
                        distPointSeg(p, loop[i], loop[(i + 1) % n]));
    return best;
}

double avgBoundaryEdge(const Shape& sh) {
    double sum = 0;
    int cnt = 0;
    for (const std::vector<int>& lp : sh.boundaryLoops) {
        size_t n = lp.size();
        for (size_t k = 0; k < n; ++k) {
            sum += (sh.meshVerts[lp[(k + 1) % n]] -
                    sh.meshVerts[lp[k]]).length();
            ++cnt;
        }
    }
    return cnt ? sum / cnt : 0.0;
}

// Runs of consecutive loop points of A lying ON B's outline — the sketch
// weld copies boundary points exactly, so shared arcs are coincident
// point sequences (tight epsilon, not a proximity guess).
std::vector<std::vector<Vec3>> sharedArcs(const Shape& A, const Shape& B) {
    constexpr double kEps = 1e-6;
    size_t n = A.loop.size();
    if (n > 1 && (A.loop.front() - A.loop.back()).length() < 1e-9) --n;
    if (n < 2 || B.loop.size() < 2) return {};

    std::vector<bool> on(n, false);
    bool any = false, all = true;
    for (size_t i = 0; i < n; ++i) {
        on[i] = distToLoop(B.loop, A.loop[i]) < kEps;
        if (on[i]) any = true;
        else all = false;
    }
    if (!any) return {};

    std::vector<std::vector<Vec3>> arcs;
    if (all) {  // degenerate: A's whole outline rides B — one arc
        std::vector<Vec3> arc(A.loop.begin(), A.loop.begin() + long(n));
        arcs.push_back(std::move(arc));
        return arcs;
    }
    size_t k0 = 0;
    for (size_t k = 0; k < n; ++k) {
        if (on[k] && !on[(k + n - 1) % n]) { k0 = k; break; }
    }
    std::vector<Vec3> run;
    for (size_t step = 0; step < n; ++step) {
        size_t k = (k0 + step) % n;
        if (on[k]) {
            run.push_back(A.loop[k]);
        } else if (!run.empty()) {
            if (run.size() >= 2) arcs.push_back(run);
            run.clear();
        }
    }
    if (run.size() >= 2) arcs.push_back(std::move(run));
    return arcs;
}

// Lattice-boundary verts of `sh` within `tol` of the arc, ordered along
// it. Returns (vertexId, arc parameter) pairs.
std::vector<std::pair<int, double>> chainAlongArc(
    const Shape& sh, const std::vector<Vec3>& arc, double tol) {
    std::vector<std::pair<int, double>> chain;  // (vert, param)
    std::set<int> seen;
    for (const std::vector<int>& lp : sh.boundaryLoops) {
        for (int v : lp) {
            if (seen.count(v)) continue;
            double d = 0;
            double param = arcClosest(arc, sh.meshVerts[size_t(v)], &d);
            if (d <= tol) {
                chain.push_back({v, param});
                seen.insert(v);
            }
        }
    }
    std::sort(chain.begin(), chain.end(),
              [](const auto& a, const auto& b) {
                  return a.second != b.second ? a.second < b.second
                                              : a.first < b.first;
              });
    return chain;
}

// Cross-shape seams: wherever two shapes share a welded outline arc, sew
// front-to-front and back-to-back along it. The denser side drives the
// pairing (every one of its verts sews to the sparser side's nearest-
// parameter vert), so lattices of different resolution still join fully.
void addSharedSeams(const std::vector<Shape>& shapes,
                    const OpeningSet& openings,
                    const std::vector<int>& frontPanelOf,
                    std::vector<Seam>& out) {
    for (size_t i = 0; i < shapes.size(); ++i) {
        if (frontPanelOf[i] < 0) continue;
        for (size_t j = i + 1; j < shapes.size(); ++j) {
            if (frontPanelOf[j] < 0) continue;
            const Shape& A = shapes[i];
            const Shape& B = shapes[j];
            // Welded arcs only exist between shapes on one plane —
            // cross-plane seams are a later feature.
            if (!(A.plane == B.plane)) continue;
            for (const std::vector<Vec3>& arc : sharedArcs(A, B)) {
                auto ca = chainAlongArc(A, arc, 1.5 * avgBoundaryEdge(A));
                auto cb = chainAlongArc(B, arc, 1.5 * avgBoundaryEdge(B));
                if (ca.size() < 2 || cb.size() < 2) continue;
                const bool aDrives = ca.size() >= cb.size();
                const auto& drv = aDrives ? ca : cb;
                const auto& oth = aDrives ? cb : ca;

                // Pair each driver vert with the nearest-parameter vert
                // on the other side; split runs at opening marks.
                std::vector<int> runA, runB;
                auto flush = [&]() {
                    if (runA.empty()) return;
                    Seam f, bk;
                    f.panelA = frontPanelOf[i];
                    f.panelB = frontPanelOf[j];
                    f.chainA = aDrives ? runA : runB;
                    f.chainB = aDrives ? runB : runA;
                    bk = f;
                    bk.panelA += 1;  // matching topology: same chains on
                    bk.panelB += 1;  // the back panels
                    out.push_back(std::move(f));
                    out.push_back(std::move(bk));
                    runA.clear();
                    runB.clear();
                };
                size_t o = 0;
                for (const auto& [vd, pd] : drv) {
                    while (o + 1 < oth.size() &&
                           std::abs(oth[o + 1].second - pd) <=
                               std::abs(oth[o].second - pd))
                        ++o;
                    const Shape& shD = aDrives ? A : B;
                    const Shape& shO = aDrives ? B : A;
                    Vec3 mid = (shD.meshVerts[size_t(vd)] +
                                shO.meshVerts[size_t(oth[o].first)]) * 0.5;
                    if (openings.isOpen(mid, shD.plane)) {
                        flush();
                        continue;
                    }
                    runA.push_back(vd);
                    runB.push_back(oth[o].first);
                }
                flush();
            }
        }
    }
}

}  // namespace

ExportStats exportGlb(const std::vector<Shape>& shapes,
                      const OpeningSet& openings, const std::string& path) {
    ExportStats st;

    // Export-time density cap (kExportVertCap above): over-dense
    // shapes re-mesh on copies; everything downstream — panels, seams,
    // shared arcs — reads this working set.
    std::vector<Shape> capped(shapes);
    std::vector<int> sketchVertsOf(shapes.size(), 0);
    for (size_t s = 0; s < capped.size(); ++s) {
        if (int(capped[s].meshVerts.size()) <= kExportVertCap) continue;
        Shape r = remeshedToTarget(capped[s], kExportVertTarget);
        if (r.meshVerts.size() >= 3 && !r.quadIdx.empty()) {
            sketchVertsOf[s] = int(capped[s].meshVerts.size());
            capped[s] = std::move(r);
        }
    }

    std::vector<Panel> panels;
    std::vector<Seam> seams;
    std::vector<int> frontPanelOf(capped.size(), -1);
    std::vector<int> panelSketchVerts;
    for (size_t s = 0; s < capped.size(); ++s) {
        const int frontPanel = int(panels.size());
        addPanels(capped[s], s, panels);
        if (int(panels.size()) > frontPanel) {
            frontPanelOf[s] = frontPanel;
            addSeams(capped[s], openings, frontPanel, frontPanel + 1, seams);
        }
        panelSketchVerts.resize(panels.size(), sketchVertsOf[s]);
    }
    addSharedSeams(capped, openings, frontPanelOf, seams);

    // Center the garment at the origin (all panels together, relative
    // layout preserved): the engine's import pivot — and therefore the
    // gizmo — lands in the middle of what you see, instead of metres
    // away at the sketch's raw coordinates.
    if (!panels.empty()) {
        float lo[3], hi[3];
        for (int k = 0; k < 3; ++k) {
            lo[k] = panels[0].lo[k];
            hi[k] = panels[0].hi[k];
        }
        for (const Panel& p : panels) {
            for (int k = 0; k < 3; ++k) {
                lo[k] = std::min(lo[k], p.lo[k]);
                hi[k] = std::max(hi[k], p.hi[k]);
            }
        }
        const float ctr[3] = {(lo[0] + hi[0]) * 0.5f,
                              (lo[1] + hi[1]) * 0.5f,
                              (lo[2] + hi[2]) * 0.5f};
        for (Panel& p : panels) {
            for (size_t i = 0; i < p.pos.size(); i += 3)
                for (int k = 0; k < 3; ++k) p.pos[i + k] -= ctr[k];
            for (int k = 0; k < 3; ++k) {
                p.lo[k] -= ctr[k];
                p.hi[k] -= ctr[k];
            }
        }
    }

    // Pack the binary buffer: positions, normals, UVs, then indices —
    // one bufferView per attribute stream.
    std::vector<uint8_t> binPos, binNrm, binUv, binIdx;
    for (Panel& p : panels) {
        p.posByteOffset = binPos.size();
        for (float f : p.pos) putF32(binPos, f);
        p.nrmByteOffset = binNrm.size();
        for (float f : p.nrm) putF32(binNrm, f);
        p.uvByteOffset = binUv.size();
        for (float f : p.uv) putF32(binUv, f);
        p.idxByteOffset = binIdx.size();
        for (uint32_t i : p.idx) putU32(binIdx, i);
        st.verts += int(p.pos.size() / 3);
        st.quads += int(p.idx.size() / 6);  // 2 triangles per source quad
        const size_t pi = st.perPanel.size();
        st.perPanel.push_back({p.name, int(p.pos.size() / 3),
                               int(p.idx.size() / 3),
                               pi < panelSketchVerts.size()
                                   ? panelSketchVerts[pi]
                                   : 0});
    }
    st.panels = int(panels.size());
    st.seams = int(seams.size());

    std::vector<uint8_t> bin;
    bin.reserve(binPos.size() + binNrm.size() + binUv.size() + binIdx.size());
    bin.insert(bin.end(), binPos.begin(), binPos.end());
    bin.insert(bin.end(), binNrm.begin(), binNrm.end());
    bin.insert(bin.end(), binUv.begin(), binUv.end());
    bin.insert(bin.end(), binIdx.begin(), binIdx.end());
    const size_t nrmBase = binPos.size();
    const size_t uvBase = nrmBase + binNrm.size();
    const size_t idxBase = uvBase + binUv.size();

    // glTF JSON.
    std::ostringstream js;
    js << "{\"asset\":{\"version\":\"2.0\",\"generator\":\"kawr\"}";
    if (panels.empty()) {
        js << ",\"scene\":0,\"scenes\":[{\"nodes\":[]}]}";
    } else {
        js << ",\"scene\":0,\"scenes\":[{\"nodes\":[";
        for (size_t i = 0; i < panels.size(); ++i) { if (i) js << ','; js << i; }
        // Seam metadata rides glTF `extras` (EXPORT_CONTRACT.md §3):
        // chains index into each panel's vertices; A sews to B pairwise.
        js << "],\"extras\":{\"kawr_export_version\":1,\"kawr_seams\":[";
        for (size_t i = 0; i < seams.size(); ++i) {
            const Seam& s = seams[i];
            if (i) js << ',';
            js << "{\"panelA\":" << s.panelA << ",\"vertsA\":[";
            for (size_t k = 0; k < s.chainA.size(); ++k) {
                if (k) js << ',';
                js << s.chainA[k];
            }
            js << "],\"panelB\":" << s.panelB << ",\"vertsB\":[";
            for (size_t k = 0; k < s.chainB.size(); ++k) {
                if (k) js << ',';
                js << s.chainB[k];
            }
            js << "]}";
        }
        js << "]}}],\"nodes\":[";
        for (size_t i = 0; i < panels.size(); ++i) {
            if (i) js << ',';
            js << "{\"mesh\":" << i << ",\"name\":\"" << panels[i].name << "\"}";
        }
        js << "],\"meshes\":[";
        for (size_t i = 0; i < panels.size(); ++i) {
            if (i) js << ',';
            js << "{\"name\":\"" << panels[i].name
               << "\",\"primitives\":[{\"attributes\":{\"POSITION\":" << (4 * i)
               << ",\"NORMAL\":" << (4 * i + 1)
               << ",\"TEXCOORD_0\":" << (4 * i + 2)
               << "},\"indices\":" << (4 * i + 3)
               << ",\"material\":0,\"mode\":4}]}";
        }
        // One shared double-sided fabric material: cloth reads from
        // both sides, and single-sided panels vanish from half the
        // viewing angles once placed around a body.
        js << "],\"materials\":[{\"name\":\"kawr_panel\","
              "\"doubleSided\":true,\"pbrMetallicRoughness\":{"
              "\"baseColorFactor\":[0.78,0.7,0.96,1.0],"
              "\"metallicFactor\":0.0,\"roughnessFactor\":0.9}}]";
        js << ",\"accessors\":[";
        for (size_t i = 0; i < panels.size(); ++i) {
            const Panel& p = panels[i];
            if (i) js << ',';
            js << "{\"bufferView\":0,\"byteOffset\":" << p.posByteOffset
               << ",\"componentType\":5126,\"count\":" << (p.pos.size() / 3)
               << ",\"type\":\"VEC3\",\"min\":[" << p.lo[0] << ',' << p.lo[1] << ','
               << p.lo[2] << "],\"max\":[" << p.hi[0] << ',' << p.hi[1] << ','
               << p.hi[2] << "]},";
            js << "{\"bufferView\":1,\"byteOffset\":" << p.nrmByteOffset
               << ",\"componentType\":5126,\"count\":" << (p.nrm.size() / 3)
               << ",\"type\":\"VEC3\"},";
            js << "{\"bufferView\":2,\"byteOffset\":" << p.uvByteOffset
               << ",\"componentType\":5126,\"count\":" << (p.uv.size() / 2)
               << ",\"type\":\"VEC2\"},";
            js << "{\"bufferView\":3,\"byteOffset\":" << p.idxByteOffset
               << ",\"componentType\":5125,\"count\":" << p.idx.size()
               << ",\"type\":\"SCALAR\"}";
        }
        js << "],\"bufferViews\":["
           << "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":" << binPos.size()
           << ",\"target\":34962},"
           << "{\"buffer\":0,\"byteOffset\":" << nrmBase << ",\"byteLength\":"
           << binNrm.size() << ",\"target\":34962},"
           << "{\"buffer\":0,\"byteOffset\":" << uvBase << ",\"byteLength\":"
           << binUv.size() << ",\"target\":34962},"
           << "{\"buffer\":0,\"byteOffset\":" << idxBase << ",\"byteLength\":"
           << binIdx.size() << ",\"target\":34963}],"
           << "\"buffers\":[{\"byteLength\":" << bin.size() << "}]}";
    }
    std::string json = js.str();

    while (json.size() % 4 != 0) json.push_back(' ');   // JSON chunk pad: spaces
    while (bin.size() % 4 != 0) bin.push_back(0);        // BIN chunk pad: zeros

    std::ofstream out(path, std::ios::binary);
    if (!out) return st;

    bool hasBin = !bin.empty();
    uint32_t jsonLen = uint32_t(json.size());
    uint32_t binLen = uint32_t(bin.size());
    uint32_t total = 12 + 8 + jsonLen + (hasBin ? (8 + binLen) : 0);

    std::vector<uint8_t> head;
    putU32(head, 0x46546C67);  // magic "glTF"
    putU32(head, 2);           // version
    putU32(head, total);
    putU32(head, jsonLen);
    putU32(head, 0x4E4F534A);  // "JSON"
    out.write(reinterpret_cast<const char*>(head.data()), std::streamsize(head.size()));
    out.write(json.data(), std::streamsize(json.size()));
    if (hasBin) {
        std::vector<uint8_t> ch;
        putU32(ch, binLen);
        putU32(ch, 0x004E4942);  // "BIN\0"
        out.write(reinterpret_cast<const char*>(ch.data()), std::streamsize(ch.size()));
        out.write(reinterpret_cast<const char*>(bin.data()), std::streamsize(bin.size()));
    }

    st.ok = bool(out);
    return st;
}
