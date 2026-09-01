// kawr — mesh export to binary glTF (.glb). Apache-2.0.
#pragma once

#include <string>
#include <vector>

#include "Openings.h"
#include "Shape.h"

struct PanelStat {
    std::string name;
    int verts = 0;
    int tris = 0;
    // Non-zero when the export re-meshed an over-dense shape (§2
    // density cap): the on-screen vert count it was capped from.
    int sketchVerts = 0;
};

struct ExportStats {
    bool ok = false;
    int panels = 0;
    int verts = 0;
    int quads = 0;
    int seams = 0;  // sewn boundary runs written to kawr_seams
    std::vector<PanelStat> perPanel;
};

// Write every closed shape to `path` as a binary glTF (.glb) per
// EXPORT_CONTRACT.md. Each shape becomes two cloth panels — front (y = 0,
// normals +Y) and back (front + gap offset, normals −Y) — with matching
// topology, triangulated (glTF has no quads). Each vertex carries
// POSITION + NORMAL + TEXCOORD_0 (planar per-panel UVs). The scene's
// `extras` holds `kawr_seams`: ordered boundary-vertex chains sewing each
// front panel to its back panel, split wherever `openings` marks the
// boundary open (neckline, hem, cuffs).
ExportStats exportGlb(const std::vector<Shape>& shapes,
                      const OpeningSet& openings, const std::string& path);
