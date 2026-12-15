/* SPDX-License-Identifier: GPL-3.0-or-later
 * Film mode: renders a script of shots out of replays into a video, without a window. Not part of the game:
 * movie\build.cmd builds game\main.c with N2_MOVIE, which includes this file at its end (it uses main.c's own
 * functions). The script's format: movie\README.md. The picture goes to ffmpeg (on the PATH), the sound into a WAV
 * beside it; both are put together at the end. */

#define MV_KEYS 24
#define MV_SHOTS 256
#define MV_ITEMS 32

enum { MV_WORLD, MV_CAR, MV_AT };                        /* a point: fixed, on a car now, where a car is at a moment */

typedef struct {
    int kind, car;
    float when, d[3];                                    /* MV_AT: replay seconds; d: offset (car: right, up, ahead) or world point */
} mv_point;

typedef struct {
    float t, fov;                                        /* seconds into the shot; vertical degrees */
    mv_point eye, look;
} mv_key;

enum { MV_TEXT, MV_PICTURE, MV_DIM };

typedef struct {                                         /* something over the picture; places and sizes in % of the picture */
    int kind, align, title, boxed;
    char text[120], dir[24], tex[32];
    float x, y, size, rgb[3], uv[4], move[2], t0, t1, a;
} mv_item;

typedef struct {
    char replay[260];
    int black, nitems;
    mv_item item[MV_ITEMS];
    float len, from, speed, fade_in, fade_out, roll;
    int view, follow, weather, nkeys;                    /* view -1: the keys */
    mv_key key[MV_KEYS];
} mv_shot;

static struct {
    char out[260], frames[260];
    int fps, channels, nshots;
    mv_shot shot[MV_SHOTS];
    char cars[8][16];                                    /* for record: the field */
    int paint[8];
    int ncars, arms[8];                                  /* for record: the weapons of every car, 1 .. 22 as in the settings */
} g_mv;

static struct { char file[260], track[32], level[32]; float seconds; } g_mv_record;
static int mv_line;

static int mv_fail(const char *what)
{
    fprintf(stderr, "movie script, line %d: %s\n", mv_line, what);
    return 0;
}

static char *mv_word(char **s)                           /* next word; "quoted text" is one word */
{
    char *w;
    while (**s == ' ' || **s == '\t')
        (*s)++;
    if (!**s || **s == '#')
        return NULL;
    if (**s == '"') {
        w = ++*s;
        while (**s && **s != '"')
            (*s)++;
    } else {
        w = *s;
        while (**s && **s != ' ' && **s != '\t')
            (*s)++;
    }
    if (**s)
        *(*s)++ = 0;
    return w;
}

static void mv_latin1(char *t)                          /* the script may be UTF-8: the fonts know Windows-1252 */
{
    unsigned char *r = (unsigned char *)t, *w = r;
    for (; *r; r++)
        if ((r[0] == 0xc2 || r[0] == 0xc3) && (r[1] & 0xc0) == 0x80)
            *w++ = (unsigned char)((r[0] & 3) << 6 | (r[1] & 0x3f)), r++;
        else if (r[0] == 0xe2 && r[1] == 0x80 && r[2]) { /* quotes and dashes */
            static const unsigned char from[] = {0x9e, 0x9c, 0x9d, 0x98, 0x99, 0x9a, 0x93, 0x94, 0xa6}, to[] = {0x84, 0x93, 0x94, 0x91, 0x92, 0x82, 0x96, 0x97, 0x85};
            const unsigned char *k = memchr(from, r[2], sizeof from);
            *w++ = k ? to[k - from] : '?', r += 2;
        } else
            *w++ = *r;
    *w = 0;
}

static int mv_item_read(char *s, mv_item *it, int kind)
{
    char *w;
    memset(it, 0, sizeof *it);
    it->kind = kind, it->rgb[0] = it->rgb[1] = it->rgb[2] = 1, it->t1 = 1e9f, it->a = 1;
    if (kind == MV_DIM) {
        if ((w = mv_word(&s)) != NULL)
            it->a = (float)atof(w);
    } else if (kind == MV_TEXT) {                        /* text "..." x y size */
        if (!(w = mv_word(&s)))
            return 0;
        snprintf(it->text, sizeof it->text, "%s", w), mv_latin1(it->text);
        it->size = 6, it->align = 1;
        if ((w = mv_word(&s)) != NULL)
            it->x = (float)atof(w);
        if ((w = mv_word(&s)) != NULL)
            it->y = (float)atof(w);
        if ((w = mv_word(&s)) != NULL)
            it->size = (float)atof(w);
    } else {                                             /* picture Track name u0 v0 u1 v1 x y height (pixels of the picture, % of the screen) */
        int i;
        char *d = mv_word(&s), *n = mv_word(&s);
        if (!d || !n)
            return 0;
        snprintf(it->dir, sizeof it->dir, "%s", d), snprintf(it->tex, sizeof it->tex, "%s", n);
        for (i = 0; i < 4; i++)
            if ((w = mv_word(&s)) != NULL)
                it->uv[i] = (float)atof(w);
        if ((w = mv_word(&s)) != NULL)
            it->x = (float)atof(w);
        if ((w = mv_word(&s)) != NULL)
            it->y = (float)atof(w);
        if ((w = mv_word(&s)) != NULL)
            it->size = (float)atof(w);
    }
    while ((w = mv_word(&s)) != NULL)
        if (!strcmp(w, "left") || !strcmp(w, "center") || !strcmp(w, "right"))
            it->align = w[0] == 'l' ? 0 : w[0] == 'c' ? 1 : 2;
        else if (!strcmp(w, "title"))
            it->title = 1;
        else if (!strcmp(w, "box"))
            it->boxed = 1;
        else if (!strcmp(w, "color") || !strcmp(w, "move") || !strcmp(w, "show")) {
            float *to = w[0] == 'c' ? it->rgb : w[0] == 'm' ? it->move : &it->t0;
            int i, n = w[0] == 'c' ? 3 : 2;
            for (i = 0; i < n; i++)
                if ((w = mv_word(&s)) != NULL)
                    to[i] = (float)atof(w);
        } else
            return 0;
    return 1;
}

static int mv_point_read(char **s, mv_point *p)          /* car N dx dy dz | at T N dx dy dz | world x y z */
{
    char *w = mv_word(s), *n;
    int i;
    memset(p, 0, sizeof *p);
    if (!w)
        return 0;
    if (!strcmp(w, "car") || !strcmp(w, "at")) {
        p->kind = !strcmp(w, "car") ? MV_CAR : MV_AT;
        if (p->kind == MV_AT && (n = mv_word(s)) != NULL)
            p->when = (float)atof(n);
        if ((n = mv_word(s)) == NULL)
            return 0;
        p->car = atoi(n);
    } else if (strcmp(w, "world"))
        return 0;
    for (i = 0; i < 3; i++) {                            /* the offset may be left out: 0 0 0 */
        while (**s == ' ' || **s == '\t')
            (*s)++;
        if (!isdigit((uint8_t)**s) && **s != '-' && **s != '.')
            break;
        p->d[i] = (float)strtod(*s, s);
    }
    return 1;
}

static int mv_weather(const char *a)
{
    int w;
    for (w = 0; w < WEATHERS && strcmp(a, weather_name[w]); w++)
        ;
    return w < WEATHERS ? w : -1;
}

static int mv_record(char *s);

/* the whole script; before draw_init, as it sets the size and the smooth edges */
static int movie_load(const char *file, int *aa)
{
    char line[1024], replay[260] = "";
    FILE *f = fopen(file, "r");
    mv_shot *sh = NULL;
    if (!f)
        return fprintf(stderr, "cannot open %s\n", file), 0;
    g_mv.fps = 60, g_mv.channels = 2;
    snprintf(g_mv.out, sizeof g_mv.out, "film.mp4");
    g_set.display = 0;                                   /* no map, names and dials unless the script wants them */
    for (mv_line = 1; fgets(line, sizeof line, f); mv_line++) {
        char *s = line, *w;
        line[strcspn(line, "\r\n")] = 0;
        if ((w = mv_word(&s)) == NULL)
            continue;
        if (!strcmp(w, "size")) {
            if (!(w = mv_word(&s)) || sscanf(w, "%dx%d", &g_w, &g_h) != 2 || g_w < 16 || g_h < 16)
                return mv_fail("size WxH");
        } else if (!strcmp(w, "fps") && (w = mv_word(&s)) != NULL)
            g_mv.fps = max(1, atoi(w));
        else if (!strcmp(w, "aa") && (w = mv_word(&s)) != NULL) {
            *aa = atoi(w);
            g_set.aa = *aa >= 8 ? 3 : *aa >= 4 ? 2 : *aa >= 2 ? 1 : 0;
        } else if (!strcmp(w, "sound") && (w = mv_word(&s)) != NULL)
            g_mv.channels = atoi(w);
        else if (!strcmp(w, "out") && (w = mv_word(&s)) != NULL)
            snprintf(g_mv.out, sizeof g_mv.out, "%s", w);
        else if (!strcmp(w, "frames") && (w = mv_word(&s)) != NULL)
            snprintf(g_mv.frames, sizeof g_mv.frames, "%s", w);
        else if (!strcmp(w, "set")) {
            char name[40];
            int n;
            if (!(w = mv_word(&s)) || sscanf(w, "%39[^=]=%d", name, &n) != 2 || !settings_put(name, n))
                return mv_fail("set name=number");
        } else if (!strcmp(w, "arms")) {                 /* arms 7,8,9: these weapons, full, for every car of the next record */
            char *c;
            int n = 0;
            memset(g_mv.arms, 0, sizeof g_mv.arms);
            for (c = (w = mv_word(&s)) ? strtok(w, ",") : NULL; c && n < 8; c = strtok(NULL, ","))
                g_mv.arms[n++] = atoi(c);
        } else if (!strcmp(w, "record")) {
            if (!mv_record(s))
                return 0;
        } else if (!strcmp(w, "replay") && (w = mv_word(&s)) != NULL)
            snprintf(replay, sizeof replay, "%s", w);
        else if (!strcmp(w, "shot") || !strcmp(w, "black")) {
            if (g_mv.nshots == MV_SHOTS)
                return mv_fail("too many shots");
            sh = &g_mv.shot[g_mv.nshots++];
            memset(sh, 0, sizeof *sh);
            snprintf(sh->replay, sizeof sh->replay, "%s", replay);
            sh->speed = 1, sh->view = VIEW_CHASE, sh->weather = -1, sh->len = 3;
            sh->black = !strcmp(w, "black");
            if ((w = mv_word(&s)) != NULL)
                sh->len = (float)atof(w);
        } else if (!sh)
            return mv_fail("this belongs to a shot");
        else if (!strcmp(w, "from") && (w = mv_word(&s)) != NULL)
            sh->from = (float)atof(w);
        else if (!strcmp(w, "speed") && (w = mv_word(&s)) != NULL)
            sh->speed = (float)atof(w);
        else if (!strcmp(w, "follow") && (w = mv_word(&s)) != NULL)
            sh->follow = atoi(w);
        else if (!strcmp(w, "roll") && (w = mv_word(&s)) != NULL)
            sh->roll = (float)atof(w);
        else if (!strcmp(w, "weather")) {
            if (!(w = mv_word(&s)) || (sh->weather = mv_weather(w)) < 0)
                return mv_fail("weather: day, night, rain, snow, fog, evening, morning or rainynight");
        } else if (!strcmp(w, "fade")) {
            char *how = mv_word(&s), *n = mv_word(&s);
            if (!how || !n)
                return mv_fail("fade in|out seconds");
            *(strcmp(how, "in") ? &sh->fade_out : &sh->fade_in) = (float)atof(n);
        } else if (!strcmp(w, "view")) {
            static const char *names[] = {"chase", "free", "top", "tv", "ride", "show", "hood", "seat"};
            if ((w = mv_word(&s)) == NULL)
                return mv_fail("view chase|top|tv|hood|seat");
            for (sh->view = 0; sh->view < 8 && strcmp(w, names[sh->view]); sh->view++)
                ;
            if (sh->view == 8)
                return mv_fail("view chase|top|tv|hood|seat");
        } else if (!strcmp(w, "text") || !strcmp(w, "picture") || !strcmp(w, "dim")) {
            int kind = w[0] == 't' ? MV_TEXT : w[0] == 'p' ? MV_PICTURE : MV_DIM;
            if (sh->nitems == MV_ITEMS)
                return mv_fail("too many texts and pictures in the shot");
            if (!mv_item_read(s, &sh->item[sh->nitems++], kind))
                return mv_fail("text \"...\" x y size [left|center|right] [title] [box] [color r g b] [move dx dy] [show t0 t1]; "
                               "picture Track name u0 v0 u1 v1 x y height [move dx dy] [show t0 t1]; dim strength [show t0 t1]");
        } else if (!strcmp(w, "key")) {                  /* key T eye <point> look <point> [fov F] */
            mv_key *k;
            if (sh->nkeys == MV_KEYS)
                return mv_fail("too many keys");
            k = &sh->key[sh->nkeys];
            k->fov = sh->nkeys ? sh->key[sh->nkeys - 1].fov : 50;
            if (!(w = mv_word(&s)))
                return mv_fail("key T eye ... look ...");
            k->t = (float)atof(w);
            while ((w = mv_word(&s)) != NULL)
                if (!strcmp(w, "eye") && mv_point_read(&s, &k->eye))
                    ;
                else if (!strcmp(w, "look") && mv_point_read(&s, &k->look))
                    ;
                else if (!strcmp(w, "fov") && (w = mv_word(&s)) != NULL)
                    k->fov = (float)atof(w);
                else
                    return mv_fail("key T eye <point> look <point> [fov F]; a point: car N dx dy dz, at T N dx dy dz, world x y z");
            sh->nkeys++, sh->view = -1;
        } else
            return mv_fail("unknown word");
    }
    fclose(f);
    if (!g_mv.nshots)
        return fprintf(stderr, "the script has no shot\n"), 0;
    return 1;
}

/* record FILE TRACK LEVEL car,car,... SECONDS: a race of computer drivers, kept as replay; done only once */
static int mv_record(char *s)
{
    char *file = mv_word(&s), *track = mv_word(&s), *level = mv_word(&s), *cars = mv_word(&s), *len = mv_word(&s), *c;
    struct _stat64 st;
    if (!file || !track || !level || !cars || !len)
        return mv_fail("record file.n2r Track level car,car,... seconds");
    if (!_stat64(file, &st))
        return 1;
    snprintf(g_mv_record.file, sizeof g_mv_record.file, "%s", file);
    snprintf(g_mv_record.track, sizeof g_mv_record.track, "%s", track);
    snprintf(g_mv_record.level, sizeof g_mv_record.level, "%s", level);
    for (g_mv.ncars = 0, c = strtok(cars, ","); c && g_mv.ncars < 8; c = strtok(NULL, ","))
    {
        char *how = strchr(c, ':');                      /* car:N = paint N, car:o = the look of the 1998 demo, car:oN */
        g_mv.paint[g_mv.ncars] = how ? (how[1] == 'o' ? OLD_PAINT + atoi(how + 2) : atoi(how + 1)) : 0;
        if (how)
            *how = 0;
        snprintf(g_mv.cars[g_mv.ncars++], 16, "%s", c);
    }
    g_mv_record.seconds = (float)atof(len);
    return 1;
}

static void mv_field(race_options *o)                   /* start_race: the cars the script asked for */
{
    int k;
    if (!g_mv.ncars)
        return;
    o->ncars = g_mv.ncars;
    if (g_mv.arms[0]) {
        o->items = o->armed = 1;
        for (k = 0; k < RACE_CARS; k++)
            chosen_arms(o->load[k], g_mv.arms);
    }
    for (k = 0; k < g_mv.ncars; k++) {
        snprintf(o->car[k].car, sizeof o->car[k].car, "%s", g_mv.cars[k]);
        o->car[k].paint = g_mv.paint[k], o->grid[k] = k ? k : o->ncars;
    }
}

static int mv_do_record(void)
{
    int i;
    if (!g_mv_record.file[0])
        return 1;
    for (i = 0; i < g_nlevels; i++)
        if (!_stricmp(g_levels[i].level, g_mv_record.level) && !_stricmp(g_levels[i].dir, g_mv_record.track))
            g_set.track = i;
    for (i = 0; i < g_ncars; i++)
        if (!_stricmp(g_cars[i].dir, g_mv.cars[0]))
            g_set.car = i;
    g_demo = 1, g_event = 0;                             /* set hunt=3 before: a death match */
    printf("recording %s: %s %s, %d cars, %.0f s\n", g_mv_record.file, g_mv_record.track, g_mv_record.level, g_mv.ncars, g_mv_record.seconds);
    if (!start_race())
        return fprintf(stderr, "the race did not start\n"), 0;
    for (i = 0; i < g_mv_record.seconds * 10 && g_live && !g_menu; i++)
        step(0.1);
    if (!g_rep || !n2d_replay_save(g_mv_record.file, g_rep))
        return fprintf(stderr, "cannot write %s\n", g_mv_record.file), 0;
    printf("  %d frames\n", g_rep->nframes);
    leave_replay();
    g_mv.ncars = 0;
    return 1;
}

/* ---- the camera of the keys ---- */

static void mv_frame_of(int car, double frame, float pos[3], float right[3], float fwd[3])   /* heading only: no shaking with the body */
{
    n2d_pose p = pose_at(car, frame);
    float l;
    memcpy(pos, p.pos, 12);
    fwd[0] = p.rot[6], fwd[1] = 0, fwd[2] = p.rot[8];
    l = sqrtf(fwd[0] * fwd[0] + fwd[2] * fwd[2]);
    if (l < 1e-4f)
        fwd[0] = 0, fwd[2] = 1, l = 1;
    fwd[0] /= l, fwd[2] /= l;
    right[0] = fwd[2], right[1] = 0, right[2] = -fwd[0];
}

static double mv_frame_at(double t)                      /* the frame of a moment, with its fraction */
{
    double lo = frame_at(t), a = replay_time(lo), b = replay_time(lo + 1);
    if (lo + 1 >= g_rep->nframes || b <= a)
        return lo;
    return lo + fmin(fmax((t - a) / (b - a), 0), 1);
}

static void mv_where(const mv_point *p, double frame, float out[3])
{
    float pos[3], right[3], fwd[3];
    int i;
    if (p->kind == MV_WORLD || !g_rep) {
        memcpy(out, p->d, 12);
        return;
    }
    mv_frame_of(min(max(p->car, 0), g_rep->ncars - 1), p->kind == MV_AT ? mv_frame_at(p->when) : frame, pos, right, fwd);
    for (i = 0; i < 3; i++)
        out[i] = pos[i] + p->d[0] * right[i] + p->d[2] * fwd[i];
    out[1] += p->d[1];
}

static float mv_spline(float a, float b, float c, float d, float t)     /* Catmull-Rom between b and c */
{
    return 0.5f * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t * t * t);
}

static void mv_keys_camera(const mv_shot *sh, float t, double frame, draw_view *v)
{
    float e[4][3], l[4][3], eye[3], at[3], f[3], u, fov;
    int i, k = 0, n = sh->nkeys, j;
    while (k + 1 < n && sh->key[k + 1].t <= t)
        k++;
    u = k + 1 < n ? (t - sh->key[k].t) / fmaxf(sh->key[k + 1].t - sh->key[k].t, 1e-3f) : 0;
    u = fminf(fmaxf(u, 0), 1);
    for (j = 0; j < 4; j++) {
        int m = min(max(k - 1 + j, 0), n - 1);
        mv_where(&sh->key[m].eye, frame, e[j]);
        mv_where(&sh->key[m].look, frame, l[j]);
    }
    for (i = 0; i < 3; i++)
        eye[i] = mv_spline(e[0][i], e[1][i], e[2][i], e[3][i], u), at[i] = mv_spline(l[0][i], l[1][i], l[2][i], l[3][i], u);
    if (sh->key[k].eye.kind == MV_CAR && g_rep) {       /* an eye that rides along stays on the car's side of rock and ground */
        float pos[3], right[3], fwd[3];
        mv_frame_of(min(max(sh->key[k].eye.car, 0), g_rep->ncars - 1), frame, pos, right, fwd);
        keep_in(eye, pos);
    }
    fov = sh->key[k].fov + (k + 1 < n ? (sh->key[k + 1].fov - sh->key[k].fov) * (u * u * (3 - 2 * u)) : 0);
    for (i = 0; i < 3; i++)
        f[i] = at[i] - eye[i];
    memcpy(v->eye, eye, 12);
    look(v, f);
    v->tan_y = tanf(fov * 3.14159265f / 360);
}

static void mv_tilt(draw_view *v, float degrees)          /* turns the picture about the view axis */
{
    float c = cosf(degrees * 3.14159265f / 180), s = sinf(degrees * 3.14159265f / 180), r[3], u[3];
    int i;
    for (i = 0; i < 3; i++)
        r[i] = v->right[i] * c + v->up[i] * s, u[i] = v->up[i] * c - v->right[i] * s;
    memcpy(v->right, r, 12), memcpy(v->up, u, 12);
}

/* ---- writing ---- */

static FILE *mv_pipe, *mv_wav;
static long mv_samples;
static char mv_tmp_video[300], mv_tmp_sound[300];

static int mv_open(void)
{
    char cmd[1200];
    if (g_mv.frames[0]) {
        CreateDirectoryA(g_mv.frames, NULL);
        return 1;
    }
    snprintf(mv_tmp_video, sizeof mv_tmp_video, "%s.picture.mp4", g_mv.out);
    snprintf(cmd, sizeof cmd, "ffmpeg -y -loglevel error -f rawvideo -pix_fmt rgba -s %dx%d -r %d -i - -c:v libx264 -preset slow -crf 14 -pix_fmt yuv420p \"%s\"",
             g_w, g_h, g_mv.fps, mv_tmp_video);
    if ((mv_pipe = _popen(cmd, "wb")) == NULL)
        return fprintf(stderr, "ffmpeg cannot be started (is it on the PATH?)\n"), 0;
    if (g_mv.channels >= 2) {
        uint32_t head[11] = {0};
        snprintf(mv_tmp_sound, sizeof mv_tmp_sound, "%s.sound.wav", g_mv.out);
        if ((mv_wav = fopen(mv_tmp_sound, "wb")) == NULL)
            return 0;
        fwrite(head, 4, 11, mv_wav);                     /* filled in at the end */
        audio_format(g_mv.channels, 48000);
    }
    return 1;
}

static int mv_put(const uint8_t *p, int n)
{
    if (g_mv.frames[0]) {
        char name[300];
        snprintf(name, sizeof name, "%s\\%06d.tga", g_mv.frames, n);
        return write_tga(name, p, g_w, g_h);
    }
    return fwrite(p, 4, (size_t)g_w * g_h, mv_pipe) == (size_t)g_w * g_h;
}

static void mv_sound(double seconds)                     /* what is heard during one picture */
{
    static double owed;
    static float x[48000 * 8 / 10];
    int16_t y[48000 * 8 / 10];
    int part, k, c = g_mv.channels;
    if (!mv_wav)
        return;
    owed += seconds * 48000;
    part = min((int)owed, 4800);
    owed -= part;
    audio_render(x, part);
    for (k = 0; k < part * c; k++)
        y[k] = (int16_t)(fmaxf(fminf(x[k], 1), -1) * 32767);
    fwrite(y, 2, (size_t)part * c, mv_wav);
    mv_samples += part;
}

static int mv_close(void)
{
    char cmd[1200];
    int ok = 1;
    if (g_mv.frames[0])
        return 1;
    ok = _pclose(mv_pipe) == 0;
    if (mv_wav) {
        uint32_t c = (uint32_t)g_mv.channels, head[11] = {0x46464952, 0, 0x45564157, 0x20746d66, 16, 1 | c << 16, 48000, 48000 * c * 2, c * 2 | 16 << 16, 0x61746164, 0};
        head[10] = (uint32_t)(mv_samples * c * 2), head[1] = head[10] + 36;
        fseek(mv_wav, 0, SEEK_SET);
        fwrite(head, 4, 11, mv_wav);
        fclose(mv_wav);
        snprintf(cmd, sizeof cmd, "ffmpeg -y -loglevel error -i \"%s\" -i \"%s\" -c:v copy -c:a aac -b:a 320k -shortest \"%s\"", mv_tmp_video, mv_tmp_sound, g_mv.out);
        ok = ok && system(cmd) == 0;
        if (ok)
            remove(mv_tmp_video), remove(mv_tmp_sound);
    } else
        ok = ok && MoveFileExA(mv_tmp_video, g_mv.out, MOVEFILE_REPLACE_EXISTING);
    return ok;
}

static void mv_dark(uint8_t *p, float a)                 /* a = 0: black, 1: as it is */
{
    int i, n = g_w * g_h * 4, m = (int)(a * 256);
    if (m >= 256)
        return;
    for (i = 0; i < n; i++)
        p[i] = (i & 3) == 3 ? p[i] : (uint8_t)(p[i] * m >> 8);
}

static void mv_items(const mv_shot *sh, float t, float fade)       /* after draw_scene, before draw_present */
{
    float wide = menu_movie_wide(g_w, g_h), sx = wide / 100, sy = 7.2f;
    int i;
    for (i = 0; i < sh->nitems; i++) {
        const mv_item *it = &sh->item[i];
        float a = it->a * fade, x = (it->x + it->move[0] * (t - it->t0)) * sx, y = (it->y + it->move[1] * (t - it->t0)) * sy;
        if (t < it->t0 || t > it->t1)
            continue;
        a *= fminf(fminf((t - it->t0) / 0.3f, (it->t1 - t) / 0.3f), 1);
        if (it->kind == MV_DIM) {
            const float c[4] = {0, 0, 0, fminf(a, 1)};
            menu_movie_box(g_w, g_h, 0, 0, wide, 720, -1, NULL, c);
        } else if (it->kind == MV_TEXT) {
            float size = it->size * sy, black[3] = {0, 0, 0};
            if (it->boxed) {                             /* a white board, dark letters */
                float tw = menu_movie_text(g_w, g_h, -1e5f, 0, size, 0, it->title, it->text, black, 0);
                float left = x - (it->align == 1 ? tw / 2 : it->align == 2 ? tw : 0), c[4] = {0.92f, 0.92f, 0.9f, a};
                menu_movie_box(g_w, g_h, left - size * 0.3f, y - size * 0.15f, tw + size * 0.6f, size * 1.3f, -1, NULL, c);
                menu_movie_text(g_w, g_h, x, y, size, it->align, it->title, it->text, black, a);
            } else
                menu_movie_text(g_w, g_h, x, y, size, it->align, it->title, it->text, it->rgb, a);
        } else {
            int tex = texture_as(it->dir, it->tex, 0);
            float uv[4] = {it->uv[0] / 256, it->uv[1] / 256, it->uv[2] / 256, it->uv[3] / 256}, c[4] = {it->rgb[0], it->rgb[1], it->rgb[2], a};
            float h = it->size * sy, w = h * (it->uv[2] - it->uv[0]) / fmaxf(it->uv[3] - it->uv[1], 1);
            if (tex >= 0)
                menu_movie_box(g_w, g_h, x - w / 2, y, w, h, tex, uv, c);
        }
    }
}

static int mv_cmp_float(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return (x > y) - (x < y); }

static float mv_height(int car, int f)                   /* above the ground under the car */
{
    n2d_pose p = pose_at(car, f);
    int faces[512], n = near_floor(p.pos, 30, faces, 512);
    float h = ground_y(faces, n, p.pos[0], p.pos[1] + 12, p.pos[2], -1e9f);
    return h > -1e8f ? p.pos[1] - h : 0;
}

static void mv_scan(void)                                /* N2_MOVIE_SCAN: when the replay has jumps and shots */
{
    static const char *names[SHOTS] = {"oil", "nails", "tracer", "rocket", "mine", "grenade", "explosion", "lightning", "beam"};
    float rest[16], more = atof(getenv("N2_MOVIE_SCAN")) > 1 ? (float)atof(getenv("N2_MOVIE_SCAN")) : 10;
    int f, c, k, was[16][SHOTS] = {0}, air[16] = {0};
    float top[16] = {0};
    for (c = 0; c < g_rep->ncars && c < 16; c++) {       /* resting height: the most common one, roughly the lowest tenth */
        float h[64] = {0};
        int m = 0;
        for (f = 60; f < g_rep->nframes && m < 64; f += max(g_rep->nframes / 64, 1))
            h[m++] = mv_height(c, f);
        qsort(h, m, sizeof *h, mv_cmp_float);
        rest[c] = m ? h[m / 4] : 0;
    }
    for (f = 0; f < g_rep->nframes; f++) {
        int now[16][SHOTS] = {0};
        for (c = 0; c < g_rep->ncars && c < 16; c++) {
            float h = mv_height(c, f) - rest[c];
            if (h > more)
                air[c]++, top[c] = fmaxf(top[c], h);
            else {
                if (air[c] >= 12)                        /* a fifth of a second and more */
                    printf("%7.2f s  car %d jumped: %.2f s in the air, %.1f m high\n", replay_time(f - air[c]), c, air[c] / (double)rate(), top[c] / 10);
                air[c] = 0, top[c] = 0;
            }
        }
        if (g_rep->shot_at && f + 1 < g_rep->nframes)
            for (k = g_rep->shot_at[f]; k < g_rep->shot_at[f + 1]; k++) {
                const n2d_shot *s = &g_rep->shot[k];
                if (s->car >= 0 && s->car < 16 && s->kind >= 0 && s->kind < SHOTS)
                    now[s->car][s->kind] = 1;
            }
        for (c = 0; c < 16; c++)
            for (k = 0; k < SHOTS; k++) {
                if (now[c][k] && !was[c][k])
                    printf("%7.2f s  car %d: %s\n", replay_time(f), c, names[k]);
                was[c][k] = now[c][k];
            }
    }
}

static int movie_run(draw_view *view)
{
    uint8_t *p = malloc((size_t)g_w * g_h * 4);
    char now[260] = "";
    int s, k, n = 0, weather = g_set.weather;
    double dt = 1.0 / g_mv.fps, all = 0;
    if (getenv("N2_MOVIE_LIST")) {                       /* the names the script can use */
        for (s = 0; s < g_ncars; s++)
            printf("car %-8s class %d  %s, %d paints%s%s\n", g_cars[s].dir, g_cars[s].klass, g_cars[s].title, g_cars[s].paints,
                   g_cars[s].old_paints ? "; with :o the 1998 demo's " : "", g_cars[s].old_paints ? g_cars[s].old_title : "");
        for (s = 0; s < g_nlevels; s++)
            printf("track %s %s  %s\n", g_levels[s].dir, g_levels[s].level, g_levels[s].title);
        return 0;
    }
    if (!p || !mv_do_record())
        return 1;
    if (getenv("N2_MOVIE_SCAN")) {
        if (!g_mv.shot[0].replay[0] || !open_replay(g_mv.shot[0].replay))
            return 1;
        mv_scan();
        return 0;
    }
    if (!mv_open())
        return 1;
    for (s = 0; s < g_mv.nshots; s++)
        all += g_mv.shot[s].len;
    printf("%d shots, %.1f s, %dx%d at %d pictures a second\n", g_mv.nshots, all, g_w, g_h, g_mv.fps);
    g_menu = 0;
    for (s = 0; s < g_mv.nshots; s++) {
        const mv_shot *sh = &g_mv.shot[s];
        int frames = (int)(sh->len * g_mv.fps + 0.5);
        if (sh->replay[0] && _stricmp(now, sh->replay)) {
            if (!open_replay(sh->replay))
                return fprintf(stderr, "shot %d: cannot open %s\n", s + 1, sh->replay), 1;
            snprintf(now, sizeof now, "%s", sh->replay), weather = g_set.weather;
        }
        g_set.weather = sh->weather >= 0 ? sh->weather : weather;
        g_play = 1, g_menu = g_pause = 0, g_live = 0;
        g_follow = g_rep ? min(max(sh->follow, 0), g_rep->ncars - 1) : 0;
        g_view = sh->view >= 0 ? sh->view : VIEW_FREE;
        g_since = 0;                                     /* a cut: no blur from the shot before */
        for (k = 0; k < frames; k++) {
            float t = (float)(k * dt), a = 1;
            if (sh->fade_in > 0)
                a = fminf(a, t / sh->fade_in);
            if (sh->fade_out > 0)
                a = fminf(a, (sh->len - t) / sh->fade_out);
            a = fmaxf(a, 0);
            if (!g_rep)
                memset(p, 0, (size_t)g_w * g_h * 4);
            else {
                double frame;
                step(dt * sh->speed);
                frame = g_frame = mv_frame_at(sh->from + t * sh->speed);
                view->since = k ? (float)dt : 0, g_since = 0;
                if (sh->view >= 0)
                    camera(view, frame);
                else
                    mv_keys_camera(sh, t, frame, view);
                if (sh->roll)
                    mv_tilt(view, sh->roll);
                race_ears(view->eye, view->right, view->up, view->fwd);
                shadows(view, frame);
                surroundings(view, frame);
                draw_scene(view, frame);
                if (sh->black) {
                    const float c[4] = {0, 0, 0, 1};
                    menu_movie_box(g_w, g_h, 0, 0, menu_movie_wide(g_w, g_h), 720, -1, NULL, c);
                }
                mv_items(sh, t, 1);
                draw_present(0);
                draw_read(p, g_w, g_h);
            }
            mv_dark(p, a);
            if (!mv_put(p, n++))
                return fprintf(stderr, "writing the pictures failed\n"), 1;
            mv_sound(dt);
            if (n % g_mv.fps == 0)
                printf("\r%.0f / %.0f s", n * dt, all), fflush(stdout);
        }
    }
    printf("\n");
    free(p);
    k = mv_close();
    printf(k ? "wrote %s\n" : "putting %s together failed\n", g_mv.frames[0] ? g_mv.frames : g_mv.out);
    draw_quit();
    return !k;
}
