# kawr → duhthusam export contract

What `kawr_export.glb` must contain for duhthusam's garment-import
pipeline (design: duhthusam `docs/garment_import.md`; that doc owns
the engine side — this file is the exporter's checklist). Current
exporter status is noted per item.

## 1. Panels

- One glTF mesh (+ node) per panel, indexed TRIANGLES, as today.
- Attributes per vertex: `POSITION` (have), `NORMAL` (missing),
  `TEXCOORD_0` (missing).
  - Normals: front cap +Y, back cap −Y in sketch space (opposed =
    garment outside once worn). The engine's inflate-paint pushes
    along these — garbage normals means garbage resize behavior.
  - UVs: planar per panel — normalize sketch-plane (x, z) over the
    panel's bounding box. Trivial for the lattice.
- **Deterministic vertex order**: same sketch → same vertex ids on
  every export. Painted vertex groups in the engine store ids; a
  reordered export silently scrambles the user's authoring. The
  lattice builder is already deterministic — keep it that way (no
  hash-map iteration order in the emit path).

## 2. Density

- Export-time knob for `Shape::buildMesh(divisions)` — target
  **1.5–3k verts per panel** (the solver costs ≈ 0.35 +
  1.05·nodes/1000 ms; a 20k-node shirt ≈ 22 ms/frame).
  **Implemented as an export-time cap** (`MeshExport.cpp`): a shape
  sketched denser than 3k verts re-meshes to ~2.2k for the export
  only — the on-screen `[ ]` lattice is untouched, and coarser
  shapes export as sketched. Deterministic: same outline → same
  export lattice regardless of sketch density.
- Print per-panel vert/tri counts at export so the number is seen,
  not discovered in the engine's profiler. **Implemented** — capped
  panels also print the count they were capped from.

## 3. Seams — metadata, NOT welded geometry

Panels must start APART in the engine (sewing constraints pull them
together during the drape), so sewn edges may NOT be merged/welded at
export. Instead, emit glTF `extras` on the scene:

```json
"extras": {
  "kawr_export_version": 1,
  "kawr_seams": [
    { "panelA": 0, "vertsA": [12, 13, 14, …],
      "panelB": 1, "vertsB": [12, 13, 14, …] }
  ]
}
```

- `vertsA`/`vertsB`: equal-length ORDERED vertex-index chains along
  the two edges being sewn; `vertsA[k]` sews to `vertsB[k]`.
  Panel indices = GLB mesh order.
- Sources of seams kawr already knows:
  - the front/back pair of one shape sews along its OUTLINE — the
    lattice's boundary vertices, same indices in both panels (matching
    topology makes the chains trivial);
  - shape-to-shape welds from `Sketch` (shared-edge trace, two-shape
    bridge) — those weld points ARE seam endpoints.
- **The one real design task**: openings. A shirt's outline is sewn
  EXCEPT the neck, hem, and cuffs. Default every boundary edge to
  "sewn" and let the user toggle edge runs open (paint or click) —
  UX is kawr's choice; the contract only needs the resulting chains.

## 4. Placement & units

- Units are metres; author near character scale (a torso panel is
  ~0.5 m wide). The engine gizmo can rescale, but near-scale imports
  place better.
- Export is WYSIWYG in ORIENTATION: each shape carries the sketch
  plane it was drawn on (view keys pick it — top view = ground, front
  view = vertical XY, side views = vertical YZ) and panels export
  exactly as oriented in kawr, ±gap/2 along the plane normal. Draw
  garment panels in FRONT view and they land standing.
- The export is CENTERED at the origin (all panels together, relative
  layout preserved) so the engine's import pivot — and gizmo — sits in
  the middle of the garment, not at the sketch's raw coordinates.
- The front/back gap is the `, .` knob, CENTERED on the sketch plane
  (panels at ±gap/2): the body stands between the two panels, so the
  gap is the starting mouth of the "sandwich" the seams close.

## 5. Don'ts

- No pre-welded panel pairs (breaks drape-fit; see §3).
- No double shells / inner linings — one surface per panel; thickness
  is the engine material's job.
- No sliver triangles: keep lattice edges above ~8 mm so they clear
  the solver's contact diameter (2 × 4 mm radius).
