# dxf-profile-auditor

[![ci](https://github.com/andrew-myers-collab/dxf-profile-auditor/actions/workflows/ci.yml/badge.svg)](https://github.com/andrew-myers-collab/dxf-profile-auditor/actions/workflows/ci.yml)

Flat-pattern DXF files for laser, waterjet, and punch work often fail at the machine because of open
contours, duplicate lines, and zero-length entities that are hard to see in a viewer. `dxfaudit` reads an
ASCII DXF file, chains the 2D profile entities into contours, reports each defect with a rule ID, and
prints the bounding box, cut length, and pierce count. It is a small C++17 command-line tool with no
third-party library.

## Quick start

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
./build/dxfaudit demo demo-out            # Windows: .\build\Release\dxfaudit.exe demo demo-out
./build/dxfaudit check demo-out/open_gap.dxf
ctest --test-dir build -C Release
```

Commands:

```
dxfaudit check PATH... [--tol T] [--format text|json] [--disable ID,ID]
dxfaudit stats FILE [--tol T] [--format text|json]
dxfaudit svg FILE -o OUT.svg [--tol T]
dxfaudit generate NAME OUT.dxf
dxfaudit demo DIR
dxfaudit demo DIR --extended          # also writes and checks the extra samples (curves, blocks, layers)
```

Options for `check`, `stats`, `svg`, and `demo` (all off by default; without them the output is the same as
in version 1.0.0):

```
--measure-curves        measure ELLIPSE and SPLINE (else GEO006)
--expand-blocks         expand INSERT from the BLOCKS section (else GEO007)
--layers L,L            only these layers form contours
--ignore-layers L,L     leave these layers out (wins over --layers)
```

PATH is a file or a folder (all `*.dxf`, not recursive, sorted by name). The default tolerance is 0.001
drawing units. Exit codes: 0 = no error findings (warnings allowed), 1 = one or more error findings,
2 = usage error, unreadable file, or a file that is not ASCII DXF.

## Sample output

Real output of the `Demo` step of the GitHub Actions run (Linux GCC job; 40 of 40 CTest tests passed on
Linux GCC and Windows MSVC). Command: `./build/dxfaudit demo demo-out`.

```
demo-out/branch.dxf: GEO005 error: branch: 3 entity ends meet at (50.0000, 0.0000) (entity #1, handle 1A, layer CUT)
demo-out/branch.dxf: GEO005 error: branch: 3 entity ends meet at (50.0000, 60.0000) (entity #4, handle 1D, layer CUT)
demo-out/branch.dxf: bbox 100.0000 x 60.0000 mm  cut 405.1327 mm  pierces 2
demo-out/clean_plate.dxf: OK  bbox 100.0000 x 60.0000 mm  cut 361.6814 mm  pierces 3
demo-out/duplicates.dxf: GEO002 error: duplicate of entity #1 (entity #5, handle 1E, layer CUT)
demo-out/duplicates.dxf: GEO002 error: duplicate of entity #3 (entity #6, handle 1F, layer CUT)
demo-out/duplicates.dxf: bbox 100.0000 x 60.0000 mm  cut 520.0000 mm  pierces 1
demo-out/extras.dxf: GEO006 warning: SPLINE is not measured; cut length is too low (entity #2, handle 1B, layer CUT)
demo-out/extras.dxf: GEO007 warning: TEXT is not part of the cut profile (entity #3, handle 1C, layer CUT)
demo-out/extras.dxf: GEO009 error: extrusion (1.0000, 0.0000, 0.0000) is not (0,0,1) or (0,0,-1); entity skipped (entity #4, handle 1D, layer CUT)
demo-out/extras.dxf: UNIT001 warning: $INSUNITS is missing; units are unknown
demo-out/extras.dxf: bbox 100.0000 x 60.0000 unitless  cut 320.0000 unitless  pierces 1
demo-out/mirrored_arc.dxf: OK  bbox 10.0000 x 10.0000 mm  cut 35.7080 mm  pierces 1
demo-out/near_miss.dxf: GEO001 error: open contour end at (99.9950, 0.0000) (entity #2, handle 1B, layer CUT)
demo-out/near_miss.dxf: GEO001 error: open contour end at (100.0000, 0.0000) (entity #3, handle 1C, layer CUT)
demo-out/near_miss.dxf: GEO004 warning: near miss: open ends (99.9950, 0.0000) and (100.0000, 0.0000) are 0.0050 apart (entity #3) (entity #2, handle 1B, layer CUT)
demo-out/near_miss.dxf: GEO008 error: no closed contour in file
demo-out/near_miss.dxf: bbox 100.0000 x 60.0000 mm  cut 319.9950 mm  pierces 1
demo-out/not_dxf.dxf: DXF001 error: not an ASCII DXF file
demo-out/open_gap.dxf: GEO001 error: open contour end at (99.5000, 0.0000) (entity #2, handle 1B, layer CUT)
demo-out/open_gap.dxf: GEO001 error: open contour end at (100.0000, 0.0000) (entity #3, handle 1C, layer CUT)
demo-out/open_gap.dxf: GEO008 error: no closed contour in file
demo-out/open_gap.dxf: bbox 100.0000 x 60.0000 mm  cut 319.5000 mm  pierces 1
demo-out/zero_length.dxf: GEO003 error: zero-length line (length 0.0000) (entity #5, handle 1E, layer CUT)
demo-out/zero_length.dxf: GEO003 error: ARC radius 0.0000 is below tolerance (entity #6, handle 1F, layer CUT)
demo-out/zero_length.dxf: bbox 100.0000 x 60.0000 mm  cut 320.0000 mm  pierces 1
9 file(s), 14 error(s), 4 warning(s)
```

JSON (`check --format json demo-out/open_gap.dxf`), from the same run:

```json
{"files":[{"file":"demo-out/open_gap.dxf","units":"mm","bbox":[0.0000,0.0000,100.0000,60.0000],"cut_length":319.5000,"contours":1,"closed":0,"open":1,"outer_area":0.0000,"findings":[{"rule":"GEO001","severity":"error","entity":2,"handle":"1B","message":"open contour end at (99.5000, 0.0000)","x":99.5000,"y":0.0000},{"rule":"GEO001","severity":"error","entity":3,"handle":"1C","message":"open contour end at (100.0000, 0.0000)","x":100.0000,"y":0.0000},{"rule":"GEO008","severity":"error","entity":0,"handle":"","message":"no closed contour in file","x":0.0000,"y":0.0000}]}],"summary":{"files":1,"errors":3,"warnings":0}}
```

SVG preview of `open_gap.dxf`, from the same run (artifact `samples`). Closed contours are black, open
contours are red, and each open end has a red circle.

![open_gap preview](docs/open_gap.svg)

## Rules

| ID | Severity | Fires when |
|---|---|---|
| GEO001 | error | A contour has a node of degree 1 (open contour). One finding per open end, with x, y. |
| GEO002 | error | Two entities have the same geometry within tol (a reversed LINE counts; arcs: same center, radius, end points, and midpoint). |
| GEO003 | error | Zero length: line or polyline segment shorter than tol, arc or circle radius below tol, or arc length below tol. |
| GEO004 | warning | Two open ends are closer than `10 * tol` but farther than tol (near miss). The message gives the gap. |
| GEO005 | error | A node has degree 3 or more (branch). |
| GEO006 | warning | SPLINE or ELLIPSE found; it is not measured, so the cut length is too low. With `--measure-curves`: only for a fit-point spline (`fit-point spline is not measured`) or bad data (`bad spline data`, `bad ellipse data`). |
| GEO007 | warning | TEXT, MTEXT, DIMENSION, INSERT, HATCH, or POINT in ENTITIES (not part of the cut profile). With `--expand-blocks`, INSERT is expanded instead. |
| GEO008 | error | No closed contour in the file. |
| GEO009 | error | Extrusion is not (0,0,1) or (0,0,-1) (3D entity). The entity is skipped. |
| UNIT001 | warning | `$INSUNITS` is missing or 0. |
| BLK001 | error | `--expand-blocks`: INSERT nesting deeper than 8 levels (the deeper INSERT is not expanded), or more than 100000 block entities in one file. |
| BLK002 | error | `--expand-blocks`: non-uniform INSERT scale on an ARC, CIRCLE, or polyline bulge arc. That arc or circle is skipped. |
| BLK003 | error | `--expand-blocks`: INSERT names a block that is not in the BLOCKS section. |
| LAY001 | warning | `--layers` / `--ignore-layers`: one finding per left-out layer, with the entity count (`layer DIM: 3 entity(s) left out`). |
| DXF001 | error | The file is not ASCII DXF (non-integer group code or odd line count), or cannot be read. |

`--disable GEO004,UNIT001` turns rules off. It accepts the BLK and LAY IDs too. An unknown rule ID is a usage error (exit 2).

## Metrics and formulas

- Arc end points: `p = c + r(cos a, sin a)`; sweep = `end - start`, normalized to (0, 360] degrees.
- Bulge `b` between P0 and P1, chord `c`: `theta = 4 atan(b)`, `r = c / (2 |sin(theta/2)|)`,
  arc length = `|theta| r`.
- Cut length = line lengths + arc lengths (`|sweep| r`) + circle lengths (`2 pi r`).
- Bounding box: all end points, plus the axis extreme points (0, 90, 180, 270 degrees) inside each arc
  sweep; a circle adds center +/- r.
- Pierce count = closed contours + open contours.
- `outer_area` (in `stats` and JSON): the largest closed contour, by the shoelace formula over the nodes
  plus `0.5 r^2 (theta - sin theta)` for each arc.

Curves (`--measure-curves`):

- ELLIPSE: center 10/20, major axis end 11/21 (relative to the center), ratio 40, start and end parameter
  41/42 in radians. Point at t: `c + cos t * M + sin t * ratio * perp(M)`, `perp(x, y) = (-y, x)`. Center and
  axis are world points; extrusion (0,0,-1) puts the minor axis on the other side (`-perp(M)`). The sweep is
  `end - start` in (0, 2 pi]; a sweep below 1e-9 rad is a full turn.
- Ellipse length: composite Simpson's rule with 1024 intervals on `|dP/dt|`. For chaining, the bounding box,
  and the SVG, the ellipse is a polyline with 64 points per full turn (pro rata).
- SPLINE: degree 71, knot count 72, control point count 73, knots 40, control points 10/20, weights 41
  (default 1). De Boor's algorithm (rational form when weights are present) at `16 * control points`
  parameter steps from knot `degree` to knot `control points`. Length = polyline length; the ends are the
  first and last evaluated point. Counts that do not agree give GEO006 `bad spline data`.
- `outer_area` adds the area between each flattened curve and its chord.

Blocks (`--expand-blocks`):

- A block point p maps to `insert + R(rotation) * (S * (p - base))` (INSERT 10/20, 41/42 scale, 50 rotation
  in degrees; BLOCK base 10/20). Nested maps compose. An INSERT with extrusion (0,0,-1) mirrors X.
- Expanded geometry keeps the INSERT entity number and handle, so findings point to the INSERT.
- An arc or circle keeps its shape under rotation, uniform scale, and mirror; any other scale gives BLK002.
- Block entities on layer `0` take the layer of the INSERT (for the layer rules).

Layers (`--layers`, `--ignore-layers`): an entity on a left-out layer is not in the geometry, the metrics, or
the other findings. Names compare without case. An empty layer name counts as `0`.

Check value from the `clean_plate` sample: `2(90 + 50) + 2 pi 5 + 2(2 pi 4) = 361.6814`, 3 pierces.

## Design notes

- **Tolerance.** One value, `--tol`, in drawing units. It sets the snap distance, the zero-length limit,
  the duplicate match distance, and the near-miss band (tol to 10 tol). Floats are never compared with `==`.
- **Snapping.** End points go into a grid hash with cell size tol. A new point joins an existing node when
  it is within tol; the 3 x 3 neighbor cells are searched, so no match is missed at a cell edge. A contour
  is a connected component of segments; it is closed when every node has degree 2. A circle is one closed
  contour.
- **OCS.** ARC, CIRCLE, LWPOLYLINE, and 2D POLYLINE are in the object coordinate system. With extrusion
  (0,0,-1) the tool mirrors X (`x -> -x`), maps arc angles to `180 - end` and `180 - start`, and flips the
  sign of bulges. LINE points are world coordinates, so a LINE is not mirrored.
- **Duplicates and zero-length pieces.** A later duplicate (GEO002) and a zero-length piece (GEO003) are
  left out of the contours, so they do not also show as branches. Cut length still counts a duplicate,
  because the machine would cut it twice.
- **Folder scans.** A bad file named on the command line gives exit 2. A bad file found in a folder scan is
  a DXF001 error finding (exit 1), so the other files in the folder still get checked.
- **Output.** Numbers print with 4 decimals. JSON is written by hand. File-level findings (GEO008,
  UNIT001, DXF001) have entity 0 and no entity suffix in text output.

## Limits

- ASCII DXF only. Binary DXF and DWG give DXF001; they are not read.
- Curves are measured only with `--measure-curves`. A fit-point spline (no control points) is not measured.
  Spline length is a polyline length with `16 * control points` steps, so it is a little low on tight bends.
- Blocks are expanded only with `--expand-blocks`. MINSERT rows and columns (70/71) and ATTRIB are not read.
- No self-intersection check, no repair, no nesting, no kerf compensation.
- The tool reports what it checked. A file with no findings is not proof that it is ready for a machine.

## Data

All data is synthetic. The samples come from `dxfaudit generate` / `dxfaudit demo` (layer `CUT`, handles
`1A`, `1B`, ...), plus one hand-written file, `samples/open_line.dxf`. No real parts or drawings.

| Sample | Expected findings |
|---|---|
| clean_plate | none |
| open_gap | GEO001 x2, GEO008 |
| near_miss | GEO001 x2, GEO004, GEO008 |
| duplicates | GEO002 x2 |
| zero_length | GEO003 x2 |
| branch | GEO005 x2 |
| extras | GEO006, GEO007, GEO009, UNIT001 |
| mirrored_arc | none |
| not_dxf | DXF001 (exit 2 when named directly) |

Extra samples, written by `demo DIR --extended` and `generate NAME`:

| Sample | Without flags | With the flag |
|---|---|---|
| curves | GEO006 x3, GEO008 | `--measure-curves`: none (2 closed contours) |
| blocks | GEO007 x2, GEO008 | `--expand-blocks`: none (6 closed contours, cut `640 + 40 pi = 765.6637`) |
| layers | GEO001 x2, GEO007 | `--ignore-layers DIM,NOTES`: LAY001 x2 |

Reference: Autodesk DXF Reference (group codes for HEADER and ENTITIES, LWPOLYLINE bulge, OCS arbitrary axis).

## License

MIT, see [LICENSE](LICENSE).
