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
| `.SYN` | container (`FNYS`) | **verified**, all 268 containers / 3,714 entries |
| `!SSM` | LZSS compression of every SYN entry | **verified** |
| `.LVL` | track geometry, road spline, object placements | **verified layout** (64 files, exact size); several fields unnamed |
| `.TXI` | texture list of a track | **verified** |
| `.OBI` | object type list of a track | **verified** |
| `.TXT` (track) | tank/tunnel ranges, `TXExtra.txt` surface table, `Sounds.txt` | readable text, meaning partly known |
| `.SND` | positional ambient sounds | binary, partly understood |
| `.OIF` | 3D object mesh (IFF `FORM`, big endian) | chunk layout seen, not decoded yet |
| `.TGA` | textures, menus | standard Truevision TGA (Pillow reads them) |
| `.RPY` | replays / demo laps | not looked at |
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
+4   u16  unknown (0..~70, 0xFFFF often), copied unchanged
+6   u8   a  (engine: a/255.0)
+7   u8   b  (engine: b/255.0)
+8   f32  nx, ny, nz  (unit normal; X is negated by the mirror flag)
+20  u16  corner count (3 or 4)
+22  u16  0
+24  corner[4], 6 bytes each:
          u16 vertex index, i16 u, i16 v
          texture coordinate = (s + 8) / 4096.0
```

With the mirror flag set, the engine stores corners in reverse order.

### Road point (76 bytes)

The road is a closed loop of points. The engine appends a copy of point 0
after the last point.

```
+0   f32 x, y, z     centre-line position
+12  f32 f3          (engine slot 13; negated when mirrored ≠ reversed)
+16  f32 f4          distance along the track (0, 32, 64, … for evenly spaced points)
+20  f32 mat[9]      orientation basis (engine calls FUN_0042eb80 on it: normalisation?)
+56  u16 s38[5]      unknown
+66  i16 s42         engine: float; 0 is replaced by 1000.0
+68  u16 s44         unknown
+70  u16 s46         unknown (not copied)
+72  f32 f48         unknown (not copied)
```

### Object placement (56 bytes)

```
+0   f32 x, y, z
+12  f32 f[10]       scale? + 3x3 rotation (values like 0.9998 / ±0.02 / 0.857 / 0.514)
+52  u16 shadow      offset into the shadow array (steps of 4)
+54  u16 type        index into the .OBI list (0xFFFF = none)
```

## `.TXI` / `.OBI`

A list of names in 32-byte NUL-padded slots, terminated by an empty slot
(the engine reads at most 0x2000 bytes = 256 names).

* TXI: texture names, looked up as `<Track>\Textures\<name>.TGA`. The name
  `REIFEN` is special: it is loaded from the shared folder (`Div`).
* OBI: object names, looked up as `<Track>\Objects\<name>.OIF`. A leading
  `&` marks some names (meaning unknown, maybe billboards/sprites).
  After the track objects the engine loads fixed objects (SkyBall,
  car shadow, oil stains, rocket, mine, grenade, flame, numbers 1-8, …).

## `.OIF` objects

IFF-style, **big endian**: `FORM <u32 size> 3DOB`, then chunks `HEAD`
(sizes/counts), `VRTX` (f32 xyz triples), `POLY` (polygons with
texture coordinates). Cars have LOD folders `hidt`, `norm`, `ldt1`, `ldt2`.
Not decoded yet.

## Track text files

* `<level>.txt`: sections `#TANK` (pit/refuel road ranges?) and `#TUNN`
  (pairs of road-point indices that are tunnels).
* `TXExtra.txt`: surface physics per texture name, e.g.
  `asphalt,80,0,0.4` or `gras,0,3,2.0,0.15,0.7,0.3`.
* `Sounds.txt`: ambient sound list (`file.wav,flags…,volume,range`).
* `<level>.SND`: u16 count + 16-byte header?, then records with a
  position (3×f32) and the sound index. To be confirmed.

## Car data

`Autos\<car>\<car>.txt` is plain text with `#` sections (`#REIF` tyres,
`#TEXT` texture list, `#NMKU` torque curve?, `#GETR` gearbox, `#GRIP`,
`#LITS` lights, `#BREM` brakes, `#SOUN`, `#VCAM` camera, …).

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
