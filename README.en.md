# crystal++

[Download the source ZIP](https://github.com/gagesulfonium-ui/crystalpp-public/archive/refs/heads/main.zip) · [Build from source](#building) · [MIT](LICENSE)

**A professional crystallography visualization workstation for Windows**

crystal++ is a native C++ crystal structure viewer built from scratch. It renders
publication-grade atoms, chemical bonds and coordination polyhedra with OpenGL 4.6,
parses CIF / XYZ / VESTA files, derives chemical bonds automatically, and ships a
complete, restrained, genuinely usable GPU-drawn interface. No third-party UI
toolkit, no runtime dependencies.

> Version 1.6.0 · Windows x64 · C++20 · OpenGL 4.6 · portable single-file executable (~1.7 MB)

[中文](README.md) | **English**

![crystal++ overview](docs/screenshots/overview.png)

---

## 1.6 Transparent gemstones and real glass layering

The see-through quality of gemstones in the reference photos comes from light
passing through and accumulating. This release changes gem mode from single-layer
opaque shading to **sorted transparency**:

- Gem spheres are sorted **back-to-front** by camera distance and drawn with depth
  writes disabled, so several gems show through each other like glass instead of
  being covered by whichever sphere happens to be drawn last.
- Opaque bonds and polyhedra are drawn first, transparent gems afterwards; a gem
  near the camera correctly occludes the bonds behind it, which removes much of the
  "bonds poking through gems" clutter.
- Fragment alpha follows transmission, roughness and edge Fresnel: coloured
  minerals read more solid, clear crystals more transparent, and edges brighter.
- The transparent path is enabled only for gem mode and atom counts ≤ 4096;
  scientific mode and oversized scenes keep opaque depth writes, avoiding the
  sorting cost and the associated artefacts.
- Coloured studio bokeh, dispersion fire and internal cracks are retained.

## 1.5.1 Cell boundary and supercell logic fixes

Addressing the report that "after 2×2×2 repetition the cell frame, visible atom
count and bond display no longer agree":

- **Boundary copies**: with "boundary atoms" off, atoms sitting on an outer cell
  face now get a periodic copy on the opposite face as well, and bonds fold to the
  nearest in-cell image, so no half-bond sticks out of the cell frame. NaCl 2×2×2
  goes from 64 core atoms to 125 *visible* atoms (64 core + 61 boundary copies);
  turning off "cell display → boundary copies" returns it to 64.
- **Split counters**: the panel now shows *repeat*, *visible atoms*, *supercell
  size* and *supercell volume* together, and makes explicit that a/b/c and volume
  are **unit-cell values**; the "unit cell parameters" group is independent of the
  supercell frame, so a 5.64 Å cell edge is no longer misread as an 11.28 Å
  supercell edge.
- **Cell frame on top**: the frame is drawn as an overlay and stays readable behind
  atoms; the `boundary atoms` switch still controls only the outer coordination
  images and remains separate from cell boundary copies.
- Copies are display-only: structure, fractional coordinates, bond table and CIF
  export are untouched.

- **Gemstone optics enhancement**: violet / cyan / orange studio background, coloured
  softboxes, stronger dispersion fire and internal cracks, following the new
  reference images. Gem mode is still an explicit toggle; scientific PBR and the
  dark interface are unchanged by default.

## 1.5 Gemstone optics and reference-driven visual refinement

This release followed the supplied CrystalMaker interface and gemstone photographs
and concentrated on "gemstone optics" and structure browsing:

- **Cut-gem optics**: gem mode now uses 32-facet cut normals, a bright studio
  softbox environment, faceted reflection / refraction, dispersion fire, internal
  cracks and inclusions, and a thin-film iridescent rim. Colour saturation feeds
  crack intensity, so both transparent crystals and coloured minerals gain a
  layering closer to gem photography.
- **Element legend**: a compact legend (colour, element, atom count) in the top
  right of the viewport, toggled under *Atoms → labels and aids*.
- **Position list**: the atoms panel gains a site table showing label, fractional
  coordinates and occupancy; clicking any row selects the matching atom.
- **Notes**: the structure panel gains a CIF / parse notes area that wraps long text
  and offers one-click copy.
- Scientific PBR remains the default material; gemstone optics is an explicit
  toggle and does not interfere with day-to-day crystallographic reading.

## 1.4 Atom / cell editing with undo and redo

Version 1.4 brings back the original application's document editing, and keeps every
edit undoable and exportable.

- **Edit atom (F2)**: change element, fractional coordinates and occupancy; add and
  delete atoms. Editing applies to the atoms expanded in the current unit cell,
  which suits quick corrections and teaching demonstrations.
- **Edit cell (Ctrl+E)**: change a/b/c and α/β/γ. Fractional coordinates are
  preserved; Cartesian coordinates, bond lengths, volume, density and the scene are
  rebuilt automatically.
- **Undo / redo (Ctrl+Z / Ctrl+Y)**: up to 50 snapshots; structure, selection, bond
  table, topology highlight and window title are restored together.
- **Safe CIF export**: atom-level editing breaks the original asymmetric unit, so
  exporting CIF after atom edits automatically rewrites the structure as **P1**. A
  cell-only edit keeps the original space group and symmetry operations.
- **Modified state**: the window title shows `*`, the structure panel shows
  "modified", and the undo / redo buttons carry their enabled state.
- After an edit or undo the bonds are rebuilt, stale topology highlights cleared and
  the scene refreshed asynchronously, with the camera keeping its current view.

## 1.3 Periodic network topology and ring analysis

Version 1.3 adds one of the most important crystal-chemical tools of the original
application: **periodic network topology**.

- **Independent nets and translation families**: the periodic bond graph is reduced
  by its closed-circuit translation subgroup (row Hermite normal form), reporting
  the number of independent 3D nets, translation families, nodes / edges per cell
  and coordination environments. The sevenfold interpenetration demo correctly
  yields **7 nets**; the fivefold demo yields **5**.
- **Coordination sequence and shortest rings**: for the selected site, 1–5
  coordination shells and the shortest rings are computed. Diamond is 4-coordinate
  with 6-membered rings; cubic gauche nitrogen (cg-N) is 3-coordinate with
  10-membered rings.
- **Ring highlighting**: the shortest ring is drawn as a cyan polyline with marked
  vertices, updating live in the viewport as the selection changes.
- **Net display**: colour network edges by translation family, view a single net
  (paged, up to 7) or all of them; edges are expanded into every cell of the current
  supercell.
- **`.clnet` exchange**: a same-named `.clnet` connection table next to the CIF is
  loaded automatically; the panel can import and export CrystalLens-compatible
  periodic connection tables for molecule centres, hydrogen bonds or
  interpenetration models.
- **Examples and reset**: `examples/topology/` ships diamond, cg-N, sevenfold
  interpenetration (dia-c7-axial) and fivefold interpenetration
  (atc-dia-c5-centers) together with their `.clnet` tables; the analysis panel can
  load them in one click and clear topology highlighting.

## 1.2 Crystallography kernel, bonding and GPU updates

Version 1.2 moved the focus from appearance to "compute it right, bond it right,
use it fully":

- **Complete space-group database**: 530 Hall settings and 230 space groups are
  generated offline from the spglib database and linked in, with no runtime
  third-party dependency. CIFs that only give an H-M symbol, a Hall symbol or an IT
  number all expand correctly; for dual-origin settings (`Fd-3m :1/:2` and friends)
  the setting is chosen from site multiplicity and orbit size, and explicit
  symmetry operations always take precedence.
- **CIF parser improvements**: `_space_group_symop_operation_xyz` /
  `_symmetry_equiv_pos_as_xyz` loops, single-valued numbers with uncertainty
  (`5.640(2)`), unquoted symmetry operations, multi-block selection, and partial
  occupancy solid solutions at one position (e.g. spinel Mg/Al disorder) merged into
  the dominant element, avoiding duplicate atoms and duplicate bonds.
- **Bonding model improvements**: on top of covalent radius plus coordination
  saturation, a Shannon effective ionic-radius window is applied (fixing missed
  Pb–O and Ba–O bonds), metal–metal contacts are rejected when anions are present
  (Ti–Ti, Al–Al, Si–Si), and oxo-centred groups such as sulfate, carbonate,
  phosphate and silicate bond only through oxygen. Coordination numbers now match
  crystal chemistry: rutile Ti=6, corundum Al=6, barite Ba=12, spinel Mg=4 / Al=6.
- **GPU utilisation**: a dynamic resolution controller was added. GPU timer queries
  spend idle time on 0.60×–1.25× supersampling and step down as the 14 ms budget
  approaches; scenes are capped at 6 Mpixel to avoid 4K / HiDPI memory blow-ups.
  The performance panel gains a *render resolution* group (output / scene size,
  actual scale, dynamic toggle) and the UI always draws at native resolution.
- **Structure export**: the toolbar export menu covers PNG, CIF (with symmetry
  operations) and XYZ (expanded cell); CIF / XYZ round-trip read / write is covered
  by the core tests.
- **View and summary**: auto-rotation with adjustable speed, field of view
  (20–80°) and "copy structure summary"; the render panel gains a *view* group.

## 1.1 Design refactor: professional scientific visualization

Version 1.1 rebuilt the entire visual system, information architecture and
interaction logic. The goal was not a "prettier interface" but an application that
looks and behaves like mature commercial scientific software.

### Colour system

| Purpose | Colour |
|---|---|
| Main background | `#11161D` |
| Toolbar / side panel | `#171D26` |
| Secondary panel | `#1C2430` |
| Control background | `#222C38` |
| Divider | `#303B48` |
| Primary text | `#E6EBF1` |
| Secondary text | `#9AA7B5` |
| Tertiary text | `#697787` |
| Accent | `#45B8C8` |
| Hover | `#55CAD8` |

The whole interface uses a single cyan-teal interaction accent. Element colours
follow the CPK / Jmol convention and can be customised in the element editor. There
are no large fluorescent areas, neon gradients or stacked glassmorphism effects.

### Typography

- Chinese: Segoe UI Variable / Microsoft YaHei UI; English: Segoe UI Variable;
  numbers and coordinates: Cascadia Mono (used sparingly).
- Type scale: 18 (module titles), 15 (brand), 13 (body), 12 (controls),
  11 (secondary), 11 (monospaced values).
- No artificial letter-spacing; Chinese is set at natural glyph rhythm and numeric
  values are aligned with a monospaced face.
- Line height and padding follow a 4/8 px system; panel radius 8–10, buttons 5,
  inputs 5, tags 4.

### Information architecture

The left navigation bar provides 8 functional modules, with settings, crystal
library and help at the bottom:

| Module | Contents |
|---|---|
| Structure | Chemical formula, space group, volume, density, atoms / sites, element composition, source file |
| Atoms | Display style, atom radius, boundary copies / boundary atoms, labels / legend, position list, element colours and radii, material (scientific / gemstone optics) |
| Bonds | Bond tolerance, hydrogen bonds, recompute, visibility, bond thickness, colour mode, bond-length statistics |
| Cell | a/b/c supercell (1–16), cell wireframe, sub-cell grid, structure axes, boundary atoms, cell parameters |
| Polyhedra | Visibility, transparency, edges, centre elements, coordination-number distribution |
| Analysis | Periodic network topology, ring analysis, `.clnet` import / export, distance and angle measurement, bond-length statistics, maximum coordination number, volume, hydrogen bonds |
| Render | Quality presets, MSAA, AO, exposure, bloom, vignette, grain, gemstone optics, dispersion, background, grid, fog, export |
| Performance | Live FPS / frame time, CPU / GPU stage timings, GPU utilisation, dynamic resolution, output / scene size, scene statistics, thread count |
| Settings | Chinese / English, floating performance monitor, shortcuts, version / GPU / OpenGL, crystal library directory, reset to defaults |

Every module is built from collapsible groups; the panel width can be dragged with
the handle on its right edge (260–440 px) and its content scrolls.

### 3D viewport

- A deep graphite, low-distraction background that keeps only a very light radial
  shading and vignette; the ground grid is off by default and can be enabled.
- The cell wireframe is now a desaturated neutral grey-blue thin line; the sub-cell
  grid can be disabled independently.
- Viewport controls (fit, reset, perspective / orthographic, export) are grouped in
  the top right, and the performance panel no longer covers the structure by default.
- The orientation compass, scale bar, measurement endpoint markers and floating
  value labels share neutral / gold annotation styling.
- Atoms use **scientific PBR** by default: a soft key light, cool fill light,
  hemispherical ambient light, dual-scale specular and baked AO, avoiding a plastic
  toy look. Gemstone optics (dispersion, internal refraction, caustics, micro
  facets) remain available as an option.
- Bonds are matte satin cylinders, 0.05 Å wide by default; the bond only darkens
  where its endpoint enters the atom surface, with no outer glow.
- Coordination polyhedra: reduced saturation and transparency, with neutral thin
  edges; showing a polyhedron automatically hides its centre atom and that atom's
  bonds.

---

## Features

### Crystallography kernel

- CIF / XYZ / VESTA parsing: unit cell, space group, symmetry operations, occupancy,
  chemical formula, provenance notes.
- **530 Hall settings / 230 space groups**: resolved by IT number, H-M symbol or Hall
  symbol; explicit operations take precedence; dual-origin settings are detected
  automatically, with site multiplicity and orbit size participating in the choice.
- Chemistry-aware bonding: covalent-radius tolerance, ionic-radius window,
  coordination saturation, metal–metal rejection, oxo-centred rules, hydrogen bonds;
  the tolerance is adjustable live.
- Supercells (1–16× along a/b/c) with periodic images; bonds are clipped in
  fractional space for triclinic cells.
- Coordination polyhedra via convex hull, plus coordination-number statistics.
- **Periodic network topology**: independent 3D nets / translation families, 1–5
  shells, shortest rings, per-net colouring and filtering, `.clnet` exchange.
- **Structure editing**: atom element / fractional coordinates / occupancy, add and
  delete atoms, cell parameters, 50-step undo / redo, P1 export after editing.
- **Gemstone optics**: faceted cut, studio softboxes, dispersion fire, cracks,
  inclusions and thin-film iridescence; the default scientific material is unchanged.
- **Information browsing**: element legend, position list, CIF notes with copy.
- Element table (118 elements with Chinese / English names, CPK colours, covalent and
  van der Waals radii, and the atomic masses needed for density).
- Structure export: CIF (asymmetric unit plus symmetry operations) and XYZ (expanded
  cell).

### Rendering

- OpenGL 4.6 core with a self-contained WGL loader; instanced billboards with
  analytic sphere intersection.
- HDR RGBA16F MSAA, SSAO, bloom, ACES tone mapping.
- Dual materials: scientific PBR and gemstone optics; area lights, Fresnel, AO,
  caustics, dispersion (optional).
- Large-structure optimisation: one draw call per primitive class, asynchronous
  scene construction, multithreaded AO, fractional-space clipping.
- High-resolution PNG export (1× / 2× / 4×, via WIC) with automatic VRAM guards; the
  toolbar export menu also offers CIF and XYZ.

### Interaction

- Orbit camera: smooth transitions, fit, reset, view along an axis (1–6), isometric
  (0), arrow-key rotation, +/- zoom.
- Mouse picking, hover info card, distance and angle measurement (endpoint rings,
  value labels and a result list).
- Crystal library (263 structures, full-text search over name / formula / space group
  / COD).
- Drag and drop, Ctrl+O import, Ctrl+S export, F12 window screenshot, F5 shader hot
  reload, Chinese / English switching.
- Auto-rotation, field of view, one-click structure summary copy, export menu
  (PNG / CIF / XYZ).
- Real performance monitoring from CPU timings and GL timer queries; F1 opens the
  sidebar performance module, G toggles the floating monitor.
- Dynamic resolution: GPU timings drive 0.60×–1.25× scene scaling; the performance
  panel shows the actual scale and can pin it manually.

---

## Screenshots

| Structure | Atoms |
| --- | --- |
| ![structure](docs/screenshots/overview.png) | ![atoms](docs/screenshots/atoms.png) |

| Bonds | Cell |
| --- | --- |
| ![bonds](docs/screenshots/bonds.png) | ![cell](docs/screenshots/cell.png) |

| Polyhedra | Analysis / measurement |
| --- | --- |
| ![polyhedra](docs/screenshots/quartz-polyhedra.png) | ![analysis](docs/screenshots/measurement.png) |

| Rendering | Performance (dynamic resolution) |
| --- | --- |
| ![render](docs/screenshots/render.png) | ![performance](docs/screenshots/performance.png) |

| Mineral bonding (anglesite, PbSO₄) | Export menu |
| --- | --- |
| ![anglesite](docs/screenshots/anglesite.png) | ![export](docs/screenshots/export-menu.png) |

| Periodic topology (sevenfold interpenetration + shortest rings) | Atom editing |
| --- | --- |
| ![topology](docs/screenshots/topology.png) | ![editing](docs/screenshots/editing.png) |

| Gemstone optics · element legend · position list |
| --- |
| ![gemstone](docs/screenshots/gemstone.png) |

| Crystal library | Settings |
| --- | --- |
| ![library](docs/screenshots/library.png) | ![settings](docs/screenshots/settings.png) |

---

## Controls

| Input | Action |
| --- | --- |
| Left drag | Orbit |
| Right / middle drag | Pan |
| Wheel | Zoom around the pointer |
| Click atom | Select |
| Double-click atom | Focus |
| `R` / `F` | Fit to view |
| `Home` | Reset view |
| `1`–`6` | View along ±a / ±b / ±c |
| `0` | Isometric view |
| Arrow keys / `+` `-` | Rotate / zoom |
| `M` | Measurement mode |
| `D` / `A` | Distance / angle measurement |
| `T` | Ball-and-stick → space-filling → polyhedra |
| `P` | Perspective / orthographic |
| `B` / `C` / `H` | Bonds / cell / atom labels |
| `L` | Switch Chinese / English |
| `F2` | Edit the selected atom |
| `Ctrl+E` | Edit cell parameters |
| `Ctrl+Z` / `Ctrl+Y` | Undo / redo |
| `F1` | Performance module |
| `G` | Floating performance monitor |
| Render → view | Auto-rotation, rotation speed, field of view (20–80°), reset |
| `F5` | Reload shaders |
| `F11` / `F12` | Maximise / window screenshot |
| `Tab` | Collapse the panel |
| `Esc` | Close popup / cancel measurement point / leave measurement / clear selection |
| `Ctrl+O` / `Ctrl+L` / `Ctrl+S` / `Ctrl+C` | Import / crystal library / export PNG / copy measurement |

---

## Building

Requires Windows 10/11 x64 and Visual Studio 2022 (MSVC v143 + Windows SDK). CMake
and Ninja do not need to be installed manually.

```powershell
# Run from the repository root
.\build.ps1              # Release build
.\build.ps1 -Clean       # clean rebuild (recommended after header changes)
.\build.ps1 -Run         # build then launch
```

Output: `build\bin\CrystalPP.exe` (with `shaders/`, `library/` and `examples/`
copied next to it).

Tests:

```powershell
.\build.ps1 -Target CrystalPPTests
.\build\bin\CrystalPPTests.exe
```

Interactive regression (scripts drive real window events):

```powershell
cd build\bin
.\CrystalPP.exe --script ..\..\tests\interaction\redesign.txt --script-out ..\..\_qa\run
.\CrystalPP.exe --script ..\..\tests\interaction\render_scale.txt --script-out ..\..\_qa\scale
.\CrystalPP.exe --script ..\..\tests\interaction\view_controls.txt --script-out ..\..\_qa\view
.\CrystalPP.exe --script ..\..\tests\interaction\topology.txt --script-out ..\..\_qa\topology
.\CrystalPP.exe --script ..\..\tests\interaction\topology_demo.txt --script-out ..\..\_qa\topology-demo
.\CrystalPP.exe --script ..\..\tests\interaction\editing.txt --script-out ..\..\_qa\editing
```

When a script fails the process returns 3 and writes `automation-log.txt`.

Run the tests above locally. This source distribution does not include prebuilt executables.

---

## Command line

```
CrystalPP.exe [options] [file.cif|file.xyz|file.vesta]

--screenshot <png>          Offscreen render and exit
--shot-ui                   Include the interface in the screenshot
--size <WxH>                Screenshot size
--scene <file>              Structure to load for screenshot / benchmark
--supercell <NxNxN>         Supercell
--boundary on|off           Boundary atoms
--polyhedra on|off          Coordination polyhedra
--style ball|fill|poly      Display style
--quality 0..3              Quality preset
--tab <name>                Startup module (structure/atoms/bonds/cell/polyhedra/analysis/render/performance/settings)
--library                   Open the crystal library at startup
--demo-measure              Create a sample distance measurement
--script <file>             Run an interactive regression script
--script-out <dir>          Output directory for script screenshots / state
--bench                     Render benchmark
--frames <N>                Benchmark frame count
--capture-window <png>      Run the window and save a window screenshot
--capture-delay <sec>       Window screenshot delay
--verbose / --version / --help
```

Example:

```powershell
CrystalPP.exe --screenshot .\quartz.png --shot-ui --size 3840x2160 `
  --scene library\quartz.cif --supercell 2x2x2 --polyhedra on --tab polyhedra
```

---

## Architecture

```
src/
  core/       math, cell, symmetry (including the generated SpaceGroupData), parsers,
              bonding, topology, scene building, async jobs
  gfx/        WGL / GL loader, shader library, render passes, UI renderer, glyph atlas
  platform/   borderless window, Win32 helpers, WIC PNG
  app/        AppEdit (atom / cell editing and undo), Theme (design tokens), UiKit (controls),
              AppChrome (shell), AppPanels (modules), Camera, AppAutomation (interactive
              regression), App (lifecycle and input)
assets/shaders/ 21 GLSL shaders (gem / bond / poly / line / background / post / ui)
library/      263 built-in CIF files + index.tsv
tests/        core tests (space-group closure, CIF, bonding, topology, export round-trip,
              all 263 library structures)
              interaction/redesign.txt (257 steps), render_scale.txt (28), view_controls.txt (43),
              topology.txt (21), topology_demo.txt (16), editing.txt (74)
```

Render loop: asynchronous scene construction → instance upload → scene FBO
(background / atoms / bonds / polyhedra / decoration / measurement overlay) →
AO / bloom / composite → blit to the window → GPU-drawn UI and glass / annotation
layer.

---

## Performance

Test platform: Intel Arc B390, 1600×1000, MSAA 4×, Release.

| Structure | Atoms | Bonds | Frame time |
| --- | ---: | ---: | ---: |
| NaCl 8×8×8 | 4,096 | 12,288 | 2.9 ms |
| NaCl 16×16×16 | 32,768 | 98,304 | 5.1 ms |
| NaCl 64,000 atoms | 64,000 | 192,000 | 6.5 ms |
| NaCl 110,592 atoms | 110,592 | 331,776 | 8.0 ms |

---

## Known limitations and roadmap

- A few features of the original application are still being ported: the polyhedron
  geometry editor, multiple windows, in-cell roaming and settings persistence.
- The topology panel shows at most the first 7 net indices; with very large
  supercells the network edge count grows linearly and there is no
  topology-specific clipping yet.
- Bonding already applies ionic radii and oxo-centred rules, but bond valence,
  oxidation-state inference and per-pair rules still need work; complex metal
  clusters and mixed-valence compounds may need a manual tolerance.
- CIF support covers explicit operations, symbol / Hall / number resolution and
  dual-origin selection; unconventional Hall settings and some disorder-group labels
  can still be extended.
- Dynamic resolution is implemented and GPU-timer driven; driver-side clipping,
  indirect drawing and compute-shader post-processing remain future optimisation
  work.
- Anisotropic displacement parameters are parsed but thermal ellipsoids are not drawn
  yet; advanced analyses such as PDF or electron density are not implemented.
- Multiple windows and settings persistence are not supported; CIF export writes the
  asymmetric unit and does not preserve the original comments or experimental
  metadata.

---

## License

MIT License — see [LICENSE](LICENSE).

The generated space-group table is derived from the spglib symmetry database
(BSD-3-Clause); see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
