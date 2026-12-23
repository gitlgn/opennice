# Faults found and fixed

## In the original games

| Fault | Where | In opennice |
|---|---|---|
| Ground and walls vanish at high detail: a stretch with more than 6000 corners in view is left out as a whole | N.I.C.E. 2, drawing | fixed: no such limit |
| Other cars appear only from about 100 m, in the mirror from 60 m; their rear wheels later than the body | N.I.C.E. 2, drawing | fixed: drawn as far as one can see |
| The picture is made for 4:3 and stretched on wide screens; displays and mirror keep their size and become tiny | N.I.C.E. 2, drawing | fixed: wide screens show more to the sides, displays grow with the resolution |
| Spectators and Corsica's flat cows are lit from one side only, half of them look black | N.I.C.E. 2, light | fixed: lit from every side |
| On mirrored tracks the sounds of the surroundings and the sky stay where they were | N.I.C.E. 2, mirrored tracks | fixed: mirrored, too |
| A division by zero in two routines of the computer drivers and weapons can end the program | N.I.C.E. 2, race | fixed: the result is 0 |
| A repair after a race is free if you can pay it; if you cannot, it is done anyway and puts you into debt | N.I.C.E. 2, career | kept, as many know it; *Paid repairs* in the race options corrects it |
| The trip from Arizona I to Germany costs nothing, a zero in the game's table | N.I.C.E. 2, career | kept |
| A fourth track of Austria lies unfinished in the files: no racing line, no curve hints, no rails, holes beside the road | N.I.C.E. 2, files | finished, "Alpine Grand Prix IV (Hidden)" |
| 30 of Eddi's clips are never shown | N.I.C.E. 2, files | they can be watched, some have a place now |
| Music needs the CD in the drive | both games | fixed: plays the soundtracks as files |
| Settings need administrator rights | N.I.C.E. 2, Windows | fixed: a file beside the program |
| Villages on raised ground and trees beside high roads hang in the air, there is land only at the bottom | N.I.C.E. 1, Track Pack | fixed: ground below them (switch *N.I.C.E. 1 raised ground*) |
| Two plain black faces lie in the very place of painted ones on the bonnet of the Hellcat | N.I.C.E. 1, files | left out |

Everything else that differs on purpose is listed in [status.md](status.md#differences-from-the-original).

## In opennice, before the first release

| Fault | Cause |
|---|---|
| 64 instead of 205 pictures a second on big tracks | every car looked for its shadow's ground on the whole track |
| The glow of bright things was never seen | its picture was read while it was still being written |
| Rain disappeared with calm edges | the smoothing over several pictures took the streaks away |
| A dark line moved along in front of the car | lit ground shaded itself |
| A tyre never burst at 100 % damage, no car dropped out | a block of the race loop had been overlooked |
| A car was repaired at the start of a race | handing out nitro and weapons reset the damage |
| Cars drove through the guard rails of Alpine Grand Prix IV | the rails were only a picture |
| The key that ended a clip also chose the menu entry behind it | the same press was used twice |
| Humming weapon sounds went on after a replay | they were not ended with the race |
| Computer cars stood still on some N.I.C.E. 1 tracks | see-through arches stopped them; whoever does not get on for 15 s is put further now |
| On tracks of N.I.C.E. 1 the view jumped onto the car at the end of a tunnel | unseen rock across the road counted as a wall for the camera; what the road leads through does not any more |
| Only the first controller worked | the others were not asked; now the one used last drives, or the one chosen |

## In opennice, since the first release

| Fault | Cause |
|---|---|
| Black spots in the paint: doors of the Ente, roof of the Armageddon, sides of the bus | inner and outer faces share corners, their common normals cancelled each other out; every side has its own now (`game/refine.c`) |
| With one controller chosen the others were dead in the menus, and the choice showed only a number | every controller works in the menus; the choice shows the names and remembers the device, not its number |
| Barriers, beacons, barrels, straw bales and telegraph poles on four tracks were plain grey or blue, Australia's street lamps bright green | their picture `kleinkram` was not found: the original only looks at the last 8 letters of a name, and the file is called `LEINKRAM.TGA`. For the lamps the numbers for the wind in trees were then taken for a colour, too |
| N.I.C.E. 1 tracks: slow cars never got through a loop, jumps were too hard (Moscow I), a car was put back right before the jump or on a steep bank (Malta I) | gravity over a gap goes by the car's speed, a push in the loop, places with a run-up to put a car back to; all 48 cars get round all 25 tracks both ways |
| Swiss II: cars fell through the added ground | it was only in the picture; now the race has it, too |
| The Hellcat's rear lights floated behind the car | placed on the body instead of on its box |
| No values for the N.I.C.E. 1 cars beside the car choice | worked out from the car's own file, as the original's table has them |
