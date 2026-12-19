# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Race-frame sound logic: the track's ambient sounds 0x442130 and the camera car's
announcer block 0x4201a4..0x42041f of the race loop.

Both only steer the sound library (presentation), with three exceptions that matter
to a replay: the ambient routine draws from the race's random generator (one-shot
zone sounds), it keeps its zone state in memory (timers, fade, flags) and it stores
channel numbers in the car records; the announcer block keeps two car timers and the
acceleration stopwatch 0x4ab828 / 0x4ab830 / 0x4ab860.

Sound library (all start with "sound on" 0x46f5dc; with it clear they do nothing and
the two start calls return -1). The output mode i16 0x52ae00 picks the back end: 3 =
the game's own mixer (the test runs), 0 = also software, 1 / 2 = DirectSound buffers.
The 16 software channels are 0x4e4e00 + 0x84 x n (+0 in use, +8 dirty, +0xc 3D mode,
+0x10 loop, +0x14.. sample, +0x5c position, +0x68 velocity, +0x74 volume, +0x78 pitch,
+0x7c pan, +0x80 distance scale). fx(addr, *args) gets the call; int args as int,
float args as the float32 value. The port uses only the result of the two start calls.

    0x452540 (sound, loop, mode3d, volume)   start + set volume -> channel or -1  USED
    0x452580 (sound, loop, mode3d)           start -> channel or -1               USED
                 (mode 3: first free of the 16 channels, -1 if none is free or the
                 sample is missing; modes 1/2: the sound's own buffer, = sound)
    0x452760 (ch)                            stop (mode 3: frees the channel)
    0x4527b0 (ch, scale)                     distance scale (+0x80)
    0x452800 (ch, volume)                    volume (+0x74)
    0x452890 (ch, pan)                       pan (+0x7c)
    0x452900 (ch, ratio)                     pitch / frequency ratio (+0x78)
    0x4529a0 (ch, mode)                      3D mode: 2 positioned, 1 not (+0xc)
    0x452a20 (x, y, z, rot_ptr, vx, vy, vz)  listener: camera position, the pointer
                                             0x485784 (camera matrix), the camera
                                             car's velocity
    0x452b70 (ch, x, y, z, vx, vy, vz)       channel position / velocity
    0x452c90 ()                              per-frame commit of the dirty channels
    0x4522f0 (on)                            "no ambience" zone: 1 clears the
                                             mixer's two 0x2000-byte effect buffers
                                             once (0x52adb8 latch), 0 re-arms it
    0x44c000 ()                              network: positions the remote players'
                                             channels (table 0x4d9118) via 0x452b70
Which channel a start returns depends on which channels the mixer has freed (finished
one-shots), so it is device dependent; it only ever steers later sound calls and the
channel fields written here, never a random draw or another game value.

Ambient tables (loaded with the level by 0x4305c0..0x430c89, only with sound on and
option bit 0x8000; otherwise both counts are 0):
    0x4c16f0  u32  zone count (<= 64)              0x4c16fc  u32 sound-table count
    0x4c16f4  i32  channel of sound 0x16 (camera car flag +0x578)
    0x4c16f8  f32  effects volume                  0x4c3100  f32 other cars' volume
    0x4c3188  f32  ambience volume                 0x4c3104  u32 point count (<= 64)
    0x4c3108  i16[] sound numbers heard this frame, -1 terminated (debug display
                    0x422569 only)
    0x4c2500  sound table, 0x30 bytes, one per line of <track>\\Sounds.txt
              ("file.wav,a,b,c,d[,e,f,g,h]", defaults from 0x46e0c0):
              +0 i16 a, +2 i16 b = loops (0 = one-shot), +4 i16 d, +8 f32 c x 0.01
              volume, +0x10 / +0x12 i16 e / f = first delay min / max, +0xc /
              +0xe i16 g / h = repeat interval min / max (all x 0.1 s, defaults 50
              / 60), +0x14 char[24] file name, +0x2c i16 sample handle (0x452460
              load, -1 = failed)
    0x4c1f00  zones, 0x18 bytes (the .SND range records): +0 i16 first road point,
              +2 i16 last road point (no wrap-around: first > last never plays),
              +4 i16 sound-table index, +6 i16 its sample handle (-1: "no
              ambience" zone), +8 f32 one-shot timer, +0xc f32 fade 0..1, +0x10 /
              +0x12 i16 channels (loops play twice, pitch 0.95 pan 0.7 and pitch
              1.05 pan -0.7), +0x14 i16 active flag
    0x4c1700  point sounds, 0x20 bytes (the .SND point records): +0 f32 x, y, z,
              +0xc f32 volume, +0x10 f32 distance scale, +0x14 i16 sample handle,
              +0x16 i16 (999), +0x18 i16 sound-table index, +0x1a i16 channel,
              +0x1c / +0x1e i16 audible road range (from the nearest road point and
              the radius at load; wraps around when first > last)
The loader does not reset the timers and fades; entering a zone sets them.

Random draws (0x4481a0): only in a zone whose sound is a one-shot (+2 == 0) with a
valid handle: on entering, max - min of the first delay (if > 0), and whenever the
timer runs out (<= 0 or NaN), max - min of the repeat interval (if > 0); each draw
is min + rand % (max - min). They depend on the road point argument (the camera car's
road point), dt and the zone state only, so a replay can compute them once the
tables are loaded and it knows "sound on" (0x46f5dc: the registry setting and a
working DirectSound) and option bit 0x8000 at the level load.
"""
import struct

import physics as ph
import race as R

f = ph.f
_div = ph._div
_sqrt = R._sqrt
_W = 0xffffffff

G_SOUND_ON = 0x46f5dc
G_VIEW = 0x4af498
G_NET = 0x4c5b00
G_NET_SOUND = 0x4d4664        # network game: other cars' engines positioned
G_REPLAY = 0x4c01dc           # set while a replay plays (camera car not "in car")
G_OPTIONS = R.G_OPTIONS
CAM_POS, CAM_ROT = 0x485778, 0x485784
ZONE_N, ZONES, ZONE_SIZE = 0x4c16f0, 0x4c1f00, 0x18
POINT_N, POINTS, POINT_SIZE = 0x4c3104, 0x4c1700, 0x20
TABLE, TABLE_SIZE = 0x4c2500, 0x30
HEARD = 0x4c3108
CH_FLAG16 = 0x4c16f4
VOL_FX, VOL_CARS, VOL_AMB = 0x4c16f8, 0x4c3100, 0x4c3188
# announcer block
G_PIT_LAST = R.G_PIT_LAST     # 0x4ab800
G_RACE_MODE = 0x4ab894
G_FINISHED = 0x4ab8b8
T_RUN, T_100, T_200 = 0x4ab860, 0x4ab828, 0x4ab830
OPT_SOUND_FX = 0x400000

SND_START_VOL, SND_START, SND_STOP = 0x452540, 0x452580, 0x452760
SND_RANGE, SND_VOL, SND_PAN, SND_PITCH, SND_3D = 0x4527b0, 0x452800, 0x452890, 0x452900, 0x4529a0
SND_LISTENER, SND_POS, SND_COMMIT, SND_NOAMB, NET_POS = 0x452a20, 0x452b70, 0x452c90, 0x4522f0, 0x44c000


def _no_fx(addr, *args):
    return -1 if addr in (SND_START_VOL, SND_START) else None


def _s32(v):
    v &= _W
    return v - 0x100000000 if v & 0x80000000 else v


def _s16(v):
    v &= 0xffff
    return v - 0x10000 if v & 0x8000 else v


def _w16(m, a, v):
    m.write(a & _W, struct.pack('<H', v & 0xffff))


def _below(a, b):
    """x87 compare, C0: a < b or unordered."""
    return not (a >= b)


def _below_eq(a, b):
    """x87 compare, C0 or C3: a <= b or unordered."""
    return not (a > b)


def _equal(a, b):
    """x87 compare, C3: a == b or unordered."""
    return a == b or a != a or b != b


def _start(fx, addr, *args):
    r = fx(addr, *args)
    return _s32(-1 if r is None else r)


def _interval(m, lo_a, hi_a):
    """min + rand % (max - min) (no draw for max <= min), as seconds (x 0.1)."""
    lo = m.i16(lo_a)
    span = m.i16(hi_a) - lo
    v = lo
    if span > 0:
        v = lo + R._irem(R._rand(m), span)
    return f(f(float(v)) * 0.1)


def _car_engine(m, c, car, view, fx):
    """One car of the ambient routine's car loop (0x4421fa..0x44267d)."""
    F = lambda o: m.f32(car + o)
    pos = (F(0xac), F(0xb0), F(0xb4), F(0x114), F(0x118), F(0x11c))
    ch_a = m.i32(car + 0x73c)
    if ch_a >= 0:
        fx(SND_POS, ch_a, *pos)
    # load share between the two engine loops
    if m.i32(car + 0x72c) >= 0:
        t = f(_div(F(0x224), F(0x23c)) - 0.75)
        t = f(t * 8.0)
        if _below(t, 0.0):
            t = 0.0
        if not _below_eq(t, 1.0):
            t = 1.0
        t = f(F(0x278) * t)
    else:
        t = 0.0
    replay = m.u32(G_REPLAY)

    def loop_vol(ch):
        v = f(0.5 - F(0x278) * -0.4)
        if c == view and replay == 0:
            v = f(v * m.f32(VOL_FX) * 0.5)
            fx(SND_3D, ch, 1)
        else:
            fx(SND_3D, ch, 2)
            v = f(v * m.f32(VOL_CARS))
        return v

    ch = m.i32(car + 0x724)
    if ch >= 0:
        fx(SND_POS, ch, *pos)
        v = loop_vol(ch)
        fx(SND_VOL, ch, f(_sqrt(1.0 - t) * v))
        fx(SND_PITCH, ch, f(_div(F(0x224), F(0x26c))))
        # tyre squeal of the camera car (sound 0xd)
        if (_below(F(0x248), 0.0) and not _below_eq(F(0x224), 3000.0)
                and _equal(F(0x228), F(0x278)) and c == view and replay == 0
                and not m.u32(car + 0xa8) & 0x400):
            if m.i32(car + 0x734) < 0:
                m.put_u32(car + 0x734, _start(fx, SND_START_VOL, 0xd, 1, 1, 1.0) & _W)
            sq = m.i32(car + 0x734)
            if sq >= 0:
                s = f(_div(-F(0x248) * 5.0, F(0x25c)))
                if not _below_eq(s, 1.0):
                    s = 1.0
                fx(SND_VOL, sq, f(s * m.f32(VOL_FX)))
        elif m.i32(car + 0x734) >= 0:
            fx(SND_STOP, m.i32(car + 0x734))
            m.put_u32(car + 0x734, _W)
    ch = m.i32(car + 0x72c)
    if ch >= 0:
        fx(SND_POS, ch, *pos)
        v = loop_vol(ch)
        fx(SND_VOL, ch, f(_sqrt(t) * v))
        fx(SND_PITCH, ch, f(_div(F(0x224), F(0x26c))))
    # wind / rolling noise (sound 0): camera car, or every car in a network game
    net = m.u32(G_NET_SOUND)
    if c != view and net == 0:
        if m.i32(car + 0x738) >= 0:
            fx(SND_STOP, m.i32(car + 0x738))
            m.put_u32(car + 0x738, _W)
        return
    q = f(_div(F(0x1a8), F(0x184)) - 0.9)
    q = f(q * 0.15)
    if _below(q, 0.0):
        q = 0.0
    if not _below_eq(q, 1.0):
        q = 1.0
    q = f(_sqrt(q))
    q = f(q * 0.4)
    q = f(q * m.f32(VOL_FX))
    if not _below_eq(q, 0.003):
        if m.i32(car + 0x738) < 0:
            m.put_u32(car + 0x738, _start(fx, SND_START, 0, 1, 1 if net == 0 else 2) & _W)
        ch = m.i32(car + 0x738)
        if ch >= 0:
            fx(SND_VOL, ch, q)
            if m.u32(G_NET_SOUND):
                fx(SND_POS, m.i32(car + 0x738), *pos)
    elif m.i32(car + 0x738) >= 0:
        fx(SND_STOP, m.i32(car + 0x738))
        m.put_u32(car + 0x738, _W)


def _zone(m, z, rp, heard, fx):
    """One ambient zone (0x4426c3..0x4429ec); heard = [count]."""
    first, last, idx, h = m.i16(z), m.i16(z + 2), m.i16(z + 4), m.i16(z + 6)
    tab = (TABLE + idx * TABLE_SIZE) & _W
    dt = m.f32(ph.G_DT)
    if first <= rp <= last:
        if h < 0:                                        # "no ambience" zone
            if m.i16(z + 0x14) == 0:
                fx(SND_NOAMB, 1)
            _w16(m, z + 0x14, 1)
            return
        _w16(m, HEARD + 2 * heard[0], idx)
        heard[0] += 1
        if m.i16(tab + 2) != 0:                          # looping ambience, faded in
            if m.i16(z + 0x14) == 0:
                for o, pitch, pan in ((0x10, 0x3f733333, 0x3f333333), (0x12, 0x3f866666, 0xbf333333)):
                    if m.i16(z + o) < 0:
                        _w16(m, z + o, _start(fx, SND_START, h, 1, 1))
                        if m.i16(z + o) >= 0:
                            fx(SND_PITCH, m.i16(z + o), _f32bits(pitch))
                            fx(SND_PAN, m.i16(z + o), _f32bits(pan))
                _w16(m, z + 0x14, 1)
                m.put_u32(z + 0xc, 0)
            v = f(dt + m.f32(z + 0xc))
            m.put_f32(z + 0xc, v)
            if not _below_eq(v, 1.0):
                m.put_u32(z + 0xc, 0x3f800000)
            vol = f(m.f32(tab + 8) * m.f32(z + 0xc) * m.f32(VOL_AMB) * 0.25)
            for o in (0x10, 0x12):
                if m.i16(z + o) >= 0:
                    fx(SND_VOL, m.i16(z + o), vol)
            return
        # one-shot ambience at random intervals
        if m.i16(z + 0x14) == 0:
            if m.i16(tab + 0x12) <= 0:
                m.put_u32(z + 8, 0)
            else:
                m.put_f32(z + 8, _interval(m, tab + 0x10, tab + 0x12))
            _w16(m, z + 0x14, 1)
        tm = f(m.f32(z + 8) - dt)
        m.put_f32(z + 8, tm)
        if _below_eq(tm, 0.0):
            m.put_f32(z + 8, _interval(m, tab + 0xc, tab + 0xe))
            ch = _start(fx, SND_START, m.i16(z + 6), 0, 1)
            if ch >= 0:
                fx(SND_VOL, ch, m.f32(tab + 8))
        return
    # outside the zone
    if m.i16(z + 0x14) == 0:
        return
    if m.i16(z + 6) < 0:
        _w16(m, z + 0x14, 0)
        fx(SND_NOAMB, 0)
        return
    if m.i16(tab + 2) == 0:                              # one-shots stay armed
        return
    v = f(m.f32(z + 0xc) - dt)
    m.put_f32(z + 0xc, v)
    if _below(v, 0.0):                                   # faded out: stop both
        m.put_u32(z + 0xc, 0)
        _w16(m, z + 0x14, 0)
        for o in (0x10, 0x12):
            if m.i16(z + o) >= 0:
                fx(SND_STOP, m.i16(z + o))
                _w16(m, z + o, -1)
        return
    vol = f(m.f32(tab + 8) * v * m.f32(VOL_AMB) * 0.25)
    for o in (0x10, 0x12):
        if m.i16(z + o) >= 0:
            fx(SND_VOL, m.i16(z + o), vol)


def _point(m, p, rp, heard, fx):
    """One point sound (0x442a2f..0x442b17)."""
    first, last = m.i16(p + 0x1c), m.i16(p + 0x1e)
    if last < first:
        inside = rp >= first or rp <= last
    else:
        inside = first <= rp <= last
    if not inside:
        if m.i16(p + 0x1a) >= 0:
            fx(SND_STOP, m.i16(p + 0x1a))
            _w16(m, p + 0x1a, -1)
        return
    _w16(m, HEARD + 2 * heard[0], m.i16(p + 0x18))
    heard[0] += 1
    xyz = (m.f32(p), m.f32(p + 4), m.f32(p + 8))
    if m.i16(p + 0x1a) < 0:
        ch = _start(fx, SND_START, m.i16(p + 0x14), 1, 2)
        if ch >= 0:
            fx(SND_POS, ch, *xyz, 0.0, 0.0, 0.0)
            fx(SND_VOL, ch, f(m.f32(p + 0xc) * m.f32(VOL_AMB)))
            fx(SND_RANGE, ch, m.f32(p + 0x10))
        _w16(m, p + 0x1a, ch)
    else:
        fx(SND_POS, m.i16(p + 0x1a), *xyz, 0.0, 0.0, 0.0)
        fx(SND_VOL, m.i16(p + 0x1a), f(m.f32(p + 0xc) * m.f32(VOL_AMB)))


def _f32bits(u):
    return struct.unpack('<f', struct.pack('<I', u))[0]


def ambient_frame(m, road_point, fx=None):
    """0x442130(road_point): once a frame after the drawing (race loop 0x422cff, also
    0x4245fa, 0x424b68 and the replay 0x43f7c7); road_point = the camera car's road
    point (+0xec). Engine / squeal / wind channels of all cars, the track's zones and
    point sounds, the listener. fx(addr, *args): the sound library; only the results
    of 0x452540 / 0x452580 are used (channel or -1); fx=None = every start fails."""
    fx = fx or _no_fx
    rp = _s32(road_point)
    _w16(m, HEARD, -1)
    if m.u32(G_SOUND_ON) == 0:
        return
    view = m.i32(G_VIEW)
    vcar = (ph.CARS + ph.CAR_SIZE * view) & _W
    fx(SND_LISTENER, m.f32(CAM_POS), m.f32(CAM_POS + 4), m.f32(CAM_POS + 8), CAM_ROT,
       m.f32(vcar + 0x114), m.f32(vcar + 0x118), m.f32(vcar + 0x11c))
    if m.u32(G_NET):
        fx(NET_POS)
    if m.i16(vcar + 0x578) == 0:
        if m.i32(CH_FLAG16) >= 0:
            fx(SND_STOP, m.i32(CH_FLAG16))
            m.put_u32(CH_FLAG16, _W)
    elif m.i32(CH_FLAG16) < 0:
        m.put_u32(CH_FLAG16, _start(fx, SND_START_VOL, 0x16, 1, 0, 1.0) & _W)
    c = 0
    while c < m.i32(ph.CAR_COUNT):
        _car_engine(m, c, (ph.CARS + ph.CAR_SIZE * c) & _W, m.i32(G_VIEW), fx)
        c += 1
    heard = [0]
    i = 0
    while i < m.i32(ZONE_N):
        _zone(m, (ZONES + ZONE_SIZE * i) & _W, rp, heard, fx)
        i += 1
    i = 0
    while i < m.i32(POINT_N):
        _point(m, (POINTS + POINT_SIZE * i) & _W, rp, heard, fx)
        i += 1
    fx(SND_COMMIT)
    _w16(m, HEARD + 2 * heard[0], -1)


def car_sounds(m, loc, fx=None):
    """The race loop's block 0x4201a4..0x42041f for the camera car 0x4af498: the
    "last pit stop" call (sound 0x1e, once: local 0xac), the leader / last-place calls
    after 10 s and 30 s in that position (sounds 0x1c / 0x1d on car +0x4e4, 0x1a / 0x1b
    on +0x4e8; option bit 0x400000, race mode 0x4ab894 = 0) and the stopwatch
    0x4ab860 (time above 0.3 m/s), 0x4ab828 / 0x4ab830 (first time past 100 / 200 km/h;
    read only by the debug display). `loc`: race-function locals by esp offset (raw
    u32): reads 0xac, writes 0x14, 0x18, 0x38 (the car address) and 0xac. fx: only
    0x452540 is called; its result matters only for the 0x1e call (>= 0 sets 0xac)."""
    fx = fx or _no_fx
    car = (ph.CARS + ph.CAR_SIZE * m.i32(G_VIEW)) & _W
    loc[0x38] = car
    F = lambda o: m.f32(car + o)
    opt = lambda: m.u32(G_OPTIONS) & OPT_SOUND_FX
    if loc.get(0xac, 0) == 0 and opt() and not _below_eq(F(0x28), m.f32(G_PIT_LAST)):
        if _start(fx, SND_START_VOL, 0x1e, 0, 3, 1.0) >= 0:
            loc[0xac] = 1
    if m.u32(G_RACE_MODE) == 0 and opt():
        n = _s32(m.u32(ph.CAR_COUNT) - m.u32(G_FINISHED))
        for o, place_ok, s10, s30 in ((0x4e4, m.i32(car + 0x14) == 1, 0x1c, 0x1d),
                                      (0x4e8, n > 2 and m.i32(car + 0x14) == n, 0x1a, 0x1b)):
            if place_ok and not m.u32(car + 0xa8) & 0x61000:
                old_raw = m.u32(car + o)
                old = F(o)
                new = f(m.f32(ph.G_DT) + old)
                loc[0x14] = old_raw
                loc[0x18] = struct.unpack('<I', struct.pack('<f', new))[0]
                m.put_f32(car + o, new)
                if _below(old, 10.0) and not _below(new, 10.0):
                    fx(SND_START_VOL, s10, 0, 3, 1.0)
                if _below(old, 30.0) and not _below(F(o), 30.0):
                    fx(SND_START_VOL, s30, 0, 3, 1.0)
            else:
                m.put_u32(car + o, 0)
    v = F(0x238)
    if not _below_eq(v, 0.3):
        t = f(m.f32(ph.G_DT) + m.f32(T_RUN))
        m.put_f32(T_RUN, t)
        if not _below(F(0x238), 27.77777777778) and _equal(m.f32(T_100), 0.0):
            m.put_u32(T_100, m.u32(T_RUN))
        if not _below(F(0x238), 55.55555555556) and _equal(m.f32(T_200), 0.0):
            m.put_u32(T_200, m.u32(T_RUN))
    else:
        m.put_u32(T_RUN, 0)
