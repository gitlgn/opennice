# N.I.C.E. 2 data formats

Status of the file formats of N.I.C.E. 2 / BreakNeck (Synetic 1998). Reference
install: German GOG build 1.1.0 (game version 1.0.4). Offsets are in bytes,
all integers little endian unless noted. "Verified" means our parser reads
every file of that type in the game and ends exactly at the file size.

Code addresses refer to the German `n2_arc.exe` (arcade exe). The English
build has identical code; only data addresses differ (`n2_arc` −0x20,
`n2_std` −0x40).

| Extension | What | Status |
|---|---|---|
| `.SYN` | container (`FNYS`) | **verified**, all 482 containers / 3,714 entries |
| `!SSM` | LZSS compression of every SYN entry | **verified** |
| `.LVL` | track geometry, road spline, object placements | **verified layout** (61 files, exact size); most fields named from code |
| `.TXI` | texture list of a track | **verified** |
| `.OBI` | object type list of a track | **verified** |
| `.TXT` (track) | tank/tunnel ranges, `TXExtra.txt` surface table, `Sounds.txt` | readable text, meaning partly known |
| `.SND` | positional ambient sounds | **verified layout** (61 files, exact size); two fields unnamed |
| `.OIF` | 3D object mesh (IFF `FORM`, big endian) | **verified** (656 files, all indices valid); flag fields unnamed |
| `.TGA` | textures, menus | standard Truevision TGA; pure black is the transparency colour key |
| `.RPY` | replays / demo laps | **verified layout** (all 46 shipped replays, frame walk and event counts exact); car states, skid marks, clouds, sounds and camera shots decoded |
| `.LOC` | ? (2.8 MB per original track) | **probably unused**, see below |
| `.WAV`, `.AVI`, `.TTF` | sound, video, fonts | standard formats |

## File system lookup

`FUN_0041e1c0` (virtual file open): a path `Dir\Sub\name.ext` is looked up as
entry `name.ext` in `Dir\Sub\Sub.SYN` (the container is named after its own
folder). If the container or entry is missing, the engine falls back to the
loose file `Dir\Sub\name.ext`. It tries two base folders in turn (the
registry values `Source` and `Destination`, i.e. CD and hard disk). So
loose files override nothing: the SYN wins if it has the entry.

Names the arcade exe builds:

```
%s\%s.lvl   %s\%s.TXI   %s\%s.OBI   %s\%s.snd
%s\Objects\%s.OIF   %s\Objects\%s\%s.OIF
%s\Textures\%s.TGA  %s\Textures\256col\%s.TGA
```

## `.SYN` container

```
0x00 char[4]  'FNYS'
0x04 u32      entry count n
0x08 u32      0
0x0C u32      0
0x10 entry[n], 32 bytes each:
     +0x00 char[24] name, NUL-terminated (bytes after the NUL are garbage)
     +0x18 u32      absolute offset of the data
     +0x1C u32      stored size
```

The loader reads the 16-byte header and `n * 32` bytes of table, compares
names case-insensitively, then reads `size` bytes at `offset`.

## `!SSM` compression

Every entry in every SYN of the game starts with `!SSM`
(decompressor `FUN_0044fbe0`, size query `FUN_0044fc70`).

```
0x00 char[4] '!SSM'
0x04 u32     unpacked size
0x08 ...     LZSS stream
```

* A flag byte supplies 8 flags, **most significant bit first**.
* Flag 1: copy one literal byte.
* Flag 0: read two bytes `b0 b1`:
  length = `(b0 & 0x0F) + 3` (3..18),
  distance = `((b0 & 0xF0) << 4) | b1` (back from the current output position).
  The copy is byte by byte, so overlapping copies repeat data.
* Stop when the output reaches the unpacked size (the original loop checks
  only after a whole token, so it may write up to 17 bytes past the end).

Implementation: `tools/ssm.py`.

## `.LVL` track

Loader `FUN_0042ec60` (arcade). The German error strings name the blocks:
"Vertices", "Flaechen" (faces), "Strassenpunkte" (road points),
"Objektpositionen", "Objektschatten", "Extraschatten".

Coordinate system: Y up, left-handed (Direct3D style). Units are roughly
decimetres (a track spans about 10,000–25,000 units). Reversed tracks
(`r*.LVL`, e.g. `rustria1`) are byte-for-byte the same size as the forward
version. The engine also has a mirror flag (`DAT_004b2d98`) that negates X
and flips the face winding at load time.

```
header, 12 bytes:
  u16 nVerts, u16 nFaces, u16 nRoad, u16 nObjects, u16 nShadow, u16 hasRoadShadow
vertex  [nVerts]    16 bytes
face    [nFaces]    48 bytes
road    [nRoad]     76 bytes
object  [nObjects]  56 bytes
shadow  [nShadow]   i16 each   (engine: value / 256.0)
roadShadow [nRoad]  u16 each   only if hasRoadShadow != 0
```

### Vertex (16 bytes)

```
+0  i16  light (engine stores light/256.0 as a float)
+2  u16  unused (0)
+4  f32  x, y, z
```

Unused vertex slots contain NaN (0xFFC00000) coordinates.

### Face (48 bytes)

```
+0   u16  flags; the engine clears bits 0-1 on load. Bits 0x30 are cleared
          again if `tex` is out of range. Seen: 0x0020, 0x0100, 0x2000 combinations
+2   u16  texture index into the .TXI list (the engine replaces it with the
          global texture handle)
+4   u16  flat colour, RGB565 (0xFFFF = white). Used instead of a texel when the
          texture index is negative (n2_arc 0x411c30, surface colour lookup)
+6   u8   a  light scale  (engine: a/255.0)   see "Face lighting" below
+7   u8   b  light offset (engine: b/255.0)
+8   f32  nx, ny, nz  (unit normal; X is negated by the mirror flag)
+20  u16  corner count (3 or 4)
+22  u16  0 (padding)
+24  corner[4], 6 bytes each:
          u16 vertex index, i16 u, i16 v
          texture coordinate = (s + 8) / 4096.0
```

With the mirror flag set, the engine stores corners in reverse order.

Flag bits (1.1 million faces across all levels):

| Bit | Meaning |
|---|---|
| 0x0001 | cleared on load; set on ~28 % of faces (editor selection?) |
| 0x0010, 0x0020 | both cleared when the texture index is invalid; 0x0020 = textured, else the flat colour is drawn (set on almost every face) |
| 0x0100 | smooth lighting: use the per-vertex light values instead of flat sun lighting (mostly set on terrain) |
| 0x2000 | colour-keyed (alpha-tested) textures: trees, palms, fences, railings |

Face lighting (from a disassembly of the terrain draw routines at 0x416a90–0x4189b0,
which Ghidra did not split into functions):

* bit 0x0100 clear: one light value for the whole face,
  `light = a × (N·L × k + c) + b` with the face normal N, the sun direction L and two
  global constants.
* bit 0x0100 set: per corner, `light = a × vertex_light + b` with the vertex light
  from the vertex record (/256).
* bit 0x0020 set: textured with `tex`; clear: flat `color`.

Typical values: terrain a = 204 (0.8), b = 0; houses and railings a = 255; windows and
balconies a = 100; a few banners and towers use b > 0 (brighter, self-lit look).

Vertex light values (/256) range from 0.148 (the floor, deepest shadow) to about 1.4;
a quarter of all terrain vertices sit at exactly 1.0, so 1.0 most likely means fully
lit. The draw routines put each clipped polygon into a queue (300-byte entries, at
most 4000 per frame; the light is float 7 of each 36-byte screen vertex). The queue
flush for Direct3D (0x409860) turns the light into a byte with `ftol(light × 255.5)`
and saturates it at 255, so **1.0 is full colour and brighter values are clipped**.
The vertex colour is then (alpha = L, R × L, G × L, B × L) from the polygon colour:
the face's RGB565 colour for flat faces, white (0xFFFF) for textured faces, so a
texture is simply darkened by the light. With fog on, the light is first multiplied
by 1 − clamp((distance − 15) × 0.00025, 0, 1), a linear fade from 15 to 4015 units.
`track_export.py` writes the light as OBJ vertex colours, clipped to 0..1: smooth
faces `a × vertex_light + b` (exact), flat faces `a + b` (the sun term needs run-time
constants), placed objects their shadow-table value; the viewer can switch this
"baked light" off.

### Road point (76 bytes)

The road is a closed loop of points. The engine appends a copy of point 0
after the last point.

```
+0   f32 x, y, z     centre-line position
+12  f32 line        racing line: lateral offset along mat column 0 (the loader sums the
                     length of pos + line * column 0 as the racing-line length; negated when
                     mirrored ≠ reversed)
+16  f32 dist        distance from the start line; equals the summed point spacing exactly
+20  f32 mat[9]      local frame, columns = right, up, forward (copied as is; FUN_0042eb80 only rebuilds it in mirror mode)
+56  u16 vis[5]      draw ranges used by FUN_0040e540: first vertex, last vertex,
                     first face, last face, first object. The mesh is stored sorted
                     along the road; the engine draws vertices/faces/objects between the
                     ranges of the road point behind and the one ahead of the camera
+66  i16 speed_max   speed cap (0 → 1000 = none). The driving aid in 0x41e710 takes the
                     minimum over the next 32 road points
+68  i16 curve       signed curve hint (−7..7, sign flips in mirror mode); drives a brake
                     calculation in 0x41e710 (curve arrows? `Div\Textures\pfeile.tga`)
+70  u16 pad         always 0, not read
+72  f32 pad         always 0, not read
```

In memory (104 bytes per point, loader 0x42f2ec and 0x430cc0):

```
+0x00 f32 x, y, z         +0x0c f32 mat[9]      +0x30 f32 dist    +0x34 f32 line
+0x38 u16 vis[5]          +0x44 f32 curve radius (0x430f50, -1 = straight)
+0x48 f32 speed_max (0 -> 1000)                 +0x4c i16 curve
+0x50 u32 lane list[5]: pointer to u16 count, u16 face indices (0x430cc0)
+0x64 u16 road shadow     +0x66 u16 0 at load
```

0x430cc0 first stores for every vertex its road point (0x4169d0, walking from the
previous vertex's point) and lane 0..4 (0x4165e0) in the vertex record (+0x10, +0x12;
vertex in memory: x, y, z, light/256, u16 point, u16 lane). The list of road point i
and lane l holds the faces of the point's draw range (vis[2]..vis[3]) whose vertices
span lane l and point i (point numbers below n/4 count as +n near the end of the loop);
faces textured `CAUSTIC` are left out. The car's terrain ray only tests these lists.

### Object placement (56 bytes)

```
+0   f32 x, y, z
+12  f32 scale       uniform scale; the draw routine (FUN_004189b0) multiplies every
                     mesh vertex and the bounding radius by it. Spectators ≈ 0.15,
                     trees ≈ 0.3–0.5
+16  f32 rot[9]      3x3 rotation
+52  u16 shadow      offset into the shadow table: running sum of the vertex counts of
                     the placed meshes (verified on all 31 forward levels: the last
                     offset + vertex count = nShadow; reversed levels store the same
                     values in reverse order). One shadow value per mesh vertex
+54  u16 obi         index into the .OBI list (0xFFFF = none)
```

The loader swaps the two u16 fields in memory (runtime +0x34 = OBI index).

## `TXExtra.txt` (surface properties)

In the track SYN. Read by 0x430071 into the table at 0x4d4050 (24 bytes per texture
handle, 64 handles). Lines end with CR (an LF after it is skipped, `"` is dropped, empty
and `;` lines are skipped, a last line without CR is ignored). Each line is
`name,v0,v1,v2,v3,v4,v5`; the name is matched like a texture (last 8 characters, upper
case) against the loaded texture list, missing values keep the defaults
`0, 6, 2.2, 0, 1, 0`. Numbers use the engine's own parser 0x42ea30 (digits and one
dot, f32 steps). The physics step reads v0 and v2 (0x437581) and v3..v5 as bump,
grip addend and 0x6d addend (`physics.G_SURF` = 0x4d405c); with 0x485724 (rain / snow) set every
entry gets v0 = 0, v1 = 12, v2 = 0.

## `.TXI` / `.OBI`

A list of names in 32-byte NUL-padded slots, terminated by an empty slot
(the engine reads at most 0x2000 bytes = 256 names).

* TXI: texture names, looked up as `<Track>\Textures\<name>.TGA`. The name
  `REIFEN` is special: it is loaded from the shared folder (`Div`).
* OBI: object names, looked up as `<Track>\Objects\<name>.OIF`. A leading
  `&` marks billboards (plants): drawn without their rotation, turned to the camera.
  After the track objects the engine loads fixed objects (SkyBall,
  car shadow, oil stains, rocket, mine, grenade, flame, numbers 1-8, …).

### `austria4` and reversed twins

`Austria.SYN` holds a fourth level that no list names: LVL (1300 road points, 4.35 km), TXI, OBI, an empty SND, no TXT, no reversed twin. Road, ground, light, houses and a petrol station are finished; racing line and
curve hints are 0, there are 105 objects (976 in `austria1`), nothing lies below the mountain road, and the last four road points lie beyond the start line, 88 units on top of the first ones.
`game/alps4.c` finishes it while it is read (always the same, so that a race over the network agrees; nothing is stored):
the round is closed; racing line = the rod that bends least between the kerbs; hints 22 points before a curve (1 long, 2 sharp, 3 from 125 degrees on); some 660 trees, bushes, cows and spectators by lot on snow or grass, sorted along
the road like the original's, with their collisions; pit lane at the petrol station (the computer's cars stop there both ways); tunnels; sounds. rails on the outer side of curves, which stop a car (faces of the mesh 1.9 to 5 above the road like the other tracks', sorted in with their corners: the engine looks for each corner's road point from the last one's on). Only to be seen: posts and boards there, the arch of the first track,
and a grid of 64 units below the mesh that stretches between the roads like a cloth, so that the mountain road stands on a mountain.

A reversed twin has the same road points as the forward one, point 0 first and then backwards, columns 0 and 2 of the frame negated (exact on three tracks), distances summed anew; the mesh may stay as it is when
the draw ranges are widened by one point to both sides. Boards: `LEINKRAM` u 0.473 to 0.629, v 0.203 to 0.34.

## `.OIF` objects

Object and car meshes (`tools/oif.py`). IFF-like, but mixed endianness:
the FORM size is **little** endian, chunk sizes and all data are **big** endian.

```
'FORM' u32le (file size - 8) '3DOB'
'HEAD' u32be 8        u16 version (always 3), u16 nVerts, u16 nPolys, u16 nTex
'VRTX' u32be nVerts*16
       u32 (the engine keeps only the upper 16 bits: vertex light?), f32 x, y, z
'POLY' u32be nPolys*96   <- size field counts 96 per polygon, but each record
                            is 88 bytes; the next chunk starts after nPolys*88
       +0  u16 flags (0x0120 most common); loader 0x42cfe0 clears 0x0201,
           sets 0x0080 (gloss) beside 0x0100 for cars (name prefix `%`, not at night);
           0x0800 = lit at night (offset 1, scale 0)
       +2  u16 corner count (3..12; capped at 10, quads split into triangles)
       +4  u16 flat colour (RGB565), as in .LVL faces
       +6  u16 texture index into TXPG
       +8  i16 light offset, +10 i16 light scale   / 255; the other way round than
                              in .LVL faces (offset mostly 0, scale mostly 255);
                              `tools/oif.py` calls the fields a and b in file order.
                              Light rules: renderer.md
       +12 4 bytes unused
       +16 corner[12]: u16 vertex index, i16 u, i16 v   (uv = (value + 8) / 4096)
'TXPG' u32be nTex*32     texture names in 32-byte slots (garbage after the NUL);
                         absent when nTex == 0 (collision hulls, digit objects)
```

Cars have one `colli.OIF` (collision hull, no textures) and LOD folders
`hidt` (high detail), `norm`, `ldt1`, `ldt2`. `r_<car>.OIF` holds the wheel.
Units match the track (a 2CV is ~37 units long, so 1 unit ≈ 10 cm).

Placement on a track: `world = pos + scale * local @ R` (row-vector convention).
Visually verified on Austria 1 (with the scale, spectators are person-sized).
Placements with OBI index 0xFFFF have no mesh (meaning still open).
The same 88-byte polygon layout is used by Mercedes-Benz Truck Racing; Krom's
MBTR OIF→LWO converter reads it the same way (see "Related games").

## Track text files

* `<level>.txt` (read by the level loader, lines as in `TXExtra.txt`, values
  comma-separated):
  * `#TANK`, the pit lane (repair stop): line 1 = X1 left edge of the repair area, X2
    the lane the computer cars drive in when they pit, X3 right edge (across the road;
    negated and swapped on mirrored tracks); line 2 = Z1/Z2 start/end of the entry,
    Z3/Z4 start/end of the repair area, Z5/Z6 start/end of the exit (distances along the
    lap). No section = no pit lane. (Meanings as in Dirk Plate's TrackEdit tutorial, 1999;
    addresses 0x4b2d9c/a0/a4 and 0x4b2d50/58/5c/60/64/68.)
  * `#TUNN`: one `from,to` pair of road-point indices per line; points from..to−1
    are tunnels (road point word +0x66 = 1): no rain or snow there, drawn as tunnel,
    and the computer cars do not overtake.
    Reading stops at `to < from` or at the next `#` line.
* A broken level text makes the loader stop with an `ExtraTxt` error (0x4b2d94).
* `strecken.txt` (game folder): the track list, `<level>,<long name>`, at most 4 levels
  per scenario.
* In-game debug display (tutorial): typing `buggyboy` while driving, then `i` / `d`,
  shows RoadX / RoadZ (offset across the road, distance along the lap) and PATHI (road
  point index); the frame loop's debug text block at 0x422b60.
* `TXExtra.txt`: surface physics per texture name, e.g.
  `asphalt,80,0,0.4` or `gras,0,3,2.0,0.15,0.7,0.3`.
* `Sounds.txt`: ambient sound list (`file.wav,flags…,volume,range`).
* `<level>.SND`: see below.

## Car data

`Autos\<car>\<car>.txt` is plain text: a `!CODE,DISPLAY NAME` line, then
`#` sections with one comma-separated line each (some copies quote every field).
`#REIF` tyres, `#TEXT` paint textures, `#NMKU` torque curve, `#GETR` gearbox,
`#GRIP`, `#LITS` lights, `#BREM` brakes, `#SOUN`, `#VCAM` camera, `#KLAS`, `#REFU`.

`#REIF` (checked visually: the wheels land in the wheel arches of every tested car):

| # | Meaning |
|---|---|
| 0 | half track width, front axle |
| 1 | half track width, rear axle |
| 2 | z of the front axle (car space, +z = forward) |
| 3 | z of the rear axle |
| 4 | wheel radius |
| 5 | wheel mesh name (`R_<car>`, in `Objects\norm`) |
| 6 | wheel centre height, relative to the body origin, which is one wheel radius above the car position |
| 7–9 | not decoded (suspension / grip?) |

Meshes: `Objects\norm\<car>.OIF` (body) and `r_<car>.OIF` (one wheel, mirrored
for the other side), plus `colli.OIF` and the detail levels `hidt`, `ldt1`, `ldt2`.
The body uses the texture name `<car>`, which is replaced by one of the eight
paints in `#TEXT` (`<car>1..8.TGA`); `reifen` comes from `Div\Textures`;
`chrome` is no texture but marks window glass ([renderer.md](renderer.md)). A replay names a car by code; the code `VAN` has no
folder of its own and resolves to `Autos\mvan`, whose paints are `Van1..VAN8`.

### Car physics values

Parser: `tools/car.py` (all 47 shipped cars parse). The loader (n2_arc 0x42dd70)
copies the sections into a 512-byte record per car; the race setup
(0x424c50, 0x4253c0) scales them by the player's tuning choices and writes
them into the 0x778-byte runtime car state that the physics step (0x431a80)
works on. That step runs the drivetrain in 10 sub-steps per frame.

| Section | Values | Use in the engine |
|---|---|---|
| `#NMKU` | up to 16 floats | torque curve in 1000 rpm steps (index 0 = 0 rpm); looked up with linear interpolation, index capped at 14. Missing entries are 0. |
| `#GETR` | max rpm, gear count (≤ 6), then gear count + 2 ratios: reverse, neutral (0), gear 1.. | rpm = wheel spin / (wheel radius × 0.1) × 60 × ratio. Above max rpm a limiter term applies. Idle rpm is 700. |
| `#GRIP` 0 | grip | lateral part of the tyre friction ellipse: force limit = load × (grip × cos² + `#BREM` 0 × sin²). Its square root is the AI's corner-speed factor. ×0.7 in one game mode. |
| `#GRIP` 1 | slip | tyre slip term (divided by a tuning table) |
| `#GRIP` 2 | traction | longitudinal drive force limit; above it the wheels spin (flag 0x400) |
| `#GRIP` 3 | ? | copied to the car state (×tyre tuning), never read again in n2_arc |
| `#GRIP` 4 | drag | velocity damping: v −= drag × v × dt (more with two flags, probably damage or spoilers) |
| `#GRIP` 5 | mass | kg-like (Kart 210, F1 595, truck 8450); drive force is divided by it |
| `#BREM` 0 | brake grip | longitudinal part of the friction ellipse (see `#GRIP` 0) |
| `#BREM` 1 | brake | brake strength, times the brake pedal |
| `#REIF` 4 | wheel radius | also the rpm conversion above |
| `#LITS` 0–2 | x, y, z | tail lights: red (0xF800) glow at (±x, y + wheel radius, z), drawn within 1200 units (0x4122a0) |
| `#LITS` 3–5 | x, y, z | headlights: white glare at (±x, y + wheel radius, z), only if x ≠ 0, within 2400 units, fading when the car faces away (0x412610). Files with 8 values: the last 2 are ignored |
| `#SOUN` | 1 float | engine sound value (2000–4400), copied to the car state, not traced further |
| `#VCAM` | 6 floats | camera offsets in car space, scaled with the car: 0–1 chase camera (distance, height), 2–3 camera view 0 (height, forward), 4–5 camera view 2 (height, forward). The camera code (0x41e710) can move them with the mouse and writes them back into the car record (a tuning aid) |
| `#KLAS` | int | car class; races pick their car list by class (0x406030). Class 9 (the Samurai/Blizzard family) resets some championship state when chosen (0x401500) |
| `#REFU` | 3 percentages (defaults 100, 10, 10) | 2nd: torque scale in normal play; 1st: torque scale and 3rd: grip scale when engine option 0x80000 is set |

Derived at race start: torque = `#NMKU` × `#REFU` % × tuning factor; the limiter
uses 1.5 × peak torque and an rpm response rate of 2 × 20160 / (peak + 50).
Gear ratios are divided by (gearing setting × 0.125 + 1).
The table `AutoDB` agrees with these values: power = highest torque x rpm / 7022 up to max rpm, `TopSpeed` = the top speed below x 0.36,
`Haftung` = `#GRIP` 0, `BremsenGrip` = `#BREM` 0, weight = `#GRIP` 5 (47 cars; few differ, by the makers' hand). Its 0 to 100 km/h
is near 1.92 x (kg / hp) ^ 0.75 s for cars of 1.4 to 8 kg a hp, above that 9.1 + 2 x (kg / hp - 8), which the score card takes for cars that are not in the table.
Top speed at the rev limit: max rpm × 2π/60 × wheel radius / top-gear ratio
(`Car.top_speed`); the fastest frames of the shipped replays reach 0.9–1.1× of it for
cars that hit the limiter, slower cars stay below (drag-limited). Tuning factors come from
a small table in the exe (1.0, 1.08, 1.12, 1.16, ...).

## `.SND` ambient sounds

Read by the level loader next to the `.LVL`. Little endian.

| Offset | Type | Meaning |
|---|---|---|
| 0x00 | u16 | point sound count (engine limit 64) |
| 0x02 | u16 | road-range sound count (engine limit 64) |
| 0x04 | 4 bytes | unused |

Point sound, 20 bytes: f32 x, y, z (track space); i16 × 0.01 (volume?);
i16 × 0.1 (radius?); u16 (999 in all Austria 1 entries); i16 sound index =
line in the track's `Sounds.txt`. The engine attaches each point to its
nearest road point and plays it within an audible road range.

Range sound, 8 bytes: i16 first road point, i16 last road point, i16 sound
index (−1 = none), 2 bytes padding.

## `.RPY` replays

Used for race replays (`Replays\new.rpy`, `saved.rpy`), the arcade attract
loops (`Arcade\Replays`), the car-shop demo laps (`FahrKauf\CarRepla\<car>.rpy`),
ghosts (`Ghosts\<track>\<...>Race.rpy`) and the benchmark (`Div\Bench.rpy`).
Little endian. Recording runs at a fixed 1/15 s step.

Header:

| Offset | Type | Meaning |
|---|---|---|
| 0x00 | u32[6] | entry counts: frames, `RUPS`, `KLOW`, `TATS`, `!DNS`, `STUC` |
| 0x18 | char[16] | track directory (`Austria`) |
| 0x28 | char[16] | level (`Austria1`) |
| 0x38 | u16[3] | not decoded |
| 0x3E | u16 | driver count |
| 0x40 | 24 bytes | not decoded (zero in the shipped files; the ghost loader checks 0x42) |
| 0x58 | driver[n] | 48 bytes: char[18] name, char[14] car code, u16, u16 (two small numbers 0..8; the first looks like the paint index − 1), u32, u32, 4 bytes |

Then chunks: char[4] tag, u32 size. **The size includes its own 4 bytes**, so
the next chunk starts at `tag offset + 4 + size`. Tags are stored byte-reversed
(they are written as little-endian u32 constants):

| Tag | Entry size | Meaning |
|---|---|---|
| `NIAM` (MAIN) | variable | frames, see below |
| `RUPS` (SPUR) | 80 | skid marks |
| `KLOW` (WOLK) | 40 | dust / smoke clouds |
| `TATS` (STAT) | 32 | not present in shipped replays (writer 0x43b720) |
| `!DNS` (SND!) | 24 or 12 | sound events |
| `STUC` (CUTS) | 64 | TV camera shots |

Every event starts with f32 time in **seconds** (replay tick / 15). The game also
writes the four event streams to `Replays\spuren.rtp`, `wolken.rtp`, `fixw.rtp` and
`sound.rtp` while recording and appends them to the replay at the end.

* Skid mark (`RUPS`, writer 0x43b820): f32 time, f32[3] not decoded, then 4 corners of
  f32 x, y, z, intensity (0..1). One quad per wheel and tick while sliding; checked:
  the quads lie next to the car at their time (median 14 units).
* Cloud (`KLOW`, writer 0x43b8d0): f32 time, f32 size?, f32[3] position, f32[3]
  velocity, i16[3], u16 kind. Also next to the car at their time.
* Sound (`!DNS`): f32 time, u16 type, u16 sound id. Type 0 (writer 0x43b610, 24
  bytes): i16, i16, f32 x, y, z (positional). Type 1 (writer 0x43b6b0, 12 bytes):
  i16, i16. The header count matches the number of events in every replay.
* Camera shot (`STUC`, loader 0x43cd20): i16 mode (2, 5, 6, 7 seen), i16 flag, 4 bytes,
  2 × i16[6] start/end orientation (two matrix columns /16384, third = cross product),
  f32 start time, f32 end time, f32[3] start position, f32[3] end position. The camera
  moves linearly from start to end; checked visually, the shots frame the car.

NIAM frame: u32 time in ticks (15 per second), u16 size of the previous frame,
u16 size of this frame, then one 56-byte car state per driver, then 8 bytes of
event counts and the event records (sizes not all decoded; walk with the frame
size). Frame times are increasing but not contiguous: shipped replays are cut
together from clips, so playback must not interpolate across a jump.

Car state (56 bytes):

| Offset | Type | Meaning |
|---|---|---|
| 0 | i16[6] | orientation matrix columns 0 and 1, / 16384; column 2 = column 0 × column 1 and is the forward axis |
| 12 | i16 | / 1024 |
| 14 | i16 | integer (drops while idling on the grid: engine speed?) |
| 16 | i16 | / 1024 |
| 18 | i16 | / 32 |
| 20 | i16 | / 16384 (0.5 at rest: steering?) |
| 22 | i16 | / 16384 |
| 24 | i16 | integer (0 → 15 during a lap) |
| 26 | u16 | |
| 28 | (i16, i16)[4] | per wheel: spin angle / 1024 (0..2π), second value / 1024 (suspension travel?) |
| 44 | f32[3] | position in track space (same space as the `.LVL`) |

Checked: the Samurai RT demo lap (`mark5.rpy`) stays within the road of
Austria 1 and its column 2 points along the direction of travel (mean dot
product 0.81). Units look like decimetres: car bodies are ~44 units long, and
typical speeds are ~420 units/s.

## `.LOC` — probably unused

Every original track folder has `<TRACK>.LOC` of exactly 2,933,965 bytes
(Korsika: 2,933,963). The two tracks added in patch 1.0.4 (Italien, Kanada)
have none. Findings:

* No exe or DLL of the game contains the string `.LOC`/`.loc`, and the
  file-open function above never builds that extension.
* The byte histogram is a clipped bell curve (mean 127.5, sd 50,
  spikes at 0 and 255). Autocorrelation is zero at every lag tested.
  zlib cannot compress it (97 %). Two LOC files differ in ~99.5 % of
  their bytes, and their difference is uniform.

So the content is statistically random noise, not an encrypted or
compressed payload (that would be uniform, not bell-shaped). Best guess:
CD filler or copy-protection padding from the original release.
**To confirm:** log file opens while a race loads (a CreateFile hook in
the community-patch DLL, or Process Monitor), user-driven.

## `nice_2.dat` (n2_std front-end project)

The career front end of `n2_std.exe` is data-driven. `nice_2.dat` (and the small `loader.dat`
for the loading screen) is a "DLE-Project" written by Synetic's dialog editor. Reader:
`tools/std_menus.py` (`--check` re-does the consistency checks below). Addresses are for the
German GOG `n2_std.exe` 1.0.4.

**Outer layer.** `u8 n` + n characters `DLE-Project v4`; everything after it is one LZW stream
(reader object 0x4923a0, read method 0x492460): codes are read MSB first from a 32-bit bit buffer
that is refilled byte by byte, 9 bits wide at the start, at most 14 bits; code 256 resets the
dictionary (back to 9 bits, next free code 258), 257 ends the stream, the code after a reset is a
literal; the width grows by one when the next free code reaches the current maximum (2^w - 1).
A read past the end of the file feeds 0xff bytes. Version tags v2 and v3 are read without the
LZW layer (0x4612dc..0x46141e); in v4 the decompressed data starts again with `DLE-Project v3`.

**Decompressed layout** (little endian; read by 0x460e70):

| Field | Notes |
|---|---|
| u8 n + `DLE-Project v3` | inner tag |
| u32 | 0x214b (build or format number) |
| u32 | 0x18a4, stored at project +0xac (meaning open) |
| u32 name count, u32 string count, u32 record bytes | 132, 16556, 1791210 in the GOG file |
| names[] | u16 length + Latin-1 bytes (no NUL): property keys such as `VisComp.m_nX` |
| strings[] | same encoding: every value in the file, deduplicated |
| record stream | 6-byte records: u16 name index, u32 string index |
| blobs | one per `(blob)` pair of the table section: u32 size + bytes, nothing after the last |

The record stream is a flat list of key = value pairs (all values are text). Special keys:
`::Object` = class name, starts an object; `::CLevel` = tree depth (1 project, 2 group, 3 dialog,
4 component); `::EOP` ends the objects. The editor writes every property of every class into each
object, so a Label also carries `Picture.*`, `EditField.*` ... with defaults; only the class's own
keys mean something. Classes in the GOG file: Project 1, Group 25, CoreDialogObj (dialog) 78,
Scene 76, Label 2711, Picture 1252, SubDialog 868, OneBitAnim 809, Shape 443, EditField 30,
Video 11, FLI_Anim 4.

Common component keys: `VisComp.m_nID` (unique id), `m_nX/Y/W/H` (640x480 coordinates),
`m_sTitle` (text), `m_bVisible`, `m_bActivOnStart`, `m_nPOrder1/2` (draw order),
`m_nAlignmentCode`, shade offset/colour, `m_SoundName`; `DC.*` colours (COLORREF, -1 = none) and
`m_FontSelectionInfo` (a `[Fonts]` name of `NICE_2.ini`, e.g. "TrueType Crill 10p");
`Spec.m_NameInTree` (the name code and other objects refer to). Dialog keys: `Dialog.m_Name`,
`m_sHandlerName` (`LH_*`, the C++ handler), `m_sTable` (database table the dialog shows),
`m_nTransColor`, `Grid.*` (editor grid). Scene: `m_sScenePicture` (background), `m_sMaskPicture`
(hotspot mask), `m_sHotSpotID` (key into the hotspot tooltip table). SubDialog: `m_sTable`,
`m_sGuard` (condition), `m_sComps` (`(1=name),(2=name)...`: components shown or hidden together,
`m_hideOnNull` when the table is empty). Media keys: `Picture.m_sPicture`, `Video.m_sName`,
`FLIAnim.m_FLINAME`, `OneBitAnim.*` (frame grid of a strip picture).

Text in titles: `|n|` = row n of the language table; `|Field.Table|` = a field of the current
record of a database table; `|:Name|` = a program variable set by the handler; `@@a & b` =
concatenation. The language table is named in `Project.m_ProjektParam`
(`(lang_table=GERMAN)(lang_index=Index)(lang_text=AusgabeText)...`).

**Table section** (after `::EOP`): `base.m_nTable` (29), `base.m_nHSize`, then per table
`tbl.*` (Name, m_nProperties, m_nRecords, m_nRecordSize, m_nCursorPos, ...), two `(blob)` pairs
(name, size) for `tbl.m_Image` (records x record size bytes) and `tbl.m_Image2`, and one
`prop.*` group per field (m_sName, m_OffsetInImage, m_nMaxSize, m_eType: 10 = NUL-terminated
text, 2/3/7 = integers of m_nMaxSize bytes), separated by `::seq_end`. Tables in the GOG file
include the language table (2013 rows), `AutoDB`, `FahrerDB`, `StreckenDB`, `Tuningteile`,
`Sponsoren`, `EddiDB`, `EreignisMedien` (media per dialog and action), `Requester`,
`Rekorde` and `{intern:hotspots}` (Key = scene hotspot id, Index, MainText/SubText tooltips with
fonts and colours); the others are empty templates the game fills at run time.

**Hotspots and actions** (engine, not in the file). A Scene's mask picture is an 8-bit colour-
mapped TGA (inside `<folder>\<folder>.SYN`) at a quarter of the scene size (40x120 for a 158x480
side menu); the pixel value under the mouse is the hotspot index (0 = none). A click posts event
8 with the hotspot index at event +0x10 to the dialog's handler. Handlers are found through the
table at 0x582e68 ({char *LH name, handler object}, 74 entries); the handler's vtable slot 5 is its
event function. A handler opens another dialog with 0x474280 (dialog tree name, source file,
line; looks up `Spec.m_NameInTree`) and posts message 0x11 with it (0x4b6be0). So the links
between dialogs are code: `std_menus.py --exe` recovers them by scanning the event functions
(compare of event +8 / +0x10, then the dialog name pushed for 0x474280). **[v]** for the hotspot
mapping (every main-menu hotspot opens the dialog its label names); the scan is heuristic
(linear order of compares), shared handlers report the union of their dialogs' actions.
`--graph` prints the whole transition graph, including side menus, requesters, page redirects and
code-driven opens; event codes and the graph are described in [menus.md](menus.md), section 7.

**Checks** (`--check`): name/string/record counts consumed exactly as the loader's three loops
read them; the blobs end exactly at the end of the data; 78 dialogs, levels 1/25/78/6204;
every table image = records x record size; all 76 named masks found; 72 of the 74 handler names
are used by dialogs and all have an event function; all 57 dialog names the scan recovers resolve to a
dialog `Spec.m_NameInTree` (none is left in a register); the transition graph reaches 76 of the 78
dialogs from the start, the other two are unused templates; every edge ends at a dialog.

## `n2game.opt` (n2_std game options)

The `N2GameOptions` object at 0x65c350 (`N2Logik\N2GameOptions.cpp`), 0x70 bytes written whole
(0x47edf0) and read by 0x47ecc0, which resets it to the defaults (0x47df40) and puts the four dynamic
strengths back into range when needed. The race start copies it into the race block
(`[0x658ae0]`, offsets +0x99xx below): options word by 0x45f720 to +0x99ac (same bits as n2_arc's
options word, see menus.md; 0x20000 damage and 0x800000 deformation are always set). Everything here
is **[v]** (address given or in menus.md) unless marked **[i]**.

| Off | Type | Default | Range | Meaning; set by (page, hotspot) | Race use |
|---|---|---|---|---|---|
| +0x00 | u32 | 0x2412 | | magic / version | |
| +0x04 | u8 | 1 | 0, 1 | race length: 1 laps, 0 metres; race options 1 (1 / 3) | 0x47eb10 |
| +0x08 | u32 | 3 | 3..20 | laps (entry 2, 0x4e45a4) | laps +0x99a4 |
| +0x0c | u32 | 15000 | 10000..99999 | metres (entry 4, 0x4e4650); 0x47df10 resets it to 25000 | laps +0x99a4 = distance / track length rounded, clamped 3..20 (0x47eb10) |
| +0x10 | u8 | 1 | 0, 1 | difficulty: 0 fixed, 1 dynamic; game options (1 / 2) | opponent strength +0x99c0 (0x47e080, below) |
| +0x14 | u32 | 100 | | working copy: the fixed % picked for the race's car class (0x47e9ae..0x47e9c1) | |
| +0x18..+0x24 | u32 x 4 | 66, 64, 62, 66 | 40..120 (last 60..120) | dynamic strength per car class 0..3, updated after a race (0x47e020); out of range = 80, 85, 75, 90 | +0x99c0 |
| +0x28 | u8 | 0 | 0, 1 | warm-up; race options 1 (5) | 0x1000000 |
| +0x29 | u8 | 0 | 0, 1 | time trial; shown on race options 1 (6), but no writer found | time limit f32 +0x99a8 for race types 0..2, from the constant `ZEITVORGABEBASIS` (0x47ebe0); 0 = none |
| +0x2a | u8 | 1 | 0, 1 | nitro booster; race options 1 (7) | read at 0x45eb86 |
| +0x2b..+0x31 | u8 x 7 | 1 | 0, 1 | allowed conditions: morning, day, evening, night, rain, fog, snow; race options 1 and training (8..14); never all off (0x47eba0) | condition draw 0x485c90 |
| +0x34 | u32 | 2 | 0..2 | start camera: outside 1, bonnet 2, driver 0 (race options 2: 16, 17, 18 via 0x47eeb0) | +0x99c2, n2_arc's start view mode |
| +0x38 | u8 | 1 | 0, 1 | full HUD; race options 2 (19) | 0x200 |
| +0x39 | u8 | 1 | 0, 1 | track map (20) | 0x8 |
| +0x3a | u8 | 1 | 0, 1 | rear mirror (21) | 0x10 |
| +0x3b | u8 | 1 | 0, 1 | driver names (22) | 0x4 |
| +0x3c | u8 | 1 | 0, 1 | arrows (23) | 0x80 |
| +0x3d | u8 | 1 | 0, 1 | km/h (24); 0 = mph | 0x400 when 0 |
| +0x3e | u8 | 1 | | input device; race options 3 (27, 0x4e58f5), controls page (0x519e70) | |
| +0x3f | u8 | 0 | 0, 1 | gear keys forward / reverse; race options 3 (28) | 0x10000 |
| +0x40 | u8 | 1 | 0, 1 | automatic gearbox (29) | 0x100 |
| +0x41 | u8 | 0 | 0, 1 | realistic (30) / arcade (31) acceleration | 0x80000 |
| +0x44 | u32 | 180 | 100..300 | gravity % (32 / 33) | +0x99c8 |
| +0x48 | u32 | 100 | 20..100 | grip % (34 / 35) | +0x99ca |
| +0x4c | u8 | 1 | 0, 1 | high detail (36) | 0x20 |
| +0x4d | u8 | 1 | 0, 1 | paint effects (37) | 0x800 |
| +0x4e | u8 | 1 | 0, 1 | track sounds; race options 4 (40) | 0x8000 |
| +0x4f | u8 | 1 | 0, 1 | CD music (41) | 0x4000 |
| +0x50 | u8 | 0 | 0, 1 | tree collision (42) | 0x2 |
| +0x51 | u8 | 1 | 0, 1 | opponents wait (43) | 0x2000 |
| +0x52 | u8 | 1 | 0, 1 | replay recording (44) | 0x1 |
| +0x53 | u8 | 1 | 0, 1 | skid marks (45) | 0x200000 |
| +0x54 | u8 | 1 | 0, 1 | dust clouds (46) | 0x100000 |
| +0x58, +0x5c, +0x60 | u32 x 3 | 50 | 0..100 | fixed difficulty % for class 0, 1, 2, always written as three equal values; game options (3 down, 4 up, number entry) | +0x99c0 |
| +0x64 | u8 | not set | 0, 1 | radio with Eddi; race options 4 (48) | 0x400000 |
| +0x65 | u8 | 1 | 0, 1 | tech options (8): Eddi full-screen clips (0x47ae08) | |
| +0x66 | u8 | 1 | 0, 1 | (9): Eddi help when idle (0x47a609) | |
| +0x67 | u8 | 1 | 0, 1 | (10): mouse tooltips (0x479ad9) | |
| +0x68 | u8 | 1 | 0, 1 | (11): front-end sound effects (0x47afb8) | |
| +0x69..+0x6c | u8 x 4 | 1 | | no access found besides the defaults; the CD-track boxes (12..16) have no code; **[i]** these were meant for them | |

Opponent strength (0x47e080): `min` and `max` come from the constants `GSMIN*` / `GSMAX*` of the
player's league (R, A, P, M). Fixed: `min + % x (max - min)`, class 3 always 90 %. Dynamic: the
class value clamped to `min..max`; class 3 is the mean of the other three, at least 66.

## Original tools (Synetic)

Synetic released a track editor (`n2_stredit2.exe`, shipped with each
scenario as e.g. `austral.zip`, about 52 MB in the games.reveur.de package
from 24.04.2008). It needed N2 Tune-Up or N2 Light. Status 2026-12-05:

* games.reveur.de is offline ("it's over"). Its archived pages exist, but the
  download was a login-gated script call (`dlId = '41'`), so the file itself
  is most likely not in the Wayback Machine.
* The Wayback index of synetic.de lists no editor archive, but it does list
  `service/download/demo/N2_light.exe` (5.47 MB, 2002) and the 1.04 patch.
* The Synetic forum thread "[NICE2] TrackEdit Tutorial" (2004) is archived and
  describes the editor workflow: a closed "hose" road built from pre-made
  segments that include their surroundings, then objects and sounds, then export.

## Related Synetic games

The German Wikipedia names Mercedes-Benz Truck Racing (2000), World Racing
(2003) and World Racing 2 (2005) as built on a similar engine; the Alarm für
Cobra 11 games continue that line. What carries over:

* **MBTR** uses the same `FNYS` container and `.OIF` meshes, but a different
  LZSS variant: classic ring-buffer LZSS (absolute 4096-byte window position,
  distance = byte0 + high nibble of byte1, length = low nibble + 3). N.I.C.E. 2
  uses a relative back-distance with the nibbles the other way round. Krom's
  Multi Extractor has a separate "N.I.C.E. 2" switch for exactly this.
* **World Racing / WR2 / Cobra 11** moved to a `SYN!v2.0` container, `.MOX`
  meshes, `.PTX` textures (DXT or BGRA, LZSS) and `.car` setups.
* Same modding rule in every game: delete or rename the `.SYN` and the
  engine loads loose files from the folder instead (Synetic's own MBTR
  texture tutorial, 2000).

References (only read, no code copied):

* Krom's toolkit source: https://github.com/Kromster80/wr_toolkit
  (no licence file, so used only as a reference): MBTR OIF2LWO, MultiEx (SYN), MTKit2 (MOX)
* Krom's site: http://krom.reveur.de/ (tools, tutorials)
* MOX reader: https://github.com/BlackBonjour/mox-file-reader
* Synetic MBTR modding files on the Wayback Machine (support.synetic.de/Dateien/,
  2001): texture templates and tutorials only, no format specs and no programs.

## The demo of April 1998

"N.I.C.E. 2 DEMO" (volume `NICE2 Demo`, InstallShield 5 cabinet) is an alpha state with the real names of the cars. Same formats (LVL, OIF, TGA),
but loose files instead of SYN archives. Differences:

* All cars are in one `Autos\autos.txt`: sections like the later `<car>.txt` with quoted fields, `"!CODE","number"`, separated by empty lines. `#LITS`
  has only the tail lights (3 values instead of 8), `#KLAS` and `#REFU` are missing, `#GRIP` 3 is 16000 or 0 (never read again in n2_arc). The final game's
  reader stops at the short `#LITS` line, and then this car and all behind it in the list have no data.
* Names: `nice_2.dat`, int32 number, 1, 2, 2, then the zero-terminated name. The number is the one in `autos.txt`.
* 21 car meshes, 20 with data (`lotus` has none). Compared by the share of equal vertices with every final mesh: 2cv = bagu, 300sl = tcoup, 500sl = t73l, cobra = mamba,
  f50 = mistfx, lambo = tails, pors = sgtt, viper = sptf, viper_gt = sphc, bmw = bave, corv = eagle, db5 = shado, fiat = stalio, jag = panth, lotus = revo, mcla = ninja,
  must = phant, trabbi = rennpa (0.70 to 1.00 equal). f40 was rebuilt as mistxt (0.10). **ford** (pick-up) and **vw** (the classic beetle; the final kugel
  is another model) have no counterpart.
* Tracks: arizona1, austral2, egypt3 and Melbourn (later AustKang), same road points as the final ones, 1 to 3 % fewer faces, fewer objects (egypt3 506 instead of 607).
* The engine's car table holds 64 types; the final game fills 47.

## N.I.C.E. 1

Checked 2026-12-15 on the GOG build "Have a N.I.C.E. day!" (English, `nice1.exe`, 481 KB, Watcom C, DirectDraw software
renderer with 8 bit palettes and 16 bit pages). Reader: `tools/n1.py` (`check` reads all 12 tracks, the 13 of the German TRACK PACK and 26 meshes, each ends
exactly; `obj` writes a mesh as OBJ). Nothing of N.I.C.E. 1 is used by the game. **No format is the one of N.I.C.E. 2**:
no SYN archives, no `!SSM`, no `.LVL`/`.OIF`/`.TXI`/`.OBI`/`.SND`, no car text files. Only TGA, WAV and AVI are shared.

| Folder | What | Format |
|---|---|---|
| `LvlMaps\test1..12.rda` | 12 tracks (exe also names `test13`, not shipped) | own, see below |
| `idls\*.idl` | racing line of the computer drivers, one per track | `i16` per road point, see below |
| `Objects\*.TBO` | 3 cars (Hellcat, Impala, Mustang) in 3 detail levels, shadow, cockpit views; weapons and pick-ups | own, see below |
| `TXPAGES\`, `BackDrops\`, `Div\`, `M\`, `PANELS\` | texture pages (512 px wide), skies, menus, dials, cockpits; car paints in `TXPAGES\<car>\` (23, 24, 23 files: 21, 23, 20 paints and the wheel pictures) | TGA, mostly type 2 at 16 bit, some type 1 (8 bit palette) |
| `PALETTEN\*.ACT`, `*.IPL` | 768-byte palettes and 32 KB light tables per scenario and time of day (`%d_%d.act`, `_n` = night) | only for the 8 bit renderer |
| `Sounds\*.WAV` | 39 sounds (engine, brakes, weapons) | PCM 22050 Hz, mono, 16 bit |
| `A\*.FLI`, `VIDEOS\*.AVI` | animations of the shop, films | FLI, AVI |

The exe names the tracks only by number; the lengths of the `.idl` files pair them: test1 Aegypten, 2 Maya, 3 Arktik,
4 Chicago, 5 Kaktus, 6 China, 7..12 the same scenarios' second tracks (`Aegypten2` ... `China2`), each with its own list of
texture pages in the exe (ground, road, lights, sprites, signs, tunnel, scenery; `N` = night copies).

### The German "ALL IN ONE" and its TRACK PACK (checked 2026-12-17)

GOG sells two builds under the same game id (both write the same registry key, the last one installed wins): the English
one (`nice1.exe` ... `nice4.exe`, folders as above) and the German "ALL IN ONE" (`niceaio.exe`, folder names in capitals:
`LVLMAPS`, `IDLS`, `OBJECTS`, `PALETTEN`, `BACKDROPS`). The German one adds the TRACK PACK and a BONUSTRACK, 13 tracks in
`Lvlmaps2\test1..13.rda` with `IDLS2\*.IDL` and `Paletten2\` (same file formats; `tools/n1.py check` reads all 25 exactly).
The game's twelve are the same in both builds: every `.rda`, `.idl`, mesh, sound and sky is byte for byte the same; 12 of the
English texture pages differ from the German ones, same size, only in their lettering (adverts `WERBUNG1..6`, `Signs`,
`BOX`, `BoxN`, `WERBUNG4N` and a sign on `arktic`/`arkticN`).

Pairs by the `.idl` lengths: test1 `Grieche`, 2 `Sifi`, 3 `Schotte`, 4 `Schweiz`, 5 `Moskau`, 6 `Malta`, 7..12 the same
scenarios' second tracks, 13 `Bonus`. The lists of texture pages follow China's in `niceaio.exe`, in the same layout
(day and night): road `street<place>`, adverts `werbung1..6`, `signs`, `Box`, then `<Place>2`, `<Place>`, `<Place>1`;
skies `BackDrops\<Place>_.tga`, land `ground_<place>`. These skies are 512 x 180, the picture in the left 480 and black
to the right (the game's are 480 wide). New in the tracks:
* jumps whose road points go on every 2048 over the gap (the game's have one segment of 8192): the gap is where the points
  have no road faces (`0x8020`) nearest to them; one to four gaps on 10 of 13 tracks, none on test3, test4, test10;
* raised roads at 1024 to 4096 above the ground, a slow spiral climb to 6145 (test6, test10), loops on raised road (test8,
  test10, top 12291);
* face flags without `0x20`: 9 (triangles, the second word an RGB 565 grey) and 16 (quads, second word 2..6), small
  upright faces on test3 and test9 (27 and 3), flat-coloured like every untextured face; and `0x4021` (= the walls'
  `0x4020` with bit `0x1`) on 1604 upright faces of test10 (4 also on the game's test1). The road points carry the same
  flags 1..13 as the game's twelve; nothing new there. `niceaio.exe` tests face flags only as bytes `+5 & 0x01`, `0x08`
  and `0x20` (bits `0x100`, `0x800`, `0x2000`) in its draw code; no test of bits `0x01`, `0x08` or `0x10` was found (all
  `test`/`and` on `[reg + 4..7]` searched, 2026-12-17), so they look like leftovers of the editor (in N.I.C.E. 2 bit `0x01`
  is the editor's and cleared on load). They change neither driving nor the computer drivers: nothing to port.

### `.rda` track

Little endian, read whole into a buffer (loader 0x41b2d8, at most 0x16e360 bytes). Units: the road points lie 2048 apart (8192
over the gap of a jump) and the road is about 2560 wide (faces with flag `0x8000`, measured on test1). The cars give the scale: the Impala mesh is 634 long (a 1958 Impala is 5.3 m), the
Mustang 575 (a Mach 1 is 4.8 m), so one N1 unit is about 8.3 mm, 1/12 of an N2 unit (the road 21 m wide: three lanes, a lap of
0.9 to 1.1 million units 7.5 to 9.5 km). Y is up, as in N.I.C.E. 2.

```
u32 n                    road points
u32 pvsBytes             size of the visibility block
road[n], 16 bytes:       i32 x, y, z (centre line), u32 w: w >> 8 = byte offset of the point's visibility list,
                         w & 0xff = a flag of the point (0 at 85 %, values 1..13; read by the lap code 0x40af00, not decoded)
visibility block, one list per road point:
                         u16 count, i16 cell x, i16 cell z, count x (i8 dx, i8 dz): the cells to draw, far ones first
cell table:              u32 k (the cell meshes start at table + 4k);
                         256 buckets of 8 bytes at table + 8h; a bucket holds its entry count at +4; entries (i16 cell x,
                         i16 cell z, u32 offset in u16 words from the mesh start, u32 length) follow at a distance
                         of (length + 2) x 4 bytes each; bucket = (cell x + 0x13d x cell z) & 0xff (lookup 0x40d18c)
cell meshes:             header 24 bytes: u16 nVerts, u16 nFaces, i16 cell x, i16 cell z, f32 x 4 (a bounding sphere?),
                         then vertices and faces as in .TBO
```

Cells are 4096 square; vertex x and z are relative to the cell (`world = local + cell x 4096`), y is absolute. 650 to
1300 cells, 11,000 to 18,500 faces per track. No light values are stored (the 8 bit renderer shades by the palette
tables). The flat ground outside the cells is not in the file: a tiled 64 x 64 texture (`ground_*.tga`) and a sky
(`BackDrops`). No track crosses itself, there are no bridges over the road.

### `.TBO` mesh

```
u16 nVerts, u16 nFaces, u32 0
vertex[nVerts]  f32 x, y, z
face[nFaces]    u16 corners (3..12), u16 ? (0 in most cars, varies in others), u32 flags, f32 normal x, y, z,
                corners x (u16 vertex, u16 u, u16 v, u16 0)
```

u and v are in 1/16 pixel of the page. The flags share their bits with N.I.C.E. 2's faces: `0x20` textured, `0x2000`
colour-keyed (holes); `0x8000` marks the road a car drives on
(up-facing faces of page 0, and of page 4 in tunnels); `0x4000` appears on page 0 on upright faces (walls) and is not decoded. In tracks, `(flags >> 16) & 0xff` = 0..6
picks the page: entry 8 + page of the scenario's list of pages in the exe (the v values of each page index stay below the
page's height: shown by `game/n1track.c`, signs read the right way). The second word is a colour in RGB 565 on faces
without texture, and a light step 7..30 on textured ones (the 8 bit renderer takes row 4 x step of the scenario's `.IPL`;
compared with the `.ACT` palette the steps 0, 8, 12, 16, 20, 24, 31 give about 0.48, 0.55, 0.71, 0.80, 0.94, 1.02, 1.16 of
the page's colour: measured on the tables, the renderer itself is not traced). `view1`/`view2` are the high-detail car
shifted up and down (cockpit and mirror?).

The weapons' marks on the road are flat `.TBO` objects (y = 0, a fan of faces, flags `0x2020`) textured from
`TXPAGES\sprites.tga` (512 x 384): `kucheln` (ball bearings, x -767..1001 across, z -534..583 along, the steel balls at u
191..333, v 266..356 px), `naegel` (nails, u 336..465), `oel_lache` (oil, flags `0x820`, u 8..174). The game that drops
them plays sound 26 of its list (`NAGEL.WAV`) for nails and ball bearings, 20 (`OEL.WAV`) for oil; `LPMODUL.WAV` (30)
loops while one of the car's timed items is on. `game/main.c` turns the bright spots of `kucheln`'s picture into steel balls
(`n1_object` in `game/n1track.c`, 1/12 scale; a spot of 5 to 12 pixels is one ball, a larger one several).

Pages per scenario, by day (entries 8..14 of each list; the land is entry 2 and the sky entry 1; the night lists use
copies ending in `N`):

| Scenario | Pages 0..6 | Land | Sky (`BackDrops`) |
|---|---|---|---|
| Egypt | streetn1, werbung1, signs, Box, tunegypt, Egypten, Wueste | ground_egypt | Egypten |
| Maya | streetn2, werbung2, signs, Box, tunnel, advpark, dschu | ground_maya | advpark |
| Arctic | street3, werbung3, signs, Box, tuarktic, arktic, arktic1 | ground_ice | Eis |
| Chicago | streetn3, werbung4, signs, Box, ami, haus1c, baum | ground_chic | Amerika |
| Cactus | streetn4, werbung5, signs, Box, Kaktus2, Kaktus, Kaktus1 | ground_Kak | Kaktus |
| China | streetn, werbung6, signs, Box, China2, China, China1 | ground_China | ChinaBack |

Skies are 480 x 180 with the horizon at the lower edge; the faces of N1 and N2 turn the same way (corner 0, 1, 2 counted
against the stored normal with the same sign on every N1 face and every face of `austria1`), so nothing is mirrored.

### `.idl` racing line

One `i16` per road point (the count equals the track's), values about -1170..1180: the racing line's offset to the right
of the centre line in N1 units (within the road's half width of about 1280 at all but a few points; it goes to the inside of
curves). Loaded into 0x4d360c. The file names pair with the tracks (`Aegypten` = test1, `Aegypten2` = test7, ...).

### Heights: jumps, loops, bumps

The roads lie at y = 0 except in three kinds of places, the same on every track (measured on all 12):

| | N1 road points | Height | What |
|---|---|---|---|
| Jump | 8 | 1568 (131 N2 units) | ramp up over 3 points at about 11 degrees, a gap of 8192 (683 N2 units) without road faces, ramp down |
| Loop | 19 | 10236 (853 N2 units) | the road goes round a vertical circle, 436 forward per point |
| Bump | 3 | 64 | a low hump; several in a row on some tracks |

Every track has one to three jumps; all but test9 (Arctic II) have one or two loops.

### What N.I.C.E. 2's simulation would need

Package 1 (2026-12-15) is `game/n1track.c`: folders `N1Egypt` ... `N1China`, levels `N1Egypt1` (first track) and
`N1Egypt2` (second), read from the N1 folder (`--set nice1dir=<folder>`, else the GOG or Steam installation). It writes a `.LVL` in memory:
the cells sorted by their nearest road point, scaled by 1/12, faces of more than four corners cut into fans of quads and
triangles, light `a` = 204 x the step's brightness, uv from 1/16 pixel to N2's 1/4096 by the page's size; a flat grid of the
land texture around the cells; one N2 road point per N1 point (2048 apart, 171 N2 units: about five times as far apart as
N2's own) with its frame and draw ranges from the cells of the point and its neighbours; no racing line, no objects. `.TXI`
lists the seven pages and the land, the pages come from `TXPAGES` as they are (16 bit or 8 bit TGA, the 256-colour copies
are not needed). The sky is a ball of 16 sides built there, the N1 picture four times round.

Package 2 (2026-12-15), to drive: five N2 road points per 2048 N1 units (34 N2 units apart, as N2's own; twenty over a
jump's gap) on a Catmull-Rom spline through N1's, the right side level, carried along through a loop (package 3); the
racing line from the `.idl` (/12, along the right side); curve hints as for `austria4` (computed with sines, no angle
functions, so the same on every computer); tunnels where the road has page 4; road faces (`0x8000`) take copies of their
page named `N1ROAD_0..6`, which `TXExtra.txt` gives N2's asphalt (`80,0,0.4`), the land grass, Arctic's snow. The faces a car
can reach (within 3500 N1 units of the centre line) come in groups by N1 point, the far ones after them outside every draw
range. `R1Egypt1` etc. are the reversed twins (as N2's: point 0 first, columns 0 and 2 negated). Three needs of the engine
that N2's own tracks always meet:
* every vertex gets its road point by a walk of at most 128 points from the last vertex's (0x4169d0): the vertices are
  written in the order of their nearest road point, else the walk stops early and the road's faces land in the wrong lists
  (the cars then fall through);
* the engine looks at the first placed object of every point's range even when there is none: one object without a mesh
  far below;
* the wheels read the colour below them from the 256-colour copy of the face's texture (`Textures\256col`, 256 x 256,
  8 bit; dust): it is made from the page, stretched, in a fixed 3-3-2 palette.

Driven with computer drivers (`--race`, Phantom): the road, racing line and curves work; on Arctic II (no loop) whole laps
at gravity 100, both ways. Jumps need about 208 km/h at the ramp's edge with N2's gravity 180, the computer cars come with
about 194 and fall into the gap; a car that falls there is put back on the road point above the gap and falls again, for
ever. At gravity 100 (a setting of the game) they jump. Loops: a car at 212 km/h climbs some 400 of the 853 units and rolls
back; N2's physics does not go round them.

Package 3 (2026-12-15, the owner's choice): help in `game/` after every step of the engine, which stays as it is
(`race.c`, `n1_help`), only on N1 tracks, switchable (`nice1plain=1`: plain N2 physics; sent along over LAN):
* `n1_zones` marks the road points: a jump's gap (an N1 segment above the ground and longer than 4096: 8192; on the TRACK
  PACK also a segment above the ground with an end without road faces) and a loop (a run of points above the ground that
  reaches 5000, one point more each side, and within 5 points of a segment steeper than 1 in 2: the same points on the
  game's twelve, on the TRACK PACK not its long raised roads); found in the geometry, no table per track;
* over a gap a car in the air feels 55 % of the race's gravity (the engine's own on a wheel in the air: 9.81 x setting / 100
  in its 0.1-unit velocity), so it clears the gap from about 150 km/h; one that falls into it anyway is put on the road three
  points behind the gap (`n2_grid_place`, as the engine's reset);
* in a loop a car drives freely, as in N.I.C.E. 1 (2026-12-16, the owner's wish; first it was led along the road at
  108 km/h at least, which felt like a roller coaster). How N1 does it (nice1.exe, the same in nice4.exe): a car is a free
  body, three probes along its own down axis find the road whatever way up it is; on the road gravity (2560 units/s²,
  1/256 m units) acts only along the car's forward axis, so a car slows going up and rolls back when too slow; upside down
  (up.y < 0) below 80 km/h the probes are cut short and the car falls; a car that fell is put back behind (its respawn
  point, 1000 above, speed 0). Here (`loop_ride`): the engine's world gravity (9.81 for a wheel on the road, the race's in
  the air) is taken back and N1's put in: along the car's way 4.69 (N1's in the km/h the speedometer shows, the loop here
  being twice as big as in N1's physics), and towards the road as hard as the engine's own; upside down below 80 km/h
  nothing is added, the car falls; farther than 200 from its road point it is put 80 points (some 290) before the loop
  to run up. The engine's curve radius for the computer drivers (`road_radius`, taken on the map, where a loop is a
  point) is cleared for loop points, else they braked to a crawl before the top; and on the road in a loop a computer
  driver goes at least 104 km/h (N1's road points carry target speeds for its computer drivers; without it they came
  back from a fall too slow and fell again, for ever, on Chicago II reversed). Through Egypt I's loop a Phantom comes
  in at 200 km/h and over the top at about 120. All 24 tracks with four computer cars, 300 s: every car through every
  loop (one to five times), a fall now and then (after a knock), put back and on.
* putting back as N.I.C.E. 1 does it (2026-12-16; nice1.exe 0x40da8c, reset when the car is below the ground, off the
  road for 0.5 s or 16384 units from its road point; N1's road index only goes forward, 0x40ae04, so driving that far
  against the way puts a car back): each car keeps the farthest road point it reached; more than 38 points (N1's 16384
  units) behind it, it is put on the point before (not in a gap or loop), facing along, at rest. A jump of more than 8
  points in one step is a putting back (the engine's own for a car stuck, or this help's) and starts it afresh. After any
  putting back of this help the player sees N1's picture "Let's try again! Get back on the track!!!!!" for 3.5 s, cut out
  of the player's `Div\monitor.tga` (x 67, y 649, 475 x 84, black clear; at 83, 70 of N1's 640 x 480). N1's other two
  reasons are N2's own business here. 24 tracks with four computer cars, 300 s: no car put back for the way.
* a computer driver that gets no farther for 15 s (not finished, not a wreck) is put 8 road points (some 270 units) past
  its farthest point, on the road, at rest (`N1_STUCK`, `N1_PAST`; 2026-12-17: about one car in 70 had stood for a minute
  or more, rolling up and down the edge of a curved climb on Switzerland II; put back behind, it stuck there again).
* see-through faces (`0x2000`, not road) that hang across the road's centre line at the height of the cars (lower end less
  than 400 N1 units above the road, upper end above it; not within 10 points of a loop) go with the far faces, which no
  car hits (`curtain` in `n1track.c`): the engine stops a car at the front of any face in its road point's lists, and the
  lower part of the arch's banner on test10 stopped every car on the reversed twin. All 25 tracks: only test10's two
  arches (points 23 and 350) have such faces.
Every car on every track (2026-12-23; before, slow cars never got through a loop and fell into jumps):
* over a gap the gravity is chosen so that the car lands just behind it at the speed it has (`gap_ride`), never more than 55 %,
  from 54 km/h on; slower it falls and is put behind the gap;
* in a loop a player on the gas is brought to 120 km/h at least (`N1_LOOP_CARRY`, 40 m/s²); who lets go of it falls as before;
* within 60 points before a loop a car in the air is pulled down harder (`before_loop`): Swiss II's crest threw fast cars
  against the wall beside its loop;
* road that leans sideways more than some 17 degrees without a wall is zone 3 (`N1_BANK`): no car is put there (Malta I: put back
  on a steep bank it slid off, again and again), nor less than 60 points before a jump (`n1_place`);
* a player on the gas who gets no farther for 40 s is put past the place, as a computer driver after 15 s (after 40 s when it was
  put back to run up again); never on the last points of a loop nor right before a jump (`n1_past`);
* the added ground (`highland`) is in the race's level, too: its floors and slopes near the road go with the faces of their road
  point (`n1_set_plateau(2)`), so that cars stand on it. Dropped on 1560 places of five tracks 1547 cars stayed on it, 530 without.
Measured: 48 cars (45 of N2, 3 of N1) on 25 tracks both ways, as computer drivers and as a player: all 4800 get round.

Two things of package 2 had to change for it: in a loop the right side is now carried along from point to point (before
it was computed level from the direction, which turned sideways where a loop leans 0.1 to the side near the vertical);
and faces and vertices now take the N1 point nearest in space, not on the map (on the map the road after a loop was
nearest to the loop's points, its faces landed in their lists, and the cars fell through behind the loop).
Measured with four computer cars (Phantom, gravity 180, 300 s): on all 24 tracks (12 and the reversed twins) every car
in its second lap or further, none stuck; with `nice1plain=1` all stay at the first jump of Egypt I.

The simulation (`engine/`) reads only N2 files, so N1 content would have to be turned into them, the way `game/alps4.c`
builds Austria 4 while it is read: a `.LVL` (vertices, faces with at most 4 corners, road points every ~33 units with their
frames, draw ranges, curve hints and speed caps, lane lists come from the faces), `.TXI`/`.OBI`, `TXExtra.txt` (surfaces),
`.SND`/`Sounds.txt` and the level text (tunnels, pit lane). Racing line: from `.idl`. Light: computed (none stored).
The cars have no physics values in any file: they live in `nice1.exe`, in another model than N2's. An N1 car in N2 would
need a `<car>.txt` with N2 values (own or borrowed from a similar N2 car) and its mesh as `.OIF`.

### N1 cars on N2 physics (owner's decision 2026-12-15)

The cars drive on N.I.C.E. 2's physics, unchanged. Their values are made as plausible as possible in N2's terms, and the
originals' character stays: what is fast in N1 is fast in N2. N1's own physics values in `nice1.exe` are not traced (another
model); the source is the N1 manual (power, top speed, handling) and the league order Impala < Mustang < Hellcat.

Rule: take the nearest N2 car as a template, scale its torque curve (and `#GRIP` 2 traction) to N1's power, scale all gear
ratios so that the limiter speed (`Car.top_speed`, units/s x 0.36 = km/h) is N1's top speed, set mass, grip and brakes from
the manual's words. Template ratios belong to the template's wheel radius; with the N1 wheel they are scaled by
r(N1) / r(template). Everything else (`#GRIP` 1, 3, 4, `#REFU`, sound) as the template's.

| | Impala (Chevrolet Impala Coupe, 1958) | Mustang (Ford Mustang EXTREME) | Hellcat (Synetic Prototype Hellcat V2) |
|---|---|---|---|
| Manual | 350 HP basic (500 tuned), 140 mph, sturdy, takes fast curves almost at full throttle | 390 HP basic (800 tuned), 160 mph, firm grip, "dream-like" curve speed | 600 HP Chevy engine, 190 mph; 2500 HP turbine, 300 mph; hard to control |
| Template | `phant` (class 2, 348 HP; the demo's Mustang) | `phant` | `sgtt` (class 1, 522 HP, 6 gears) |
| Torque | x 1.007, peak 506 Nm | x 1.122, peak 563 Nm | x 1.149, peak 787 Nm |
| Ratios | x 1.178 (top gear 3.267) | x 1.031 (2.860) | x 0.943 (2.403) |
| Top speed | 625 units/s = 225 km/h | 714 = 257 km/h | 972 = 350 km/h (*) |
| Mass | 1700 | 1550 | 1400 |
| Grip `#GRIP` 0 | 46 (as template) | 52 (between classics 46 and sports 64) | 60 (below sports: hard to control) |
| Brakes `#BREM` | 19, 50 | 21, 50 | 29, 100 |
| Class | 2 | 2 | 1 |

(*) N2 has no switchable turbine. 190 mph alone would put N1's fastest car in the middle of N2's sports cars, so its top
speed sits between the two figures, with N2's fastest (Ninja 354 km/h); the nitro booster is its turbine. The Mustang's
engine explosion and the Impala's sturdy body have no counterpart in N2's car values and are left out. N1's tuning (five
levels, engine about +8..10 % each, brakes +10 %) matches N2's own, so N2's workshop applies unchanged.

### The N1 cars as N2 car folders (`game/n1car.c`, 2026-12-15)

`Autos\N1Impala`, `N1Mustang`, `N1Hellcat` (codes `N1IMPALA` ...) are served from the N1 folder while they are read:

* **Text:** the template's `<car>.txt` out of the player's N2 data, changed as in the table above. `#GETR` ratios are also
  multiplied by r(N1) / r(template), so the limiter speeds are the table's. `#REIF` from the N1 mesh: axles and wheel radius
  measured on the painted wheels (below), half track = the body's side beside the wheel + 0.1 - half the wheel's width (0.4 r);
  `#REIF` 6 = the template's x r / r(template). `#LITS` on the body's ends (`end_of`: where a line along the car
  at 0.7 of the half width and 0.45 / 0.35 of the height meets the mesh; N1 keeps its lamps in the exe). `#GRIP` 1, 3, 4,
  `#REIF` 7..9, `#SOUN`, `#VCAM`, `#REFU` as the template's.
* **Meshes:** `hidt` and `norm` = `<car>_dt1.TBO`, `ldt1` = dt2, `ldt2` = dt3; x 1/12, y moved so that the painted wheels'
  centre is at the body's origin (where an N2 wheel stands at rest: the ground is one wheel radius below). Faces of more than 10
  corners in fans; textured faces (flag 0x20, all on page 0 = the paint) become 0x120 with the texture named like the code (the
  paint replaces it), the others flat 0x100 with N1's RGB 565 colour. N1's corner order already turns like N2's. uv: 1/16 pixel
  of the paint page (512 wide; 482, 529 and 425 high) to N2's /4096. `shadow`, `view1`/`view2` (cockpit) are not used.
* **Wheels:** N1 has no wheel meshes. The wheels are painted on the body's sides, and the exe draws them as pictures out of
  `TXPAGES\<car>\reifen.tga` (6 x 4 pictures of a turning wheel, about 60 x 50 px; Mustang 6 x 2 of 71 x 73; the Hellcat
  has `REIFENV` (front, smaller) and `REIFENH` (rear) too). Measured on the paints (side faces map u, v linearly to z, y):
  The Impala's sides bulge over its wheels, so the disc is drawn wider until it stands in front of the body (the track of the physics
  stays); the painted wheels are made dark in the pictures while they are read, or they show when a wheel steers or moves up and down.

  | | radius | centre y | front axle z | rear axle z | (N1 units; the body reaches y = -80) |
  |---|---|---|---|---|---|
  | Impala | 29 | -48 | 197.5 | -147.5 | |
  | Mustang | 34 | -44 | 167.5 | -167.5 | |
  | Hellcat | front 43, rear 55: 49 | -29 | 262 | -223 | wheelbase 40 N2 units, sgtt's 23 |

  `R_<code>.OIF` is made: a disc of ten sides, the first picture of the wheel sheet on both sides (texture `<code>W`), a dark
  tread. One size for all four wheels (N2 has one wheel mesh).
* **Paints:** all pictures of `TXPAGES\<car>` but `reifen*`, by name: 21, 23, 20. Room for them: the engine's car record keeps
  10 names of `#TEXT` (0x140 + 12 each, up to `#LITS` at 0x1b8; only for its texture handle, nothing of the race depends on
  it, and it is not changed), the game's own car (`n2d_car`) 32 instead of 16, the menu's paint row every one instead of 8
  (N2's cars have 8, the bus 1, so nothing changes for them). A driver's paint from 16 on (`OLD_PAINT`) is a look of the 1998
  demo only for cars that have one; for the others it is their own paint. Replays keep the paint as 32 bits, LAN as a byte.
* `colli.OIF`: the body's box. Sounds (`motor`, `motor2`, `hupe`): the template's files.

Measured alone on the track (`--check-race`, best lap of two): Austria 1 Impala 84.2 s (Phantom 84.0, Eagle 83.4), Mustang
79.1, Hellcat 70.6 (sgtt 70.5, Ninja 69.0); Arizona 1 Impala 82.9 (Phantom 82.6), Mustang 78.8, Hellcat 72.2 (sgtt 71.3).
The Hellcat with sgtt's wheelbase would be 0.4 s faster on Austria 1: its own is kept.
