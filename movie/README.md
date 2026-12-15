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
| `replay file.n2r` | the recording the following shots show |
| `shot seconds` | a new shot |
| `black seconds` | black |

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

Text and title pictures, a shop window for single objects (weapons, cars turning), the burnout stage of the 1998
trailer.
