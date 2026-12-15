# Film mode

A tool beside the game, not part of the release: it renders a script of shots out of replays into a video, without a
window. `movie\build.cmd` builds `movie\build\opennice2_movie.exe`: `game\main.c` with `N2_MOVIE`, which then includes
`movie.c` (the game's own drawing, camera and sound, nothing copied). `tools\release.ps1` does not know it.

    opennice2_movie.exe [--demo <folder with the imported 1998 demo>] <game folder> --movie script.txt

The pictures go straight to `ffmpeg` (it must be on the PATH): H.264, quality 14. The sound is mixed as the game would,
into a WAV, and put together with the picture at the end (AAC). The result shows the original game's pictures: keep it
private, like everything made out of the game's files.

`N2_MOVIE_LIST=1` in the environment prints the names of all cars (with their paints and the looks of the 1998 demo) and
tracks instead.

## Script

One command per line, `#` starts a comment. Units of the game: 10 are a metre.

| Line | |
|---|---|
| `size 1920x1080` | picture size |
| `fps 60` | pictures a second |
| `aa 8` | smooth edges 1, 2, 4, 8 |
| `sound 2` | channels of the sound, 2 to 8; 0 = none |
| `set name=number` | a setting as in `opennice2.ini` (`motionblur=1`, `film=1`, `hdtextures=1`, `democars=1`; map, names and dials are never drawn) |
| `out film.mp4` | the video |
| `frames folder` | instead: single TGA pictures, no sound |
| `record file.n2r Track level car,car,... seconds` | a race of computer drivers, kept as replay; only when the file is not there yet. `car:3` = paint 3, `car:o` = the look of the 1998 demo (needs `set democars=1` and `--demo`). Other race settings with `set` before it, e.g. `laps=1` |
| `arms 7,8,9,6` | the weapons of every car in the next `record`, full: 1 Gatling, 2 oil, 3 nails, 4 nail gun, 5 slicer, 6 mines, 7 homing missile, 8 EMP missile, 9 grenades, 10 .. 22 the rest of the game's list (`menu_weapon` in `game/menu.c`) |
| `replay file.n2r` | the recording the following shots show |
| `shot seconds` | a new shot |
| `black seconds` | black; texts and pictures can lie on it like on a shot. It runs on the replay before it |

In a shot:

| Line | |
|---|---|
| `from 12.5` | the replay's second where it starts |
| `speed 0.4` | slow motion (the blur stays that of real time) |
| `view chase` | one of the game's cameras: `chase`, `top`, `tv` (the replay's TV cameras), `hood`, `seat` |
| `follow 2` | the car of the game's cameras |
| `weather night` | other conditions than the recording's |
| `fade in 1`, `fade out 1` | from or to black |
| `roll 5` | turns the picture by degrees |
| `key T eye <point> look <point> [fov F]` | a free camera instead of `view`: where the eye is and what it looks at, T seconds into the shot. Between the keys the camera moves on a smooth curve, the field of view (vertical degrees, 50 if not given) eases. |

A point:

* `car N dx dy dz`: rides with car N, `dx` to the right, `dy` up, `dz` ahead, along the car's heading (it does not
  shake with the body). An eye that rides along stays on the car's side of rock and ground.
* `at T N dx dy dz`: a fixed point: where car N is at the replay's second T, with that offset (a camera at the side of
  the road that waits for the field).
* `world x y z`: a point of the track.

Over the picture (places and sizes in % of the picture's height and width, 0 0 = top left; any number of lines):

| Line | |
|---|---|
| `text "..." x y size` | a line of text, the menus' fonts. Then, in any order: `left`, `center` (the default) or `right` of x; `title` = the title font; `box` = dark letters on a white board; `color r g b` (0 .. 1); `move dx dy` (% a second); `show t0 t1` (seconds of the shot, faded in and out over 0.3 s). The script may be UTF-8: umlauts and „quotes“ are turned into the fonts' Windows-1252. The size is that of a line, the letters are about a third of it |
| `picture Track name u0 v0 u1 v1 x y height` | a part of a picture of the game (`Track\Textures\name.TGA`, then `Div\Textures`; pixels of a 256 x 256 picture), x its middle, y its top; `move`, `show` and `color` as for texts |
| `dim 0.5` | darkens the picture under the texts; `show` as for texts |

`N2_MOVIE_SCAN=1` in the environment reads the script's first replay and prints when cars jump (with how long and how
high above the ground) and when weapons are used, instead of making the film. A number above 1 is the height that counts
as a jump, in units (default 10 = 1 m).

## Example

    size 1920x1080
    aa 8
    set democars=1
    set laps=1
    record alpen.n2r Austria Austria2 sphc:o,mistxt:o,tails:o,ford,bus,Kart 200
    replay alpen.n2r
    out probe.mp4

    shot 4
      from 21
      fade in 0.8
      key 0 eye car 0 0 5 70 look car 0 0 5 0 fov 40
      key 4 eye car 0 20 5 55 look car 0 0 5 0 fov 40

    shot 4
      from 40
      key 0 eye at 44 0 0 160 -40 look car 0 fov 50

## Not yet

A shop window for single objects (weapons, cars turning), the burnout stage of the 1998
trailer.
