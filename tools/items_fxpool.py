# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Three small object pools of n2_arc.exe that the frame tail moves (0x421990..0x4219cc).

Pool A (spin objects), 8 x 0x38 bytes at 0x49ca90, count G_SPIN_COUNT (max 8):
    +0 i16 state (< 0 free), +2 i16 car index, +4 f32 age (s), +8 3x3 f32 orientation,
    +0x2c/+0x30/+0x34 f32 spin rates (rad/s) about the three euler axes.
    spawn_fx 0x413690, fx_frame 0x413840 (lives 2 s).
Pool B (car-relative markers), 6 x 0x14 bytes at 0x49c710, count G_MARK_COUNT (max 6):
    +0 i16 state, +2 i16 car (-1 = world position), +4/+8/+0xc f32 position (offset from
    the car's position +0xac.. when car >= 0), +0x10 f32 timer.
    spawn_mark 0x4133c0, mark_frame 0x413350 (timer += 6*dt, freed at 10).
Pool C (sound points), 32 x 0x18 bytes at 0x49c788, count G_BOOM_COUNT (max 32):
    +0 i16 state, +4 f32 timer, +8 u32 caller value, +0xc/+0x10/+0x14 f32 position.
    spawn_boom 0x4134e0 (starts sound 0xe there), boom_frame 0x413620
    (timer += 12*dt, freed at 16).
Network sends (G_NET_HOST != 0) are not modelled: they raise NotImplementedError.
"""
import physics as ph
import race as R

f = ph.f

G_SPIN_COUNT, G_SPIN, SPIN_SIZE, SPIN_MAX = 0x4a3a80, 0x49ca90, 0x38, 8
G_MARK_COUNT, G_MARK, MARK_SIZE, MARK_MAX = 0x49ca8c, 0x49c710, 0x14, 6
G_BOOM_COUNT, G_BOOM, BOOM_SIZE, BOOM_MAX = 0x49930c, 0x49c788, 0x18, 32
G_SND_PITCH = 0x4c3188          # pitch scale the boom sound doubles
G_SOLVE = 0x4a7290              # 3x4 doubles for physics.solve3 (mesh_ray)


def _free_slot(m, base, size, n):
    for i in range(n):
        if m.i16(base + size * i) < 0:
            return base + size * i
    return None


def _put_mat(m, a, mat):
    for i, v in enumerate(mat):
        m.put_f32(a + 4 * i, v)


def _rnd_unit(m, k):
    """(rand % 200 - 100) as f32 times k, rounded to f32."""
    v = f(float(R._irem(R._rand(m), 200) - 100))
    return f(v * k)


# ---------------------------------------------------------------------------
# Pool A
# ---------------------------------------------------------------------------
def spawn_fx(m, car_ptr):
    """0x413690: take the first free spin object for the car whose record is at car_ptr
    (its i16 index is copied): random spin rates -1..0.99 per axis, the start orientation
    is the rotation by those rates times a random -3..2.97. Returns 1, or 0 if full."""
    if m.i32(G_SPIN_COUNT) >= SPIN_MAX:
        return 0
    o = _free_slot(m, G_SPIN, SPIN_SIZE, SPIN_MAX)
    if o is None:
        return 0
    if m.u32(R.G_NET_HOST):
        raise NotImplementedError('spawn_fx network send (0x44c060)')
    R._w16(m, o, 0)
    m.put_u32(G_SPIN_COUNT, (m.u32(G_SPIN_COUNT) + 1) & 0xffffffff)
    R._w16(m, o + 2, m.i16(car_ptr))
    a = _rnd_unit(m, 0.01)
    b = _rnd_unit(m, 0.01)
    c = _rnd_unit(m, 0.01)
    s = _rnd_unit(m, 0.03)
    m.put_f32(o + 0x2c, a)
    m.put_f32(o + 0x30, b)
    m.put_f32(o + 0x34, c)
    m.put_f32(o + 4, 0.0)
    _put_mat(m, o + 8, ph.rot_euler(f(s * a), f(s * b), f(s * c)))
    return 1


def fx_frame(m, fx=R.no_fx):
    """0x413840: each live spin object turns by its rates times dt (orientation times the
    step rotation) and ages by dt; at age 2 s it is freed. Stops after as many live
    objects as the count said at the start."""
    left = m.u32(G_SPIN_COUNT)
    if left == 0:
        return
    dt = m.f32(R.G_DT)
    for i in range(SPIN_MAX):
        o = G_SPIN + SPIN_SIZE * i
        if m.i16(o) < 0:
            continue
        step = ph.rot_euler(f(m.f32(o + 0x2c) * dt), f(dt * m.f32(o + 0x30)), f(m.f32(o + 0x34) * dt))
        cur = [m.f32(o + 8 + 4 * k) for k in range(9)]
        _put_mat(m, o + 8, ph.mat_mul(cur, step))
        t = f(dt + m.f32(o + 4))
        m.put_f32(o + 4, t)
        if not t < 2.0:
            R._w16(m, o, -1)
            m.put_u32(G_SPIN_COUNT, (m.u32(G_SPIN_COUNT) - 1) & 0xffffffff)
        left = (left - 1) & 0xffffffff
        if left == 0:
            return


# ---------------------------------------------------------------------------
# Pool B
# ---------------------------------------------------------------------------
def spawn_mark(m, x, y, z, car, net=0):
    """0x4133c0: a marker at (x, y + 1, z) (f32 args). With car >= 0 it is stored as the
    offset from that car's position, otherwise as world position with y + 2 (the
    original subtracts -1 twice on that path). No-op when the pool is full."""
    if m.i32(G_MARK_COUNT) >= MARK_MAX:
        return
    o = _free_slot(m, G_MARK, MARK_SIZE, MARK_MAX)
    if o is None:
        return
    m.put_u32(G_MARK_COUNT, (m.u32(G_MARK_COUNT) + 1) & 0xffffffff)
    y = f(y - -1.0)
    R._w16(m, o, 0)
    if car < 0:
        m.put_f32(o + 4, x)
        m.put_f32(o + 0xc, z)
        m.put_f32(o + 8, f(y - -1.0))
    else:
        a = R._car(car)
        m.put_f32(o + 4, f(x - m.f32(a + 0xac)))
        m.put_f32(o + 8, f(y - m.f32(a + 0xb0)))
        m.put_f32(o + 0xc, f(z - m.f32(a + 0xb4)))
    R._w16(m, o + 2, car)
    m.put_f32(o + 0x10, 0.0)
    if m.u32(R.G_NET_HOST) and net:
        raise NotImplementedError('spawn_mark network send (0x44c060)')


def mark_frame(m):
    """0x413350: live markers' timers grow by 6*dt; at 10 they are freed."""
    n = m.u32(G_MARK_COUNT)
    left = n
    if left == 0:
        return
    dt = m.f32(R.G_DT)
    for i in range(MARK_MAX):
        o = G_MARK + MARK_SIZE * i
        if m.i16(o) < 0:
            continue
        t = f(m.f32(o + 0x10) - dt * -6.0)
        m.put_f32(o + 0x10, t)
        if not t < 10.0:
            R._w16(m, o, -1)
            n = (n - 1) & 0xffffffff
        left = (left - 1) & 0xffffffff
        if left == 0:
            break
    m.put_u32(G_MARK_COUNT, n)


# ---------------------------------------------------------------------------
# Pool C
# ---------------------------------------------------------------------------
def spawn_boom(m, x, y, z, size, net=0, fx=R.no_fx):
    """0x4134e0: a sound point at (x, y, z) (size at +8); starts sound 0xe there
    (volume 60, pitch twice G_SND_PITCH) and logs it for the replay. No-op when full."""
    if m.i32(G_BOOM_COUNT) >= BOOM_MAX:
        return
    o = _free_slot(m, G_BOOM, BOOM_SIZE, BOOM_MAX)
    if o is None:
        return
    m.put_u32(G_BOOM_COUNT, (m.u32(G_BOOM_COUNT) + 1) & 0xffffffff)
    R._w16(m, o, 0)
    m.put_f32(o + 0xc, x)
    m.put_f32(o + 0x10, y)
    m.put_f32(o + 0x14, z)
    m.put_f32(o + 4, 0.0)
    m.put_f32(o + 8, size)
    ch = fx('sound_start', 0xe, 0, 2)                            # 0x452580
    if ch >= 0:
        fx('sound_pos', ch, x, y, z)                             # 0x452b70
        fx('sound_volume', ch, 60.0)                             # 0x4527b0
        fx('sound_pitch', ch, f(m.f32(G_SND_PITCH) * 2.0))       # 0x452800
        fx('replay_sound', 0xe, x, y, z, 60.0, f(m.f32(G_SND_PITCH) * 2.0))  # 0x43b610
    if m.u32(R.G_NET_HOST) and net:
        raise NotImplementedError('spawn_boom network send (0x44c060)')


def boom_frame(m):
    """0x413620: live sound points' timers grow by 12*dt; at 16 they are freed."""
    n = m.u32(G_BOOM_COUNT)
    left = n
    if left == 0:
        return
    dt = m.f32(R.G_DT)
    for i in range(BOOM_MAX):
        o = G_BOOM + BOOM_SIZE * i
        if m.i16(o) < 0:
            continue
        t = f(m.f32(o + 4) - dt * -12.0)
        m.put_f32(o + 4, t)
        if not t < 16.0:
            R._w16(m, o, -1)
            n = (n - 1) & 0xffffffff
        left = (left - 1) & 0xffffffff
        if left == 0:
            break
    m.put_u32(G_BOOM_COUNT, n)


# shared by the item pools
def mesh_ray(m, a, b, out, typ, pos, mat, scale):
    """0x415c50: segment a -> b (doubles) against mesh type typ placed at pos (doubles)
    with the row-major matrix at mat and the uniform scale (double).
    The scaled, rotated, moved vertices go to the vertex buffer (pointer at
    physics.OBJ_VBUF, 48-byte records, xyz at +4). For every polygon the world normal
    goes to physics.G_HIT_N; polygons facing away, or not crossed by the segment, or
    whose edges do not enclose the ray, are skipped; a crossed polygon is split into
    fan triangles and each is solved (physics.solve3). First triangle hit: writes the
    hit point (f32) to out (a list, or the address of 3 floats) and returns 0; no hit: -1."""
    d = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
    rec = ph.MESHES + 28 * typ
    M = [m.f32(mat + 4 * k) for k in range(9)]
    vbuf = m.u32(ph.OBJ_VBUF)
    verts = m.u32(rec + 0x10)
    nv_all = m.i32(rec)
    for k in range(nv_all if nv_all > 0 else 1):        # do-while in the original
        v = verts + 36 * k
        sx = f(m.f32(v + 4) * scale)
        sy = f(m.f32(v + 8) * scale)
        sz = f(m.f32(v + 0xc) * scale)
        o = vbuf + 48 * k
        y = f((((sy * M[4]) + (sz * M[5])) + (sx * M[3])) + pos[1])
        m.put_f32(o + 8, y)
        x = f((((sz * M[2]) + (sy * M[1])) + (M[0] * sx)) + pos[0])
        z = f((((sz * M[8]) + (sx * M[6])) + (sy * M[7])) + pos[2])
        m.put_f32(o + 4, x)
        m.put_f32(o + 0xc, z)

    def vert(q, i):
        o = vbuf + 48 * m.u16(q + 0x1c + 12 * i)
        return m.f32(o + 4), m.f32(o + 8), m.f32(o + 0xc)
    polys = m.u32(rec + 0x14)
    npolys = m.i32(rec + 4)
    for pi in range(npolys if npolys > 0 else 1):        # do-while in the original
        q = polys + ph.POLY_SIZE * pi
        n10, n14, n18 = m.f32(q + 0x10), m.f32(q + 0x14), m.f32(q + 0x18)
        nx = ((n18 * M[2]) + (n14 * M[1])) + (M[0] * n10)
        ny = ((n14 * M[4]) + (n18 * M[5])) + (n10 * M[3])
        m.put_f32(ph.G_HIT_N[0], f(nx))
        m.put_f32(ph.G_HIT_N[1], f(ny))
        nz = ((n18 * M[8]) + (n10 * M[6])) + (n14 * M[7])
        m.put_f32(ph.G_HIT_N[2], f(nz))
        if ((d[1] * ny) + (d[0] * nx)) + (d[2] * nz) >= 0.0:
            continue
        nv = m.i16(q + 2)
        p = vert(q, nv - 1)
        db = (((b[0] - p[0]) * nx) + ((b[2] - p[2]) * nz)) + ((b[1] - p[1]) * ny)
        if (((a[1] - p[1]) * ny) + ((a[2] - p[2]) * nz)) + ((a[0] - p[0]) * nx) < 0.0:
            continue
        if db >= 0.0:
            continue
        # edges: the ray must pass on the inner side of every edge
        pv = [p[j] - a[j] for j in range(3)]
        ok = True
        for i in range(nv if nv > 0 else 1):
            c = vert(q, i)
            cv = [c[j] - a[j] for j in range(3)]
            cross = ((((cv[2] * pv[1]) - (cv[1] * pv[2])) * d[0]) + (((cv[0] * pv[2]) - (cv[2] * pv[0])) * d[1])) \
                + (((cv[1] * pv[0]) - (cv[0] * pv[1])) * d[2])
            if cross > 0.0:
                ok = False
                break
            pv = cv
        if not ok:
            continue
        v0 = vert(q, 0)
        ra = (a[0] - v0[0], a[1] - v0[1], a[2] - v0[2])
        for tri in range(nv - 2 if nv > 2 else 1):          # do-while in the original
            v1, v2 = vert(q, tri + 1), vert(q, tri + 2)
            for j in range(3):
                row = (v1[j] - v0[j], v2[j] - v0[j], -d[j], ra[j])
                for c4 in range(4):
                    m.put_f64(G_SOLVE + 0x20 * j + 8 * c4, row[c4])
            if ph.solve3(m) != 0:
                continue
            u, v, t = m.f64(0x4a72f8), m.f64(0x4a7300), m.f64(0x4a72f0)
            if u < 0.0 or v < 0.0 or v + u > 1.0 or t < 0.0 or not t <= 1.0:
                continue
            for j in range(3):
                if isinstance(out, list):
                    out[j] = f(t * d[j] + a[j])
                else:
                    m.put_f32(out + 4 * j, f(t * d[j] + a[j]))
            return 0
    return -1
