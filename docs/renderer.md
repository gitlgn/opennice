# Native renderer (`game/`)

`opennice2.exe` is the start of the real program: it reads the original files itself, draws a track
with its objects, sky and cars, and plays a recorded race. Plain C and Direct3D 11, nothing but the
Windows SDK. The picture is not meant to be pixel-exact; the light and material rules are the
original's, resolution, filtering and smoothing are modern.

```
game\build.cmd
game\build\opennice2.exe <game dir> --replay <file.rpy>
game\build\opennice2.exe <game dir> --track Austria --level austria1 [--car CODE --paint N]
```

| Key | |
|---|---|
| Space, Left / Right | pause, 5 s back / forward |
| C, V | next car, view (chase, free, from above) |
| W A S D + mouse drag, Shift | free view |
| + / - | render scale 0.25 to 4 |
| F11, Esc | full screen (borderless), quit |

`--shot f.tga` draws one picture without opening a window (for checks), `--cam` takes the original's
camera (position, 3 axes, field of view value), `--bench N` times it. All options: top of `main.c`.

| File | |
|---|---|
| `data.c` | readers for SYN / SSM, TGA, LVL + TXI + OBI, OIF, car text, RPY |
| `draw.h`, `draw_d3d11.c` | drawing; the only file that knows the graphics API |
| `main.c` | scene, cars, cameras, window |

## Rules taken from the original

Addresses: n2_arc German 1.0.4. *Checked* = original code run in `tools/x86emu.py` against the
formula with 3000 random inputs, largest difference 2.6e-6.

* Sun by day: direction to the sun (-0.59761, 0.71714, -0.35857) (0x4990b0 x, b8 y, b4 z),
  strength k = 1.25 (0x4990d0), ambient c = 0.15 (0x485728).
* Light of a face = min(1, a × L + b); texture (or flat colour) × light.

| Faces | L |
|---|---|
| track, 0x100 clear | s × k + c, s = N·sun; from behind -0.3 × s |
| track, 0x100 set | vertex light |
| object, 0x100 set (0x41902d) | clamp(N·sun) × shadow × k + c per vertex |
| object, 0x100 clear (0x4195a3) | s × shadow × k + c, N of the face; from behind -0.1 × s |
| `&` object (0x41b485) | (shadow × k + c) × 0.71 |

* Objects whose OBI name starts with `&` (plants) are billboards (0x41adf0, 0x41b800, at night
  0x41c280): no rotation is passed, the mesh is turned about the vertical axis to face the camera.
* Cars are loaded with `%` before the name: the light offset b is ignored and smooth faces (0x100)
  get the gloss flag 0x80. Gloss (0x419070, *checked*): with r = the eye ray mirrored at N and
  h = max(0, r·sun), L' = min(1, 0.4 L + 0.6 (h² k shadow + c / 2)), plus white (4 (h - 0.75))³ for h > 0.75.
* The texture name `chrome` in a mesh marks window glass: flat colour 0x0987, smooth. In the high
  detail body also gloss, b = 0.3, a = 0.2.
* Paint effects (option 0x800): smooth faces with the car's paint (0x40efd0) and glass are drawn a
  second time with `Div\Textures\chrome2`, added with weight 0.025 + 0.15 × light (0x4198b4). Picture
  coordinates (*checked*): p = -r, m = sqrt(2 + 2 p.y) / 2, u = 0.5 + m p.x, v = 0.5 + m p.z.
* Car shadow: `Div\Textures\shadow_`, shape in the **alpha** channel, the left 800 × 2032 (of 4096) of
  the picture, strength 0.8 (`car_shdw.OIF`).
* The car position (physics, replay) is the ground point: body and wheels are drawn one wheel radius
  higher along the car's up axis. Wheel centres are then at (±track, y6 + travel, axle z) of `#REIF`
  and the tyres touch the road.
* Black texels are transparent only in faces with flag 0x2000 (colour key state, 0x409d4f).
* Sky: `<Track>\Objects\SkyBall.OIF` around the eye, scale 30.
* Projection: eye 5 units behind the camera position; field of view value 80 = 90° wide at 4:3.
  Wider windows keep the height and show more at the sides.

## Different on purpose

* Light is computed per pixel, reflections stay fixed to the world (the original turns the ray by
  the camera a second time, so they slide when the camera turns).
* Billboards face the eye instead of the picture plane: they do not turn when only the camera turns.
* The shadow follows the ground on a 6 × 10 grid, has the size of the car and fades in jumps.
* Mipmaps, 16× anisotropic filtering, 4× multisampling, smooth edges of keyed textures, free render
  scale; a real depth buffer (reversed, 32-bit) instead of sorting.
* Car motion between the 15 recorded frames per second is blended.

## Not there yet

Weather and night (fog is prepared, off), head and tail lights, dust, skid marks, items, damage,
tunnel light, the recorded TV cameras, mirror, dashboard, sound, live races from `engine/`.

Checked: all 61 levels load with the same triangle, road point and object counts as `tools/lvl.py`
(12 of them name a texture `kleinkram` that the game does not have: flat colour, as in the original);
all 47 cars drawn.
