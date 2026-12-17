# Changelog

All notable changes to crystal++ are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/) and the project uses semantic versioning.

## [1.6.0] — 2026-12-08

Transparent gemstone presentation.

### Added
- Gem mode sorts atom instances back-to-front and blends them with depth
  writes off, so overlapping gems read as glass instead of opaque balls.
- Opaque bonds/polyhedra render first; transparent atoms render afterwards,
  keeping interior bonds behind the nearest gem.
- Shader opacity follows transmission, roughness and edge Fresnel; scientific
  mode and scenes above 4096 atoms keep the opaque path.
## [1.5.1] — 2026-12-08

Cell-boundary and supercell consistency fix.

### Fixed
- When boundary images are off, periodic copies of atoms on the outer cell
  faces are now folded onto the opposite faces, and bonds that crossed a face
  are joined to the nearest in-cell image instead of poking out of the cell.
- NaCl 2×2×2 shows 125 visible atoms (64 core + 61 face copies) instead of 64
  with an apparently mismatched frame; the new “Boundary copies” toggle returns
  to the exact 64-atom block.
- Cell panel separates unit-cell parameters (a/b/c, angles, volume) from the
  repeated block size/volume and labels the visible atom count.
- Cell frame is drawn as an overlay so it remains legible when atoms cover it.

### Changed — gemstone showcase
- Coloured studio bokeh backdrop (violet/cyan/amber) only when gem shading is on.
- Violet/cyan/amber softboxes, stronger chromatic dispersion, saturated body
  colour, electric fracture fringes and brighter facet seams.
- Scientific PBR backdrop and default interface unchanged.

### Tests
- `redesign.txt` now 257 ops; editing 74,
  view 43, scale 28, topology 21, topology_demo 16, core suite all pass.

## [1.5.0] — 2026-12-07

Reference-driven gemstone optics + inspector parity.

### Changed — gemstone material
- 32-facet brilliant normal field with per-facet tint and bright facet seams.
- Studio softbox environment (key/fill/top/rim) so facets produce specular fire.
- Stronger chromatic dispersion, colored internal fractures, inclusions and
  thin-film iridescence; saturation modulates crack visibility.
- Brighter refraction/body, darker facet contrast; scientific PBR remains the
  default and is unchanged.

### Added — inspector / viewport
- Compact element legend (colour swatch, symbol, count) at the viewport's
  top-right; toggle in Atoms → Labels & guides.
- Positions list in the Atoms panel (label, fractional coordinates, occupancy);
  clicking a row selects the corresponding atom.
- Notes group in Structure showing parser/CIF notes with copy action.
- `view_controls.txt` expanded to 43 ops (legend toggle, positions selection).

### Tests
- Core suite, editing 74, redesign 255, scale 28, topology 21, demo 16 and the
  updated view controls 43 all pass; 245-structure library corpus unchanged.
## [1.4.0] — 2026-12-07

Atom/cell editing with undo/redo and safe export.

### Added — editing
- F2 opens the atom editor for the selected atom: element, fractional
  coordinates and occupancy; add and delete atoms; P1 export after atom edits.
- Ctrl+E opens the cell editor: a/b/c and α/β/γ; fractional coordinates stay
  fixed while Cartesian positions, bonds, volume, density and the scene rebuild.
- 50-step undo/redo (Ctrl+Z / Ctrl+Y) with snapshot of atomsEdited/modified
  flags; buttons in Structure → Summary show enabled state.
- Modified state: window title star and a panel hint; undo/redo restores it.
- Editing clears stale topology annotations, rebuilds the bond table and
  refreshes the scene asynchronously while preserving the camera.
- Export helper: only atom edits force a P1 CIF; cell-only edits keep the
  original space group and symmetry operations. Automation `savecif` uses the
  same path.

### Tests
- New `editing.txt` (74 ops): atom edit (Na→O) with firstZ/undoDepth assertions,
  undo/redo, cell edit to 6 Å and undo, add/delete atom (9→8), atom edit modal
  via F2, modal text-field edit O→C (Enter/Apply), cell edit modal via panel, Esc close,\n  P1 CIF save.
- Core suite, redesign 255, render_scale 28, view_controls 29, topology 21,
  topology_demo 16 all still pass; 245-structure library corpus unchanged.
## [1.3.0] — 2026-12-07

Periodic network topology, ring analysis and `.clnet` exchange.

### Added — topology core
- Ported the original CrystalLens topology engine: translation-family
  decomposition, closed-walk lattice reduction (row Hermite normal form), net
  multiplicity, per-site coordination shells and shortest-ring search.
- `AnalyzeTopology` / `AnalyzeSite` / `WriteNetEdges` / `ReadNetEdges` /
  `NetColor` in `src/core/Topology.{h,cpp}`; no new runtime dependencies.
- Atom and bond indices, shifts and site labels map onto the crystal++ data
  model; `.clnet` tables validate the site table against the open structure.

### Added — analysis UI and viewport
- Analysis → “Topology & rings”: independent 3D nets, translation families,
  periodic edges, edge source, selected-site rank/net id, coordination, 1–5
  shells, shortest ring, first four family summaries.
- Shortest-ring highlight: cyan polyline with vertex markers, updated when the
  selection changes; net edges drawn with the net palette and cell expansion.
- Network chips (All + up to 7 nets) filter the displayed net edges.
- Import/export CrystalLens-compatible `.clnet`; a companion table next to the
  CIF is loaded automatically.
- Bundled topology demos in `examples/topology/`: diamond, cg-N, sevenfold
  dia-c7-axial and fivefold atc-dia-c5-centers with their `.clnet` tables.

### Tests
- Core topology assertions: diamond one net/degree 4/6-ring/shells; cg-N
  degree 3/10-ring; sevenfold and fivefold interpenetration; `.clnet` round trip;
  deterministic net palette.
- New interaction suites `topology.txt` (21 ops) and `topology_demo.txt`
  (16 ops): scene load, analyze, net count, ring size, ring highlight, panel,
  net filtering, demo switching, clear action, screenshots.
- All existing suites still pass: redesign 255, render_scale 28,
  view_controls 29, topology 21; 245-structure library corpus unchanged.
## [1.2.0] — 2026-12-07

Crystallographic core, bonding chemistry and GPU utilisation update.

### Added — space groups and CIF
- Full space-group database: 530 Hall settings / 230 IT groups, generated from
  the spglib reference data (BSD-3-Clause, build-time only) into a compact
  ~52 KB operation table (`src/core/SpaceGroupData.cpp`).
- CIF files that provide only a Hermann-Mauguin symbol, a Hall symbol or an IT
  number now expand correctly. Symbol normalisation accepts `Fm-3m`,
  `F m -3 m`, `P 1 21/c 1`, `:1/:2`, `(H)/(R)` and numeric `#227` forms.
- Origin-choice detection for groups with two settings: site multiplicity and
  special-position orbit size choose between `Fd-3m :1` and `:2` (diamond 8a at
  the origin selects choice 1; 8a at 1/8 selects choice 2). Explicit operations
  always win.
- Identity-only symmetry loops no longer suppress a known space group.
- Same-position partial occupancies (solid solutions such as spinel Mg/Al)
  are consolidated to the dominant species, removing duplicated atoms and bonds.
  `ParseOptions::mergeCoincidentDisorder` can disable this.
- `_atom_site_symmetry_multiplicity` is read and used for setting selection.

### Changed — bonding
- Shannon effective ionic radii extend the cation-anion acceptance window
  (anglesite Pb-O, cerussite Pb-O, barite/celestine Ba/Sr-O) while covalent
  radii remain the primary filter.
- Metal-metal contacts are rejected whenever anions are present (Ti-Ti in
  rutile, Al-Al in corundum, Si-Si and Mg-Mg were previously accepted).
- Oxyanion centres (S/P/C/N/B/Si/As/Se bonded to >=2 O) no longer bond directly
  to metals (fixes S-Sr and C-Ba artefacts in sulfates/carbonates).
- Coordination caps refined: O 4, Ti 6, Pb 9, Mg 6, Ca 10, Sr 12, Ba 12.
- Verification: rutile Ti=6/O=3 (12 bonds), corundum Al=6 (72 bonds),
  barite Ba=12/S=4, celestine Sr=12/S=4, spinel Mg=4/Al=6, anglesite Pb=12 with
  no Pb-S bonds; all 245 library structures still parse with 0 failures.

### Added — GPU utilisation
- Dynamic resolution controller driven by GL timer queries: 0.60x–1.25x scene
  scaling, +0.05 steps when GPU time < 9 ms, -0.05 near the 14 ms budget.
- Manual render-scale slider (0.50x–1.50x) and dynamic toggle in the Performance
  module; output/scene resolution and actual scale are shown.
- Scene target is capped at 6 Mpixel (and MSAA is reduced for large captures) so
  supersampling cannot exhaust GPU memory on 4K/HiDPI windows.
- UI stays at native resolution; only the 3D scene is scaled and upsampled.

### Added — export and view
- Toolbar Export menu: PNG, CIF (asymmetric unit + symmetry operations) and
  XYZ (expanded cell). Ctrl+S remains quick PNG export.
- Core round-trip test writes CIF and XYZ and reloads both (atoms and space group).
- Render → View group: auto-spin (speed 0.05–1.50 rad/s, pauses while dragging),
  field of view 20–80°, reset view parameters.
- Structure → "Copy structure summary" writes formula, space group, cell,
  atom/site/bond counts, volume and source path to the clipboard.

### Tests
- Space-group suite checks all 530 settings and all 230 default groups for
  identity, distinct operations, general-position multiplicity and closure;
  plus symbol/Hall resolution and Fd-3m origin-choice orbits.
- CIF suite: symbol-only, IT-number-only, Hall-only, identity-only, rutile,
  diamond choice 1, explicit choice 2, unknown symbol, multi-block, uncertainties.
- Library corpus: 245 CIFs, 0 parse failures.
- Interaction suites: `redesign.txt` 255 ops, `render_scale.txt` 28 ops,
  `view_controls.txt` 29 ops, all 0 failures (includes scale automation, CIF/XYZ
  save, auto-spin/FOV, performance panel).
## [1.1.0] — 2026-12-07

Professional visual and interaction redesign. No change to the crystallographic
data model, parsers or bond perception.

### Changed — design system
- Replaced the midnight-mint palette with a restrained graphite/cyan-teal
  scientific system (`#11161D` surfaces, `#E6EBF1` text, `#45B8C8` accent);
  semantic colours are muted and only one accent hue is used for interaction.
- New type ramp (18/15/13/12/11 px), 4/8 px spacing, 5–10 px radii; removed
  letter-spacing hacks and switched numeric fields to tabular/mono only where
  alignment matters.
- All panels, controls, tooltips, scrollbars and overlays now use the shared
  design tokens in `Theme.h`; no screen-local colours remain.

### Changed — shell and inspector
- Rebuilt the toolbar: brand, document identity, formula/space group/atom count,
  import, export, library, language and native window controls.
- New 8-module navigation rail: Structure, Atoms, Bonds, Cell, Polyhedra,
  Analysis, Render, Performance, plus Settings/Library/Help utilities.
- Reorganised the inspector into collapsible groups inside every module;
  panel is resizable (260–440 px) and scrollable.
- Performance monitor no longer covers the structure by default: `F1` opens the
  Performance module; the optional floating monitor is off unless enabled.
- New viewport HUD: document chip, compact view controls, orientation compass,
  scale bar, measurement endpoint rings and floating value chips.
- Library modal, empty state, progress indicator, hover card and toasts rebuilt
  on the new system; removed heavy glass/gradient/shadow stacking.

### Changed — interaction
- Added `Ui::HitTest` so custom chrome (title bar, rail, viewport pills) shares
  the same hover/press/release semantics as regular widgets; title-bar button
  clicks no longer start a window move.
- Fixed a missing `camera_.Update` call: focus, fit, reset, axis views and
  orthographic changes now animate smoothly instead of jumping or not moving.
- Scene rebuilds update camera bounds passively, so Fit/Reset keep working after
  supercell, boundary or polyhedra changes; the first document still auto-fits.
- `Esc` now exits measurement mode; `F1` toggles the performance module; added
  Fit (`F`/`R`), Home, 1–6 axis views, 0 isometric, arrow-key orbit, +/- zoom,
  `D`/`A` measurement shortcuts.
- Fixed atom-label projection offset; measurement overlays gained a dark
  underlay, endpoint markers and on-canvas value chips.
- New deterministic interaction suite (`tests/interaction/*.txt`) driving the
  real window via `--script`; the redesign suite performs 255 operations and
  asserts module tabs, toggles, sliders, steppers, groups, library search,
  keyboard shortcuts, panel resize and window resize.

### Changed — 3D rendering
- Default atom material is now a restrained scientific PBR sphere (soft key,
  cool fill, hemispheric ambient, two-scale highlight, baked AO) with optional
  gemstone optics; no default bloom, grain or neon rim.
- Bonds are matte satin capsules, thinner (0.05 Å) with darkened contact zones;
  polyhedra use desaturated translucent faces with neutral slim edges, hide
  their centre atoms and their bonds.
- Backdrop is a low-contrast graphite gradient with optional neutral floor grid;
  cell frame is a thin low-saturation neutral line with optional subcell grid.
- Fixed high-resolution captures using the window viewport for ray
  reconstruction, which flattened sphere normals in offscreen renders.
- Measurement markers and polyhedron edge tinting added to the overlay pass.

### Added
- Automation commands: `clickid`, `clickidfrac`, `clickatom`, `clickviewport`,
  `dragid`, `state`, `dumpui`, `expect`, `expectatleast`, module/scene controls.
- Per-module performance breakdown and real GL timer data in the inspector.
## [1.0.0] — 2026-12-07

First release. A complete, self-contained crystallography studio for Windows x64.

### Added — crystallography core
- CIF parser with symmetry operations, occupancy, anisotropic displacement fields,
  chemical formulas with Unicode subscripts, space-group detection and cell metrics.
- XYZ and VESTA parsers.
- Complete space-group operation generator for all 230 space groups, including
  origin-choice handling (verified for diamond/Fd-3m and halite/Fm-3m).
- Chemistry-aware bond perception: covalent-radius tolerance, electronegativity and
  valence rules, cation–cation guards, hydrogen-bond detection, live tolerance adjustment.
- Periodic supercell materialisation for atoms, bonds, boundary images and polyhedra.
- Automatic coordination-polyhedron construction (convex hull, edges, translucent faces)
  with the central atom hidden while polyhedra are shown.
- Fractional-space clipping of bonds at cell faces for orthorhombic, monoclinic,
  tetragonal, trigonal and triclinic cells.
- Full cell transformation, cell volume, formula-unit and density metadata.
- Bilingual (Chinese/English) element names and 118-element reference table with
  gemstone optical parameters.

### Added — rendering
- OpenGL 4.6 core renderer with a self-contained WGL loader (no GLEW/GLAD).
- Gemstone atom shading: instanced analytic sphere impostors, Fresnel, Beer–Lambert
  absorption, chromatic dispersion, procedural studio area lights (rectangular softboxes,
  strip lights, bounce cards, dark flags), caustics, micro-facet sparkle and baked AO.
- HDR pipeline: RGBA16F MSAA 1×/2×/4×/8×, SSAO with bilateral blur, bloom mip chain,
  ACES tonemapping and filmic grading.
- Procedural studio background: gradient, horizon glow, floor grid, haze and vignette.
- Instanced bond capsules, polyhedra, decoration lines and measurement overlays.
- Async scene builder with worker pool, progress reporting and cooperative cancellation.
- High-resolution PNG export (2×/4×) through WIC with automatic GPU-memory guarding.

### Added — interface
- Frameless, DPI-aware custom window (WM_NCCALCSIZE client chrome, rounded corners,
  dark frame, native resize hit testing, snap/maximise, drag and drop).
- GPU UI toolkit: SDF rounded rectangles, gradients, borders, shadows, glassmorphism blur,
  R8 glyph atlas with GDI+ rasterisation, buttons, icon buttons, toggles, sliders,
  segmented controls, steppers, list rows, swatches, text fields, progress rings,
  sparklines, scroll areas, tooltips and animation helpers.
- Five panels: Structure, Appearance, Measure, Render, Settings; collapsible side rail.
- Crystal library modal with 247 built-in structures and full-text search.
- Real-time performance monitor (F1): FPS, frame time, CPU render/UI time, GPU scene/post
  time, draw calls, instance counts, worker threads and a GPU budget bar.
- Distance and angle measurement with rubber-band preview, result list, copy/clear.
- Atom picking with hover/selection highlight rings.
- Bilingual Chinese/English UI with live switching.
- Keyboard shortcuts, window screenshots (F12), shader hot reload (F5).
- Complete command-line interface for offscreen screenshots, benchmarks and automation.

### Added — engineering
- One-command build script (`build.ps1`) locating MSVC, CMake and Ninja automatically.
- Embedded shader bundle plus on-disk development shaders and hot reload.
- Core unit tests covering parsers, symmetry, bonding and scene construction.
- Portable packaging script (`tools/package.ps1`).
- Extensive documentation (`README.md`, this changelog, architecture notes).

### Fixed during development
- Symmetry origin choice 2 for space group 227 expanded diamond to 48 atoms; corrected to
  origin choice 1 and added cross-site duplicate merging.
- Degenerate UI quad indices produced invisible vertices and misplaced text.
- UI drawn into the scene viewport region after `glViewport` was left at the 3D rect.
- Bond clipping now uses fractional space and CPU-side segment clipping to avoid
  shader precision issues on triclinic cells.
- Screenshot and benchmark paths set the camera viewport to the actual 3D region.
- Scene builder no longer reports truncation when boundary atoms are intentionally hidden.
