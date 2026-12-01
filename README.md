# dxf-profile-auditor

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
```

PATH is a file or a folder (all `*.dxf`, not recursive, sorted by name). The default tolerance is 0.001
drawing units. Exit codes: 0 = no error findings (warnings allowed), 1 = one or more error findings,
2 = usage error, unreadable file, or a file that is not ASCII DXF.

## Sample output

Pending CI. The text below shows the output format; it will be replaced with the real output of the
`Demo` and `Feature samples` steps of the GitHub Actions run.

```
demo-out/clean_plate.dxf: OK  bbox 100.0000 x 60.0000 mm  cut 361.6814 mm  pierces 3
demo-out/open_gap.dxf: GEO001 error: open contour end at (99.5000, 0.0000) (entity #2, handle 1B, layer CUT)
...
9 file(s), E error(s), W warning(s)
```

JSON (`check --format json`), pending CI:

```
{"files":[{"file":"demo-out/open_gap.dxf","units":"mm","bbox":[...],"cut_length":...,"contours":1,
"closed":0,"open":1,"outer_area":0.0000,"findings":[{"rule":"GEO001","severity":"error","entity":2,
"handle":"1B","message":"open contour end at (99.5000, 0.0000)","x":99.5000,"y":0.0000},...]}],
"summary":{"files":1,"errors":3,"warnings":0}}
```

SVG preview: pending CI (artifact `samples`, file `open_gap.svg`). Closed contours are black, open
contours are red, and each open end has a red circle.

## Rules

| ID | Severity | Fires when |
|---|---|---|
| GEO001 | error | A contour has a node of degree 1 (open contour). One finding per open end, with x, y. |
| GEO002 | error | Two entities have the same geometry within tol (a reversed LINE counts; arcs: same center, radius, end points, and midpoint). |
| GEO003 | error | Zero length: line or polyline segment shorter than tol, arc or circle radius below tol, or arc length below tol. |
| GEO004 | warning | Two open ends are closer than `10 * tol` but farther than tol (near miss). The message gives the gap. |
| GEO005 | error | A node has degree 3 or more (branch). |
| GEO006 | warning | SPLINE or ELLIPSE found; it is not measured, so the cut length is too low. |
| GEO007 | warning | TEXT, MTEXT, DIMENSION, INSERT, HATCH, or POINT in ENTITIES (not part of the cut profile). |
| GEO008 | error | No closed contour in the file. |
| GEO009 | error | Extrusion is not (0,0,1) or (0,0,-1) (3D entity). The entity is skipped. |
| UNIT001 | warning | `$INSUNITS` is missing or 0. |
| DXF001 | error | The file is not ASCII DXF (non-integer group code or odd line count), or cannot be read. |

`--disable GEO004,UNIT001` turns rules off. An unknown rule ID is a usage error (exit 2).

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
- SPLINE and ELLIPSE are reported, not measured. Blocks are not expanded (INSERT is reported).
- No self-intersection check, no repair, no nesting, no kerf compensation. Layer names are reported only.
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

Reference: Autodesk DXF Reference (group codes for HEADER and ENTITIES, LWPOLYLINE bulge, OCS arbitrary axis).

## License

MIT, see [LICENSE](LICENSE).
