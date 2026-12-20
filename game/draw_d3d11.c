/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * Direct3D 11 drawing: multisampled scene at a free render scale, then scaled to the window. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include "draw.h"
#include "log.h"
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DYN_MAX 12288
#define REL(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

struct draw_mesh { ID3D11Buffer *vb; draw_part *part; int nparts; };
struct draw_field { ID3D11Buffer *b; ID3D11ShaderResourceView *srv; };

typedef struct {
    float viewproj[16], world[16];
    float sun[4];                /* xyz, scale */
    float eye[4];                /* xyz, ambient */
    float fog[4];                /* rgb, density */
    float flags[4];              /* x: textured, y: sky, z: reflection picture set, w: night */
    float tint[4];               /* xyz, number of lamps */
    float sky[4];
    struct { float pos[4], right[4], up[4], fwd[4]; } lamp[DRAW_LAMPS];
    float sunmap[DRAW_SUNS][16], beam[DRAW_BEAMS][16];
    float cast[4];               /* x: strength of the sun's shadows (0 = none), y: size of a map, z: lamps with a map, w: size of theirs */
    float roof[16];
    float rain[4];               /* x: wetness, y: size of the roof map (0 = none), z: time */
    float star[4];               /* place of the sun on the screen, 0 .. 1, half size of the looked at square */
    float depth[4];              /* distance = y / (depth - x); half the picture's width, height at distance 1 */
    float look[4];               /* x: light beyond white, y: the surroundings are there, z: their smallest picture, w: the air is drawn */
    float ray[3][4];             /* right, up, ahead */
    float air[4];                /* light of the sun and of the lamps in the air, haze */
    float haze[4];               /* rgb, number of flashes */
    float flash[2 * DRAW_FLASHES][4];    /* place, 1 / reach squared; rgb */
    float wind[4];               /* time, strength, fine surfaces on, how far grass is seen */
    float from[4];               /* x: the first tuft (SV_VertexID starts at 0 whatever Draw is told) */
    float before[16];            /* viewproj of the picture before, without its shift */
    float unshifted[16];         /* this one's viewproj without the shift */
    float world_before[16];      /* of the mesh in the picture before */
    float calm[4];               /* xy: shift of this picture (-1 .. 1 units); z: motion -> blur; w: keyed pictures keep their leaves far away */
    float calm2[4];              /* x: start again (nothing before), y: longest smear (part of the picture height) */
    float grime[4];              /* cars: x mud (0 .. 1), y wet, z the car's radius */
    float grime_col[4];
    float heat[4];               /* shimmer: x over the far ground, y time, z hot places, w width / height */
    float heatz[4];              /* depth of the main picture, as `depth` */
    float heatcam[4];            /* the height part (world y) of the eye's right, up, ahead; w: relief out of the pictures */
    float hot[2 * DRAW_HOT][4];  /* per place: on the picture x, y (0 .. 1), size (part of the height), depth; strength */
    float cine[4];               /* film look: x sharp distance, y how much blur, z vignette */
    float cine_tint[4];
    float eyes[4];               /* the eye: x, y how far it follows into the dark / the light this picture, z: start again, w: light of the open air (0 = off) */
    float vol[4];                /* light in the room: x how much more where the air is mostly in shade (0 = as before), y seen from the side, z density */
} cbuf;

static ID3D11Device *dev;
static ID3D11DeviceContext *ctx;
static IDXGISwapChain *swap;
typedef struct {
    int w, h;                    /* 0 = not there */
    ID3D11Texture2D *scene, *resolved, *depth;
    ID3D11RenderTargetView *rtv;
    ID3D11DepthStencilView *dsv, *dsv_look;             /* dsv_look: while shaders read the depth */
    ID3D11ShaderResourceView *srv, *mips, *depth_srv;    /* srv: full size only */
} target;
static target face[6], whole, mirror, *into = &whole;             /* the scene; the picture for the rear-view mirror */
static ID3D11Texture2D *out_tex;
static ID3D11RenderTargetView *out_rtv;
static ID3D11ShaderResourceView **tex_srv;
static ID3D11VertexShader *vs, *blit_vs, *ui_vs;
static ID3D11PixelShader *ps, *holes_ps, *blit_ps, *shadow_ps, *glow_ps, *ui_ps;
static ID3D11InputLayout *layout;
static ID3D11Buffer *cb, *dyn;
static ID3D11SamplerState *aniso, *linear_clamp;
static ID3D11RasterizerState *rs_cull, *rs_both;
static ID3D11DepthStencilState *ds_on, *ds_off, *ds_test;
static ID3D11BlendState *a2c, *darken, *cover, *mix, *unseen;
static float fade = 1;
static int grain_tex = -1;
static float eye_open, eye_since; static int eye_ok, eye_at;           /* adapting to the dark */
static float eye_was[3];
static ID3D11PixelShader *eye_ps, *heat_ps, *heat_ms_ps, *cine_ps, *cine_ms_ps;
static float cine_set[8];
static int want_heat, nhot;
static draw_view heat_view;                              /* the eye of the main picture */
static float heat_far, heat_time;
static ID3D11VertexShader *grass_vs;
static int env_tex = -1, ntex, captex, win_w, win_h, ren_w, ren_h, samples;
static float scale = 1.0f;
/* modern light */
enum { GLOWS = 6 };
typedef struct { ID3D11Texture2D *tex; ID3D11ShaderResourceView *srv; ID3D11RenderTargetView *rtv; int w, h; } layer;
static int want_shadows, want_corners, want_glow, casting, sun_ready, beams_ready;
static int roof_ready;
static ID3D11Texture2D *sun_tex, *beam_tex, *roof_tex;
static ID3D11ShaderResourceView *sun_srv, *beam_srv, *roof_srv;
static ID3D11DepthStencilView *sun_dsv[DRAW_SUNS], *beam_dsv[DRAW_BEAMS], *roof_dsv[1];
static ID3D11VertexShader *lens_vs, *lens_ms_vs;
static ID3D11PixelShader *wet_ps, *wet_ms_ps, *lens_ps, *glow_ms_ps;
static ID3D11SamplerState *compare;
static ID3D11RasterizerState *rs_cast;
static ID3D11DepthStencilState *ds_cast;
static ID3D11BlendState *plus;
static ID3D11PixelShader *cast_ps, *corner_ps, *corner_ms_ps, *corner_put_ps, *bright_ps, *down_ps, *up_ps, *air_ps, *air_ms_ps, *air_put_ps, *air_put_ms_ps, *room_x_ps, *room_y_ps, *room_x_ms_ps, *room_y_ms_ps;
static layer corner, airs, airs2, glows[GLOWS];
static int want_hdr, want_gloss, around_size, around_ready;
static ID3D11Texture2D *around_tex, *around_depth;
static ID3D11ShaderResourceView *around_srv;
#define SCENE_FORMAT (want_hdr ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM)
/* motion blur and calm edges (draw_motion) */
#define MOVES 512
typedef struct { const draw_mesh *m; float now[12], then[12]; } moving;
static moving move_now[MOVES], move_then[MOVES];
static int want_blur, want_calm, nmove_now, nmove_then, recording, then_ok, history_ok, history_at, shift_n;
static float then_viewproj[16], then_eye[3], then_fwd[3];
static layer eyelevel[2], moves, obj, tiles, history[2], blurred, sharpened, heated, filmed;
static ID3D11Texture2D *obj_depth;
static ID3D11DepthStencilView *obj_dsv;
static int obj_w, obj_h;
static ID3D11VertexShader *move_vs;
static ID3D11BlendState *mark_state;
static const draw_vertex *rain_v;                       /* this picture's rain, marked for the calm edges */
static int rain_n;
static ID3D11PixelShader *mark_ps, *move_ps, *motion_ps, *motion_ms_ps, *calm_ps, *tile_ps, *blur_ps, *sharpen_ps;
static uint8_t *tex_holes;            /* per texture: has transparent texels */
static cbuf cbv;
static char err[512];

const char *draw_error(void) { return err; }

static int fail(const char *what, HRESULT hr)
{
    snprintf(err, sizeof err, "%s failed (0x%08lx)", what, (unsigned long)hr);
    return 0;
}

static const char hlsl[] =
    "cbuffer C : register(b0) { row_major float4x4 viewproj; row_major float4x4 world;\n"
    "  float4 sun; float4 eye; float4 fog; float4 flags; float4 tint; float4 sky; float4 lamp[32];\n"
    "  row_major float4x4 sunmap[4]; row_major float4x4 beam[4]; float4 cast;\n"
    "  row_major float4x4 roofmap; float4 rain; float4 star; float4 depth; float4 look; float4 ray[3]; float4 air; float4 haze; float4 flash[16]; float4 wind; float4 from;\n"
    "  row_major float4x4 before; row_major float4x4 unshifted; row_major float4x4 world_before; float4 calm; float4 calm2; float4 grime; float4 grime_col; float4 heat; float4 heatz; float4 heatcam; float4 hot[16]; float4 cine; float4 cine_tint; float4 eyes; float4 vol; };\n"
    "Texture2D<float> eye_level : register(t12);\n"
    "Texture2D tex : register(t0); Texture2D env : register(t1); SamplerState smp : register(s0);\n"
    "Texture2DArray<float> sunmaps : register(t2); Texture2DArray<float> beams : register(t3); Texture2DArray<float> roofs : register(t5); SamplerComparisonState cmp : register(s1);\n"
    "TextureCube<float3> around_car : register(t6); Texture2D grain : register(t7);\n"
    "struct TUFT { float3 pos; float size; float3 n; float turn; float3 col; float light; float4 m; }; StructuredBuffer<TUFT> tufts : register(t8);\n"
    "struct VI { float3 pos : P; float3 n : N; float2 uv : T; float3 col : C; float4 m : M; float s : S; };\n"
    "struct VO { float4 pos : SV_Position; float2 uv : T; float3 col : C; float4 m : M; centroid float3 w : W; centroid float3 n : N; float s : S; };\n"
    /* wind from one side, in gusts that run over the land; `high` units above the foot */
    "float2 sway(float3 foot, float high, float much, float phase) { float t = wind.x, run = dot(foot.xz, float2(0.0031, 0.0019));\n"
    "  float gust = 0.55 + 0.45 * sin(t * 0.7 - run * 2.3), s = 0.5 + 0.35 * sin(t * 1.9 - run * 5 + phase) + 0.25 * sin(t * 4.3 + phase * 2.7);\n"
    "  return float2(0.85, 0.53) * (s * gust * wind.y * much * 0.035 * high * saturate(0.3 + high / 90)); }\n"
    "VO vs(VI i) { VO o;\n"
    "  if (i.m.w > 3.5 && i.m.w < 4.5) { float3 foot = i.pos; float2 f = normalize(i.pos.xz - eye.xz + float2(0, 0.001));\n"
    "    i.pos += float3(f.y * i.n.x + f.x * i.n.z, i.n.y, f.y * i.n.z - f.x * i.n.x); if (wind.y > 0 && flags.x > 0.5) i.pos.xz += sway(foot, max(i.n.y, 0), i.col.x, i.col.y); i.n = 0; }\n"
    "  float4 w = mul(float4(i.pos, 1), world); o.w = w.xyz; o.m = i.m; o.s = i.s;\n"
    "  o.pos = mul(w, viewproj); o.uv = i.uv; o.col = i.col; o.n = mul(i.n, (float3x3)world);\n"
    "  if (flags.y > 0.5) o.pos.z = 0;\n"
    "  return o; }\n"
    /* two crossed pictures; far away they get smaller until nothing is left */
    "VO gvs(uint id : SV_VertexID) { VO o; TUFT t = tufts[id / 12 + (uint)from.x]; uint k = id % 12; float2 c = float2(k % 6 == 1 || k % 6 == 2 || k % 6 == 4 ? 1 : 0, k % 6 == 0 || k % 6 == 1 || k % 6 == 3 ? 0 : 1);\n"
    "  if (k % 6 == 3) c = float2(0, 0); if (k % 6 == 4) c = float2(1, 1); if (k % 6 == 5) c = float2(0, 1);\n"
    "  float far = distance(t.pos, eye.xyz), size = t.size * saturate((wind.w - far) / (0.4 * wind.w)), a = t.turn + (k > 5 ? 1.5708 : 0);\n"
    "  float3 p = t.pos + float3(cos(a), 0, sin(a)) * ((c.x - 0.5) * 1.5 * size) + float3(0, (c.y * 1.1 - 0.1) * size, 0);\n"
    "  if (wind.y > 0) p.xz += sway(t.pos, c.y * size, 5, t.turn) + float2(0.85, 0.53) * c.y * size * 0.08;\n"
    "  o.w = p; o.n = t.n; o.s = 0; o.m = float4(t.m.x, t.m.y, t.light, t.m.z); o.col = t.col * lerp(0.9, 1.12, c.y);\n"
    "  o.uv = float2((t.m.w + 0.02 + 0.96 * c.x) / 4, 1 - c.y * 0.98); o.pos = mul(float4(p, 1), viewproj); return o; }\n"
    /* light and shine as n2_arc 0x41902d..0x4193be and 0x4198b4, but per pixel; the original turns the
     * reflected ray by the camera twice, here the reflection stays fixed to the world */
    /* headlights as the vertex light of 0x417dc0: a cone that starts 100 behind the car and ends 600 in front of
     * it; here for every car, per pixel, and fading out evenly behind the lamps (the original jumps there) */
    /* shadow maps: 16 filtered looks around the place */
    "float soft(Texture2DArray<float> t, float3 q, int k, float step) { float sum = 0;\n"
    "  for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++)\n"
    "    sum += t.SampleCmpLevelZero(cmp, float3(q.xy + (float2(x, y) - 1.5) * step, k), q.z);\n"
    "  return sum / 16; }\n"
    "float open_sky(float3 p) { if (rain.y <= 0) return 1;\n"
    "  float3 q = mul(float4(p + float3(0, 5, 0), 1), roofmap).xyz; if (max(abs(q.x), abs(q.y)) > 0.98) return 1;\n"
    "  q.xy = q.xy * float2(0.5, -0.5) + 0.5; return soft(roofs, q, 0, 3 / rain.y); }\n"
    /* the place is lifted off its surface by what the looks around it can reach, or lit ground would shade itself */
    "float sunlight(float3 p, float3 n) { if (cast.x <= 0) return 1;\n"
    "  float slope = sqrt(saturate(1 - dot(n, sun.xyz) * dot(n, sun.xyz)));\n"
    "  for (int k = 0; k < 4; k++) { float texel = 2 / length(float3(sunmap[k]._m00, sunmap[k]._m10, sunmap[k]._m20)) / cast.y;\n"
    "    float3 q = mul(float4(p + n * (1.2 * texel + 2.2 * slope * max(0.9 * texel, 0.35)), 1), sunmap[k]).xyz; float far = max(abs(q.x), abs(q.y));\n"
    "    if (far < 0.98) { q.xy = q.xy * float2(0.5, -0.5) + 0.5;\n"
    "      float s = soft(sunmaps, q, k, max(0.9 / cast.y, 0.35 / texel / cast.y));\n"
    "      return lerp(1, s, cast.x * (k == 3 ? saturate((0.98 - far) * 10) : 1)); } }\n"
    "  return 1; }\n"
    "float sunpoint(float3 p) { if (cast.x <= 0) return 1;\n"
    "  for (int k = 0; k < 4; k++) { float3 q = mul(float4(p, 1), sunmap[k]).xyz;\n"
    "    if (max(abs(q.x), abs(q.y)) < 0.98) return sunmaps.SampleCmpLevelZero(cmp, float3(q.xy * float2(0.5, -0.5) + 0.5, k), q.z - 0.0002); }\n"
    "  return 1; }\n"
    "float beampoint(float3 p, int k) { if (k >= (int)cast.z) return 1; float4 q = mul(float4(p, 1), beam[k]); if (q.w < 6) return 1; q.xyz /= q.w;\n"
    "  if (max(abs(q.x), abs(q.y)) > 0.99) return 1; return beams.SampleCmpLevelZero(cmp, float3(q.xy * float2(0.5, -0.5) + 0.5, k), q.z); }\n"
    "float beamlight(float3 p, int k) { if (k >= (int)cast.z) return 1;\n"
    "  float4 q = mul(float4(p, 1), beam[k]); if (q.w < 6) return 1; q.xyz /= q.w;\n"
    "  if (max(abs(q.x), abs(q.y)) > 0.99) return 1;\n"
    "  return soft(beams, float3(q.xy * float2(0.5, -0.5) + 0.5, q.z - 6 / (q.w * q.w)), k, 1.2 / cast.w); }\n"
    "float lamps(float3 p) { float sum = 0;\n"
    "  for (int k = 0; k < (int)tint.w; k++) { float3 d = p - lamp[4 * k].xyz;\n"
    "    float z = dot(d, lamp[4 * k + 3].xyz), x = abs(dot(d, lamp[4 * k + 1].xyz)), y = abs(dot(d, lamp[4 * k + 2].xyz));\n"
    "    if (z > -100 && z < 600) sum += beamlight(p, k) * max(1 - x / (z + 100), 0) * max(1 - 2 * y / (z + 100), 0) * (z < 0 ? 2 + z / 50 : 2 - z / 300); }\n"
    "  return sum; }\n"
    /* explosions, weapons, brake lights */
    "float3 flashes(float3 p, float3 n) { float3 sum = 0;\n"
    "  for (int k = 0; k < (int)haze.w; k++) { float3 d = flash[2 * k].xyz - p; float q = dot(d, d), f = saturate(1 - q * flash[2 * k].w);\n"
    "    if (f > 0) sum += flash[2 * k + 1].rgb * f * f * (0.25 + 0.75 * saturate(dot(n, d) / sqrt(q + 1))); }\n"
    "  return sum; }\n"
    "float clear_air(float3 p) { float f = 1 - saturate((distance(p, eye.xyz) - 15) * fog.w); return f * f * f; }\n"
    "float4 shade(VO i, bool holes) { float4 c = float4(i.col, 1);\n"
    "  if (flags.x > 0.5) c = tex.Sample(smp, i.uv);\n"
    "  if (holes) { if (calm.w > 0.5) c.a = saturate(c.a * (1 + 0.25 * clamp(tex.CalculateLevelOfDetail(smp, i.uv), 0, 6)));\n"
    "    c.a = saturate((c.a - 0.5) / max(fwidth(c.a), 0.0001) + 0.5); clip(c.a - 0.02); }\n"
    "  if (flags.y > 0.5) { c.rgb = lerp(fog.rgb, c.rgb * sky.rgb, clear_air(eye.xyz + normalize(i.w - eye.xyz) * 3000));\n"
    "    if (look.x > 0.5 && flags.w < 0.5) { float m = saturate((max(c.r, max(c.g, c.b)) - 0.6) * 2.5); c.rgb *= 1 + 0.5 * m * m; } return c; }\n"
    "  if (flags.x > 1.5) c.rgb *= i.col * 1.35;\n"
    /* mud from the ground, low on the car and in spots; rain makes paint darker and the coat brighter */
    "  float mud = 0; if (grime.x + grime.y > 0 && i.s > -0.5 && !(flags.x < 0.5 && i.s > 1.5)) {\n"
    "    float3 lp = float3(dot(i.w - world[3].xyz, world[0].xyz), dot(i.w - world[3].xyz, world[1].xyz), dot(i.w - world[3].xyz, world[2].xyz)) / grime.z;\n"
    "    float3 q = lp * 7, f = frac(q); q = floor(q); f = f * f * (3 - 2 * f);\n"
    "    float4 h = frac(sin(dot(q, float3(1, 57, 113)) + float4(0, 57, 113, 170)) * 43758.5);\n"
    "    float4 h2 = frac(sin(dot(q, float3(1, 57, 113)) + 1 + float4(0, 57, 113, 170)) * 43758.5);\n"
    "    float spots = lerp(lerp(lerp(h.x, h2.x, f.x), lerp(h.y, h2.y, f.x), f.y), lerp(lerp(h.z, h2.z, f.x), lerp(h.w, h2.w, f.x), f.y), f.z);\n"
    "    float low = saturate(0.45 - lp.y * 1.2 + 0.25 * abs(lp.z));\n"
    "    mud = saturate(grime.x * (low * 1.6 + 0.15) * (0.55 + 0.9 * spots) - 0.12) * 0.85;\n"
    "    c.rgb = lerp(c.rgb * (1 - 0.18 * grime.y), grime_col.rgb * (1 - 0.35 * grime.y), mud); }\n"
    "  float l2 = dot(i.n, i.n); float3 n = l2 > 0 ? i.n / sqrt(l2) : i.n, add = 0;\n"
    "  float s = dot(n, sun.xyz), L, dim = flags.w > 0.5 ? 0.1 : 1, sk = sun.w * dim;\n"
    /* in a shadow the sky still gives light: the part `fill` of the stored light, from above more than from below */
    "  float sh = sunlight(i.m.w > 3.5 ? i.w + sun.xyz * (i.m.w > 4.5 ? 8 : 45) : i.w, n), fill = (1 - sh) * 0.3 * (0.75 + 0.25 * n.y) * dim, lit = sk * sh;\n"
    "  if (i.m.w < 0.5) L = (s < 0 ? -0.3 * s * sk : s * lit) + eye.w + (s < 0 ? 0 : fill);\n"
    /* the stored light already holds the shadows of the big things (0.15 there): never darken those again */
    "  else if (i.m.w < 1.5) L = dim * lerp(min(i.m.z, max(0.4 * i.m.z, 0.4)), i.m.z, sh);\n"
    "  else if (i.m.w < 2.5) L = saturate(s) * i.m.z * lit + eye.w + fill * i.m.z * saturate(s * 4);\n"
    /* people: the shadow counts once, be it stored or cast, and their dark clothes stay visible in it */
    "  else if (i.m.w > 4.5) L = dim * (0.35 + 0.7 * min(i.m.z, lerp(0.4, 1, sh))) * (0.9 + 0.2 * s);\n"
    "  else if (i.m.w > 3.5) L = (i.m.z * sun.w + eye.w) * 0.71 * dim * lerp(0.45, 1, sh);\n"
    "  else L = (s < 0 ? -0.1 * s * sk : s * lit + fill * saturate(s * 4)) * i.m.z + eye.w;\n"
    /* the fine surface: grains and cracks nearby, broad spots against the repeating pictures; the slope only counts in the light */
    "  if (wind.z > 0.5 && i.s < -0.5 && (!holes || i.s < -2.5)) { bool road = i.s < -1.5 && i.s > -2.5, rock = i.s < -2.5; float3 an = abs(n);\n"
    "    float2 at = an.y > 0.6 ? i.w.xz : an.x > an.z ? i.w.zy : i.w.xy, size = road ? float2(22, 130) : rock ? float2(150, 38) : float2(46, 170);\n"
    "    float3 g = grain.Sample(smp, at / size.x).xyz * 2 - 1, h = grain.Sample(smp, at.yx / size.y + 0.37).xyz * 2 - 1, far = grain.Sample(smp, at / 1900).xyz * 2 - 1;\n"
    "    float2 side = an.y > 0.6 ? sun.xz : an.x > an.z ? sun.zy : sun.xy; float k = road ? 0.15 : rock ? 0.26 : 0.22;\n"
    "    float bump = dot(g.xy + (rock ? h.xy : 0), side) * (road ? 0.22 : rock ? 0.42 : 0.28) * sh * (flags.w > 0.5 ? 0 : 1);\n"
    "    c.rgb *= max(1 + k * g.z + k * 0.6 * h.z + (road ? 0.10 : 0.16) * far.z - bump, 0.25); }\n"
    /* relief out of the picture: its brightness taken as height, the slope tilts the light of the sun (rock, walls, road) */
    "  if (heatcam.w > 0 && flags.x > 0.5 && i.s < 0.5 && i.m.w < 3.5 && flags.w < 0.5) { float2 ts; tex.GetDimensions(ts.x, ts.y);\n"
    "    float lod = max(tex.CalculateLevelOfDetail(smp, i.uv), 0); float2 st = exp2(lod) / ts; const float3 Y = float3(0.3, 0.59, 0.11);\n"
    "    float2 g = float2(dot(tex.SampleLevel(smp, i.uv + float2(st.x, 0), lod).rgb - tex.SampleLevel(smp, i.uv - float2(st.x, 0), lod).rgb, Y),\n"
    "                      dot(tex.SampleLevel(smp, i.uv + float2(0, st.y), lod).rgb - tex.SampleLevel(smp, i.uv - float2(0, st.y), lod).rgb, Y));\n"
    "    float3 p1 = ddx(i.w), p2 = ddy(i.w); float2 u1 = ddx(i.uv), u2 = ddy(i.uv); float3 a = cross(p2, n), b = cross(n, p1);\n"
    "    float3 T = a * u1.x + b * u2.x, B = a * u1.y + b * u2.y; float m = rsqrt(max(max(dot(T, T), dot(B, B)), 1e-12));\n"
    "    float3 nb = normalize(n - (g.x * T + g.y * B) * m * heatcam.w * 3 / (1 + lod * 0.5));\n"
    "    L *= max(1 + 1.5 * (dot(nb, sun.xyz) - dot(n, sun.xyz)) * sh * sun.w, 0.3); }\n"
    "  L += lamps(i.w);\n"
    "  float3 e = normalize(i.w - eye.xyz), r = reflect(e, n), coat = 0; float bend = max(length(ddx(r)), length(ddy(r))); bool lacquer = look.y > 0.5 && i.s > 0.5 && i.s < 2.5 && mud < 0.7;\n"
    "  if (i.s > 0.5 && i.s < 2.5 && flags.w < 0.5 && fog.w == 0) { float h = max(dot(r, sun.xyz), 0);\n"
    "    L = min(0.4 * L + 0.6 * (h * h * sun.w * i.m.z * sh + 0.5 * eye.w), 1); add = pow(max(h - 0.75, 0) * 4, 3) * sh * sh; }\n"
    /* beyond white: what the sun or several lamps light fully */
    "  float most = look.x > 0.5 && L > 1 ? min(1 + (L - 1) * (flags.w > 0.5 ? 0.3 : 0.6), flags.w > 0.5 ? 1.3 : 1.8) : 1;\n"
    "  L = i.s > 2.5 && flags.w > 0.5 ? (look.x > 0.5 ? 1.7 : 1) : clamp(i.m.x * clamp(L, 0, most) + i.m.y, 0, most);\n"
    /* clear coat: mirrors the surroundings, the more the flatter one looks at it; under it the paint's metal shows them blurred
     * in its own colour. The sun is a small bright spot with a soft ring. Untextured shining faces are windows. Squares, because
     * light adds up that way and not as the picture's values do: so dark paint mirrors more visibly than bright paint */
    "  if (lacquer) { bool window = flags.x < 0.5 && i.s > 1.5, paint = i.s > 1.5 && !window; float f0 = window ? 0.09 : paint ? 0.05 : 0.02;\n"
    "    float front = -dot(e, n), F = min(f0 + (1 - f0) * pow(1 - saturate(front), 5), 0.6) * (paint || window ? 1 : 0.4) * saturate(1 + 5 * front);\n"
    /* round edges show the whole world in a few pixels: smaller pictures there, or they would glitter */
    "    float fine = log2(max(bend, 0.0001) * exp2(look.z - 1)); coat = around_car.SampleLevel(smp, r, max(fine, window ? 0 : paint ? 0.5 : 2.5)); coat *= coat * F * (1 - mud) * (1 + 0.8 * grime.y);\n"
    "    if (paint) { float3 d = around_car.SampleLevel(smp, normalize(r + n), look.z - 3); c.rgb = c.rgb * 0.85 + c.rgb * d * 0.45 / max(L, 0.2); }\n"
    "    if (flags.w < 0.5 && fog.w == 0) { float h = max(dot(r, sun.xyz), 0); coat += (pow(h, 900) * 40 * saturate(1 - bend * 2) + pow(h, 60) * (paint ? 0.35 : 0.08)) * sh * sh * tint.rgb * tint.rgb; }\n"
    "  }\n"
    "  else if (i.s > 1.5 && i.s < 2.5 && flags.z > 0.5) { float k = 0.5 * sqrt(max(2 - 2 * r.y, 0));\n"
    "    add += env.Sample(smp, 0.5 - k * r.xz).rgb * (0.025 + 0.15 * L); }\n"
    "  c.rgb = (c.rgb * (L + flashes(i.w, n)) + add) * tint.rgb; if (lacquer) c.rgb = sqrt(c.rgb * c.rgb + coat);\n"
    "  c.rgb = look.x > 0.5 ? clamp(c.rgb, 0, 12) : min(saturate(c.rgb), lacquer ? 1 : tint.rgb);\n"
    "  if (fog.w > 0) c.rgb = lerp(fog.rgb, c.rgb, clear_air(i.w));\n"
    "  return c; }\n"
    /* faces without holes get their own shader: only then can the card skip hidden pixels */
    "[earlydepthstencil] float4 ps(VO i) : SV_Target { return float4(shade(i, false).rgb, 1); }\n"
    "float4 hps(VO i) : SV_Target { return shade(i, true); }\n"
    "float4 sps(VO i) : SV_Target { return float4(tex.Sample(smp, i.uv).aaa * i.m.y, 1); }\n"
    "VO uvs(VI i) { VO o = (VO)0; o.pos = float4(i.pos.xy, 0, 1); o.uv = i.uv; o.col = i.col; o.m = i.m; return o; }\n"
    "float4 ups(VO i) : SV_Target { float4 t = flags.x > 0.5 ? tex.Sample(smp, i.uv) : 1; float a = t.a * i.m.x;\n"
    "  return float4(saturate(t.rgb * i.col) * a, a); }\n"
    "struct BO { float4 pos : SV_Position; float2 uv : T; };\n"
    "BO bvs(uint id : SV_VertexID) { BO o; o.uv = float2((id << 1) & 2, id & 2);\n"
    "  o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
    "Texture2D glow : register(t1);\n"
    /* light beyond white: up to 0.82 nothing changes, above it nears 1 ever slower, half of it colour by colour (very bright = whiter) */
    "float3 curve(float3 c) { return c < 0.82 ? c : 0.82 + 0.18 * (1 - exp((0.82 - c) / 0.18 * 0.8)); }\n"
    "float opened() { return eyes.w > 0 ? clamp(eyes.w / exp(eye_level.Load(int3(0, 0, 0))), 1, 3) : 1; }\n"
    /* with an open eye what is bright (the open air through the openings) goes far beyond white and dazzles */
    "float3 seen(float3 c) { float e = opened(); return c * e * (1 + (e - 1) * 1.5 * smoothstep(0.3, 0.75, dot(c, float3(0.25, 0.5, 0.25)))); }\n"
    "float4 bps(BO i) : SV_Target { float e = opened(); float3 c = seen(tex.SampleLevel(smp, i.uv, 0).rgb) + glow.Sample(smp, i.uv).rgb * 0.5 * e * e;\n"
    "  if (look.x > 0.5) { float m = max(c.r, max(c.g, c.b)); c = lerp(c * curve(m).x / max(m, 0.001), curve(c), 0.5); }\n"
    "  return float4(saturate(c), 1); }\n"
    "void cps(VO i) { clip((flags.x > 0.5 ? tex.Sample(smp, i.uv).a : 1) - 0.5); }\n"
    /* dark corners: how much of the space above a point is taken (12 looks on a spiral), at half size, with the distance beside it */
    "#ifdef MS\n Texture2DMS<float> zbuf : register(t4);\n#else\n Texture2D<float> zbuf : register(t4);\n#endif\n"
    "float3 place(int2 p, int2 size) { p = clamp(p, 0, size - 1);\n"
    "#ifdef MS\n float d = zbuf.Load(p, 0);\n#else\n float d = zbuf.Load(int3(p, 0));\n#endif\n"
    "float z = d <= 0 ? 60000 : depth.y / (d - depth.x); float2 c = (p + 0.5) / size * float2(2, -2) + float2(-1, 1); return float3(c * depth.zw * z, z); }\n"
    /* hot air: the picture is moved a little, by waves that rise; over the far ground only where the look grazes it */
    "float hzlin(int2 p, int2 size) { p = clamp(p, 0, size - 1);\n"
    "#ifdef MS\n float d = zbuf.Load(p, 0);\n#else\n float d = zbuf.Load(int3(p, 0));\n#endif\n"
    "  return d <= 0 ? 60000 : heatz.y / (d - heatz.x); }\n"
    "float4 hzps(BO i) : SV_Target { int2 size;\n"
    "#ifdef MS\n int count; zbuf.GetDimensions(size.x, size.y, count);\n#else\n zbuf.GetDimensions(size.x, size.y);\n#endif\n"
    "  float z = hzlin(int2(i.pos.xy), size), t = heat.y; float2 c = i.uv * float2(2, -2) + float2(-1, 1), q = i.pos.xy / size.y, off = 0;\n"
    "  float3 dv = normalize(float3(c * heatz.zw, 1)); float dy = dot(dv, heatcam.xyz);\n"
    "  float far = heat.x * saturate((z - 400) / 2500) * saturate(1 - abs(dy) * 14) * (z > 59000 ? 0.5 : 1);\n"
    "  if (far > 0.001) off += far * float2(0.3 * sin(q.x * 150 + t * 4 + q.y * 70), sin(q.y * 240 - t * 8 + 2 * sin(q.x * 37 + t * 1.3)));\n"
    "  for (int k = 0; k < (int)heat.z; k++) { float4 h = hot[2 * k]; float s = hot[2 * k + 1].x; float2 d = (i.uv - h.xy) / h.z; d.x *= heat.w;\n"
    "    d.y += 0.6; d.y *= d.y < 0 ? 0.55 : 1.6; float w = s * exp(-dot(d, d) * 2.5) * (z > h.w * 0.9 ? 1 : 0);\n"
    "    if (w > 0.002) off += w * float2(0.5 * sin(q.x * 330 + t * 11), sin(q.y * 420 + t * 23 + sin(q.x * 90) * 2)) * 2; }\n"
    "  return tex.SampleLevel(smp, i.uv + off * float2(1.5 / size.x, 1.5 / size.y), 0); }\n"
    /* film look: sharp at the followed car, before and behind it blurred as by a lens (each look counts as far as its own
     * blur reaches here, so sharp things keep their edges), then a colour and darker corners */
    "float cine_blur(float z, float h) { return min(cine.y * h * 0.011 * abs(1 - cine.x / z), h * 0.016); }\n"
    "float4 cnps(BO i) : SV_Target { int2 size;\n"
    "#ifdef MS\n int count; zbuf.GetDimensions(size.x, size.y, count);\n#else\n zbuf.GetDimensions(size.x, size.y);\n#endif\n"
    "  float z = hzlin(int2(i.pos.xy), size), r = cine_blur(z, size.y); float3 sum = tex.SampleLevel(smp, i.uv, 0).rgb; float all = 1;\n"
    "  if (cine.y > 0 && r > 0.6) { float turn = frac(52.9829189 * frac(dot(floor(i.pos.xy), float2(0.06711056, 0.00583715)))) * 6.2832;\n"
    "    for (int k = 0; k < 24; k++) { float a = turn + k * 2.39996, d = sqrt((k + 0.5) / 24) * r; float2 o = float2(cos(a), sin(a)) * d;\n"
    "      float zs = hzlin(int2(i.pos.xy + o), size), rs = cine_blur(zs, size.y), w = saturate((zs < z ? rs : min(rs, r)) - d + 1);\n"
    "      sum += tex.SampleLevel(smp, i.uv + o / size, 0).rgb * w; all += w; } }\n"
    "  float3 c = sum / all * cine_tint.rgb; float2 v = (i.uv - 0.5) * float2(size.x / (float)size.y, 1); c *= 1 - cine.z * pow(saturate(length(v) * 1.1), 2.2);\n"
    "  return float4(c, 1); }\n"
    "float2 aps(BO i) : SV_Target { int2 size;\n"
    "#ifdef MS\n int count; zbuf.GetDimensions(size.x, size.y, count);\n#else\n zbuf.GetDimensions(size.x, size.y);\n#endif\n"
    "  int2 at = int2(i.pos.xy) * 2; float3 p = place(at, size); if (p.z > 1500) return float2(1, p.z);\n"
    "  float3 l = p - place(at - int2(1, 0), size), r = place(at + int2(1, 0), size) - p, u = p - place(at - int2(0, 1), size), d = place(at + int2(0, 1), size) - p;\n"
    "  float3 n = normalize(cross(abs(l.z) < abs(r.z) ? l : r, abs(u.z) < abs(d.z) ? u : d)); if (dot(n, p) > 0) n = -n;\n"
    "  const float R = 14; float reach = min(R / (p.z * depth.w) * 0.5 * size.y, size.y * 0.12), sum = 0; if (reach < 2) return float2(1, p.z);\n"
    "  float turn = frac(52.9829189 * frac(dot(floor(i.pos.xy), float2(0.06711056, 0.00583715)))) * 6.2832;\n"
    "  for (int k = 0; k < 12; k++) { float a = turn + k * 2.4, far = (k + 0.5) / 12 * reach; float3 v = place(at + int2(float2(cos(a), sin(a)) * far), size) - p;\n"
    "    float q = dot(v, v), f = max(R * R - q, 0); sum += f * f * f * max((dot(v, n) - 0.25 - 0.003 * p.z) / (q + 0.5), 0); }\n"
    "  return float2(max(1 - sum * 5 / (pow(R, 6) * 12) * 2.2, 0.25), p.z); }\n"
    "float4 pps(BO i) : SV_Target { int2 at = int2(i.pos.xy) / 2, size; tex.GetDimensions(size.x, size.y); float z = tex.Load(int3(min(at, size - 1), 0)).y, sum = 0, all = 0;\n"
    "  for (int y = -2; y < 2; y++) for (int x = -2; x < 2; x++) { float2 s = tex.Load(int3(clamp(at + int2(x, y), 0, size - 1), 0)).xy;\n"
    "    float w = abs(s.y - z) < 0.02 * z + 1 ? 1 : 0.001; sum += s.x * w, all += w; }\n"
    "  return float4((1 - lerp(1, sum / all, saturate(2 - z / 700))).xxx, 1); }\n"
    /* glow: what is nearly white, halved several times, and added up again on the way back */
    "float3 around(float2 uv, float r) { float2 s; tex.GetDimensions(s.x, s.y); s = r / s; return (tex.Sample(smp, uv + s * float2(-1, -1)).rgb\n"
    "  + tex.Sample(smp, uv + s * float2(1, -1)).rgb + tex.Sample(smp, uv + s * float2(-1, 1)).rgb + tex.Sample(smp, uv + s).rgb) / 4; }\n"
    "float4 gbps(BO i) : SV_Target { float3 c = min(seen(around(i.uv, 0.5)), 5); float m = max(c.r, max(c.g, c.b)); return float4(c * saturate(look.x > 0.5 ? (m - 0.9) * 2.5 : (m - 0.8) * 5) * 0.6, 1); }\n"
    "float4 eps(BO i) : SV_Target { float s = 0; for (int y = 0; y < 8; y++) for (int x = 0; x < 12; x++) {\n"
    "    float3 c = tex.SampleLevel(smp, float2(0.05 + 0.9 * (x + 0.5) / 12, 0.03 + 0.94 * (y + 0.5) / 8), 2).rgb; s += log(clamp(dot(c, float3(0.25, 0.5, 0.25)), 0.002, 4)); }\n"
    "  float now = s / 96, was = glow.Load(int3(0, 0, 0)).r; return eyes.z > 0.5 ? now : was + (now - was) * (now < was ? eyes.x : eyes.y); }\n"
    "float4 gdps(BO i) : SV_Target { return float4(around(i.uv, 1), 1); }\n"
    "float4 gups(BO i) : SV_Target { return float4((around(i.uv, 1) + tex.Sample(smp, i.uv).rgb) * 0.3, 1); }\n"
    /* wet road: follows the mirrored ray through the depth picture and takes what it meets from the picture (smaller copies of
     * it where the ground is rough); deeper puddles by two noises, rings of drops near the eye */
    "float hash(float2 p) { p = frac(p * float2(0.1031, 0.1030)); p += dot(p, p.yx + 33.33); return frac((p.x + p.y) * p.x * 7.31 + p.y); }\n"
    "float noise(float2 p) { float2 c = floor(p), f = p - c; f = f * f * (3 - 2 * f);\n"
    "  return lerp(lerp(hash(c), hash(c + float2(1, 0)), f.x), lerp(hash(c + float2(0, 1)), hash(c + 1), f.x), f.y); }\n"
    "float2 rings(float2 p, float size, float seed) { float2 c = floor(p / size), at = 0.3 + 0.4 * float2(hash(c + seed), hash(c + seed + 7)), d = (p / size - c - at) * size;\n"
    "  float l = length(d), life = frac(rain.z * 1.4 + hash(c + seed + 3)), far = l - life * size * 0.3;\n"
    "  return d / max(l, 0.01) * sin(far * 5) * saturate(1 - abs(far)) * (1 - life); }\n"
    "float seen(float2 uv) { int2 size;\n"
    "#ifdef MS\n int count; zbuf.GetDimensions(size.x, size.y, count);\n#else\n zbuf.GetDimensions(size.x, size.y);\n#endif\n"
    "  return place(int2(uv * size), size).z; }\n"
    "[earlydepthstencil] float4 wps(VO i) : SV_Target { float3 n = normalize(i.n), e = i.w - eye.xyz; float far = length(e); e /= far;\n"
    "  float flat = smoothstep(0.80, 0.97, n.y), paved = i.s < -1.5 && i.s > -2.5 ? 1 : 0, wet = rain.x * open_sky(i.w) * smoothstep(0.3, 0.7, n.y); if (wet < 0.01) return 0;\n"
    "  float puddle = paved * flat * smoothstep(0.50, 0.62, 0.65 * noise(i.w.xz / 70) + 0.35 * noise(i.w.xz / 19 + 40));\n"
    "  float2 bend = (rings(i.w.xz, 7, 0) + rings(i.w.xz + 3.5, 9, 50)) * 0.16 * saturate(1.3 - far / 150) * (0.3 + 0.7 * puddle);\n"
    "  bend += (float2(noise(i.w.xz / 2.3), noise(i.w.zx / 2.3 + 90)) - 0.5) * 0.05 * (1 - puddle) * saturate(2 - far / 200);\n"
    "  n = normalize(n + float3(bend.x, 0, bend.y)); float3 r = reflect(e, n); r.y = max(r.y, 0.01); r = normalize(r);\n"
    "  float look = saturate(-dot(e, n)), F = 0.07 + 0.93 * pow(1 - look, 3.2), k = wet * (paved ? lerp(0.62, 1, puddle) : 0.15) * F;\n"
    "  float rough = 1 - 0.8 * puddle, t = 2.5 + 2 * frac(52.9829189 * frac(dot(floor(i.pos.xy), float2(0.06711056, 0.00583715)))), before = 0, hit = 0; float2 uv = 0;\n"
    "  for (int j = 0; j < 30; j++) { float4 c = mul(float4(i.w + r * t, 1), viewproj); if (c.w < 2) break; uv = c.xy / c.w * float2(0.5, -0.5) + 0.5;\n"
    "    if (any(uv < 0) || any(uv > 1)) break; float gap = c.w - seen(uv);\n"
    "    if (gap > 0 && gap < (t - before) * 1.5 + 4) { float a = before, b = t;\n"
    "      for (int m = 0; m < 5; m++) { float h = (a + b) / 2; c = mul(float4(i.w + r * h, 1), viewproj); float2 u = c.xy / c.w * float2(0.5, -0.5) + 0.5;\n"
    "        if (c.w > seen(u)) b = h, uv = u; else a = h; }\n"
    "      t = b; hit = 1; break; }\n"
    "    before = t; t *= 1.28; }\n"
    "  if (hit < 0.5) { float4 c = mul(float4(r, 0), viewproj); uv = c.w > 0.01 ? c.xy / c.w * float2(0.5, -0.5) + 0.5 : float2(0.5, 0.02); t = 600; }\n"
    "  uv = clamp(uv, 0.01, 0.99); float lod = min(rough * log2(1 + t * 0.12), 5); float3 sum = 0;\n"
    "  for (int y = -2; y <= 2; y++) sum += tex.SampleLevel(smp, clamp(uv + float2(0, y * rough * 0.012 * saturate(t / 100)), 0.005, 0.995), lod).rgb;\n"
    "  float air = clear_air(i.w), dark = lerp(1, paved ? lerp(0.74, 0.62, puddle) : 0.86, wet);\n"
    "  return float4(sum / 5 * k * air, (1 - (1 - k) * dark) * air); }\n"
    /* smoke (2) fades out towards what it touches */
    "float4 gps(VO i) : SV_Target { float4 t = flags.x > 0.5 ? tex.Sample(smp, i.uv) : 1; float k = clear_air(i.w);\n"
    "  if (i.m.z > 1.5) { i.m.x *= saturate((place(int2(i.pos.xy), 1 << 20).z - i.pos.w) / 9);\n"
    /* a puff is round: the sun lights one side, shines through when it is behind, and shadows fall on it; at night the headlights */
    "    if (look.w > 0.5) { float2 u = float2(i.uv.x / 0.1836, (i.uv.y - 0.5) / 0.1836) * 2 - 1; float3 e = normalize(i.w - eye.xyz);\n"
    "      float3 n = normalize(normalize(ddx(i.w)) * u.x - normalize(ddy(i.w)) * -u.y - e * 0.9);\n"
    "      float3 all = flags.w > 0.5 ? i.col / 0.12 : i.col; float sh = flags.w > 0.5 ? 0 : sunpoint(i.w + n * 4);\n"
    "      if (flags.w < 0.5) i.col *= 0.62 + sh * (0.42 * saturate(dot(n, sun.xyz) * 0.6 + 0.4) + 0.55 * pow(saturate(dot(e, sun.xyz)), 5));\n"
    "      i.col += all * (flags.w > 0.5 ? 0.30 * lamps(i.w) : 0) + all * flashes(i.w, n) * 0.8; } }\n"
    "  else if (i.m.z > 0.5) { i.m.x *= saturate(4 * open_sky(i.w - float3(0, 14, 0)) - 3); clip(i.m.x - 0.004); }\n"
    "  if (i.m.y > 0.5) return float4(t.rgb * t.a * i.col * (i.m.x * k), 0);\n"
    "  return float4(lerp(fog.rgb, i.col * tint.rgb, k), 1) * (t.a * i.m.x); }\n"
    /* the air, at half size: follows each look through the shadow maps of sun and lamps and adds up what is lit; 24 steps, longer
     * ones far away, the first of them shifted by a 4 x 4 pattern that the way back to full size evens out again */
    /* light in the room (setting volumetric): 40 looks into the sun's shadow maps along the way, each pixel shifted on its own (blurred
     * afterwards). Lit air counts as before; lit air with shade before and behind it on the way (within four looks) counts up to
     * vol.x times more and is also seen from the side: beams through windows, between trees, out of tunnels */
    "float3 room(float3 way, float far, float z, int2 cell) { float end = min(far, 2200), before = 0, lit[40], w[40];\n"
    "  float shift = frac(52.9829189 * frac(dot(float2(cell), float2(0.06711056, 0.00583715))));\n"
    "  for (int k = 0; k < 40; k++) { float a = (k + shift) / 40, t = end * a * a, next = end * (k + 1) * (k + 1) / 1600; w[k] = (next - before) * exp(-t / 1500); before = next;\n"
    "    lit[k] = sunpoint(eye.xyz + way * t); }\n"
    "  float S = 0, B = 0;\n"
    "  for (int j = 0; j < 40; j++) { float around = 0; for (int m = 1; m <= 4; m++) around += lit[max(j - m, 0)] + lit[min(j + m, 39)];\n"
    "    S += lit[j] * w[j]; B += lit[j] * w[j] * saturate(1 - around / 8 * 1.15) * exp(-j * j / 900.0); }\n"
    "  float c = dot(way, sun.xyz), ahead = saturate(c), toward = 0.10 + 0.35 * pow(ahead, 3) + 0.9 * pow(ahead, 24), side = 0.7975 / pow(1.2025 - 0.9 * c, 1.5);\n"
    "  return (toward * S + (toward + vol.y * side) * (vol.x - 1) * B) / 900 * air.x * vol.z * (z > 59000 ? 0.4 : 1) * tint.rgb; }\n"
    "float4 vps(BO i) : SV_Target { int2 size;\n"
    "#ifdef MS\n int count; zbuf.GetDimensions(size.x, size.y, count);\n#else\n zbuf.GetDimensions(size.x, size.y);\n#endif\n"
    "  int2 cell = int2(i.pos.xy), at = cell * 2; float z = place(at, size).z; float2 c = (at + 0.5) / size * float2(2, -2) + float2(-1, 1);\n"
    "  float3 way = ray[0].xyz * c.x * depth.z + ray[1].xyz * c.y * depth.w + ray[2].xyz; float l = length(way), far = z * l; way /= l;\n"
    "  static const float shift[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};\n"
    "  float s = (shift[(cell.x & 3) + 4 * (cell.y & 3)] + 0.5) / 16, end = min(far, flags.w > 0.5 ? 900 : 2200), before = 0; float3 light = 0;\n"
    "  float ahead = saturate(dot(way, sun.xyz)), toward = (0.10 + 0.35 * pow(ahead, 3) + 0.9 * pow(ahead, 24)) * (z > 59000 ? 0.4 : 1);\n"
    "  if (air.x + air.y + haze.w > 0) for (int k = 0; k < 24; k++) { float a = (k + s) / 24, t = end * a * a, next = end * (k + 1) * (k + 1) / 576, part = next - before; before = next;\n"
    "    float3 p = eye.xyz + way * t; float thin = exp(-t / 1500);\n"
    "    if (air.x > 0 && vol.x <= 0) light += sunpoint(p) * air.x * toward * thin * part / 900 * tint.rgb;\n"
    "    if (air.y > 0) for (int j = 0; j < (int)tint.w; j++) { float3 d = p - lamp[4 * j].xyz; float f = dot(d, lamp[4 * j + 3].xyz) - 12;\n"
    "      if (f > 0 && f < 500) { float x = dot(d, lamp[4 * j + 1].xyz) / (9 + 0.34 * f), y = (dot(d, lamp[4 * j + 2].xyz) - 2) / (3 + 0.13 * f);\n"
    "        light += exp(-2.5 * (x * x + y * y)) * beampoint(p, j) * air.y * (1 - f / 500) / (1 + f / 70) * part / 60 * float3(1, 0.97, 0.88); } }\n"
    "    for (int m = 0; m < (int)haze.w; m++) { float3 d = flash[2 * m].xyz - p; float f = saturate(1 - dot(d, d) * flash[2 * m].w * 1.7); light += flash[2 * m + 1].rgb * flash[2 * m + 1].w * f * f * f * part / 900; } }\n"
    "  if (air.x > 0 && vol.x > 0) light += room(way, far, z, cell);\n"
    "  float mist = z > 59000 ? 0 : 1 - exp(-max(far - 250, 0) * air.z);\n"
    "  return float4(light * (1 - mist) + haze.rgb * mist, mist); }\n"
    "float4 qps(BO i) : SV_Target { int2 cell = int2(i.pos.xy) / 2, size, full; tex.GetDimensions(size.x, size.y);\n"
    "#ifdef MS\n int count; zbuf.GetDimensions(full.x, full.y, count);\n#else\n zbuf.GetDimensions(full.x, full.y);\n#endif\n"
    "  float z = place(int2(i.pos.xy), full).z, all = 0; float4 sum = 0;\n"
    "  for (int y = -2; y < 2; y++) for (int x = -2; x < 2; x++) { int2 p = clamp(cell + int2(x, y), 0, size - 1);\n"
    "    float w = abs(place(p * 2, full).z - z) < 0.06 * z + 3 ? 1 : 0.002; sum += tex.Load(int3(p, 0)) * w, all += w; }\n"
    "  return sum / all; }\n"
    /* light in the room: blurred at half size along x, then y, not across edges of the depth */
    "float4 vblur(int2 at, int2 dir) { int2 size, full; tex.GetDimensions(size.x, size.y);\n"
    "#ifdef MS\n int count; zbuf.GetDimensions(full.x, full.y, count);\n#else\n zbuf.GetDimensions(full.x, full.y);\n#endif\n"
    "  float z = place(at * 2, full).z, all = 0; float4 sum = 0;\n"
    "  for (int k = -7; k <= 7; k++) { int2 p = clamp(at + dir * k, 0, size - 1);\n"
    "    float w = exp(-k * k / 20.0) * (abs(place(p * 2, full).z - z) < 0.06 * z + 3 ? 1 : 0.002); sum += tex.Load(int3(p, 0)) * w, all += w; }\n"
    "  return sum / all; }\n"
    "float4 vxps(BO i) : SV_Target { return vblur(int2(i.pos.xy), int2(1, 0)); }\n"
    "float4 vyps(BO i) : SV_Target { return vblur(int2(i.pos.xy), int2(0, 1)); }\n"
    /* reflections in the lens: as strong as the sun is uncovered (the original reads the picture back for that, 0x411e60) */
    "VO fvs(VI i) { VO o = (VO)0; o.pos = float4(i.pos.xy, 0, 1); o.uv = i.uv; o.col = i.col; float open = 0;\n"
    "  for (int y = 0; y < 6; y++) for (int x = 0; x < 6; x++) open += seen(star.xy + (float2(x, y) / 2.5 - 1) * star.zw) > 59000;\n"
    "  o.m = float4(i.m.x * open / 36, 1, 0, 0); return o; }\n"
    "float4 fps(VO i) : SV_Target { float4 t = tex.Sample(smp, i.uv); return float4(t.rgb * t.a * i.col * i.m.x, 0); }\n"
    /* motion: what moves itself (cars, wheels) draws its way since the picture before and its distance; the rest moved with the eye */
    "struct MO { float4 pos : SV_Position; float4 a : A; float4 b : B; };\n"
    "MO mvs(VI i) { MO o; o.pos = mul(mul(float4(i.pos, 1), world), unshifted); o.a = o.pos; o.b = mul(mul(float4(i.pos, 1), world_before), before); return o; }\n"
    "float4 mops(MO i) : SV_Target { float2 t = i.b.w > 0.01 ? i.b.xy / i.b.w : i.a.xy / i.a.w; return float4((i.a.xy / i.a.w - t) * float2(0.5, -0.5), i.a.w, 0); }\n"
    /* what is new in every picture (rain): marked in the 4th channel, where it is not hidden */
    "float4 rps(VO i) : SV_Target { int2 p = int2(i.pos.xy);\n"
    "#ifdef MS\n float d = zbuf.Load(p, 0);\n#else\n float d = zbuf.Load(int3(p, 0));\n#endif\n"
    "  if (i.pos.z < d) discard; float4 g = gps(i); return float4(0, 0, 0, saturate(max(g.r, max(g.g, g.b)) * 5)); }\n"
    "Texture2D<float4> moves : register(t9); Texture2D hist : register(t10); Texture2D<float4> tiles : register(t11);\n"
    /* per pixel: way on the screen since the picture before (0 .. 1 units of the picture) and distance */
    "float4 xps(BO i) : SV_Target { int2 p = int2(i.pos.xy), size;\n"
    "#ifdef MS\n int count; zbuf.GetDimensions(size.x, size.y, count); float d = zbuf.Load(p, 0);\n#else\n zbuf.GetDimensions(size.x, size.y); float d = zbuf.Load(int3(p, 0));\n#endif\n"
    "  float2 c = (p + 0.5) / size * float2(2, -2) + float2(-1, 1) - calm.xy; float z = d <= 0 ? 60000 : depth.y / (d - depth.x);\n"
    "  float3 way = ray[0].xyz * c.x * depth.z + ray[1].xyz * c.y * depth.w + ray[2].xyz;\n"
    "  float4 b = d <= 0 ? mul(float4(way, 0), before) : mul(float4(eye.xyz + way * z, 1), before);\n"
    "  float2 mo = b.w > 0.01 ? (c - b.xy / b.w) * float2(0.5, -0.5) : 0; float4 o = tex.Load(int3(p, 0));\n"
    "  if (o.z > 0 && abs(o.z - z) < 0.03 * z + 0.5) mo = o.xy;\n"
    "  return float4(mo, z, o.w); }\n"
    /* calm edges: this picture mixed with the ones before, followed along their way; what the before holds is kept within what
     * this picture shows around the pixel (no trails). Mixed in a squeezed light, so that single bright points do not flicker */
    "float3 ycc(float3 c) { return float3(dot(c, float3(0.25, 0.5, 0.25)), dot(c, float3(0.5, 0, -0.5)), dot(c, float3(-0.25, 0.5, -0.25))); }\n"
    "float3 rgb(float3 y) { return float3(y.x + y.y - y.z, y.x + y.z, y.x - y.y - y.z); }\n"
    "float3 squeeze(float3 c) { return c / (1 + max(c.r, max(c.g, c.b))); }\n"
    "float3 unsqueeze(float3 c) { return c / max(1 - max(c.r, max(c.g, c.b)), 0.001); }\n"
    "float3 cubic(float2 uv, float2 size) { float2 p = uv * size, c = floor(p - 0.5) + 0.5, f = p - c;\n"
    "  float2 w0 = f * (-0.5 + f * (1 - 0.5 * f)), w1 = 1 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);\n"
    "  float2 w12 = w1 + w2, t0 = (c - 1) / size, t3 = (c + 2) / size, t12 = (c + w2 / w12) / size;\n"
    "  float3 s = hist.SampleLevel(smp, float2(t12.x, t0.y), 0).rgb * (w12.x * w0.y) + hist.SampleLevel(smp, float2(t0.x, t12.y), 0).rgb * (w0.x * w12.y)\n"
    "    + hist.SampleLevel(smp, t12, 0).rgb * (w12.x * w12.y) + hist.SampleLevel(smp, float2(t3.x, t12.y), 0).rgb * (w3.x * w12.y) + hist.SampleLevel(smp, float2(t12.x, t3.y), 0).rgb * (w12.x * w3.y);\n"
    "  return max(s / (w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y), 0); }\n"
    "float4 tps(BO i) : SV_Target { int2 p = int2(i.pos.xy), size; tex.GetDimensions(size.x, size.y);\n"
    "  float3 m1 = 0, m2 = 0, mid = 0; float near = 1e9; float2 mo = 0;\n"
    "  for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) { int2 q = clamp(p + int2(x, y), 0, size - 1);\n"
    "    float3 c = ycc(squeeze(tex.Load(int3(q, 0)).rgb)); m1 += c; m2 += c * c; if (x == 0 && y == 0) mid = c;\n"
    "    float4 v = moves.Load(int3(q, 0)); if (v.z < near) near = v.z, mo = v.xy; }\n"
    "  float2 back = (p + 0.5) / size - mo; if (calm2.x > 0.5 || any(back < 0) || any(back > 1)) return float4(unsqueeze(rgb(mid)), 1);\n"
    "  m1 /= 9; float3 sd = sqrt(max(m2 / 9 - m1 * m1, 0)), h = ycc(squeeze(cubic(back, size))), d = h - m1, u = abs(d) / (sd + 0.0002);\n"
    "  float k = max(u.x, max(u.y, u.z)); if (k > 1) h = m1 + d / k;\n"
    "  float a = max(clamp(0.1 + 0.03 * length(mo * size), 0.1, 0.5), moves.Load(int3(p, 0)).w);\n"
    "  return float4(unsqueeze(rgb(lerp(h, mid, a))), 1); }\n"
    /* following the pictures before softens what moves: sharpened again for the eye only, more where the contrast is low
     * (after AMD's contrast adaptive sharpening) */
    "float3 near_px(int2 p, int2 size) { return squeeze(tex.Load(int3(clamp(p, 0, size - 1), 0)).rgb); }\n"
    "float4 shps(BO i) : SV_Target { int2 p = int2(i.pos.xy), size; tex.GetDimensions(size.x, size.y);\n"
    "  float3 c = near_px(p, size), n = near_px(p + int2(0, -1), size), s = near_px(p + int2(0, 1), size), w = near_px(p + int2(-1, 0), size), e = near_px(p + int2(1, 0), size);\n"
    "  float3 lo = min(c, min(min(n, s), min(w, e))), hi = max(c, max(max(n, s), max(w, e)));\n"
    "  float3 k = -sqrt(saturate(min(lo, 1 - hi) / max(hi, 0.0001))) * 0.12 * saturate(length(moves.Load(int3(p, 0)).xy * size) / 6);\n"
    "  return float4(unsqueeze(saturate((c + (n + s + w + e) * k) / (1 + 4 * k))), 1); }\n"
    /* motion blur after McGuire et al. 2012: the longest way in each 16 x 16 tile, then along the longest way around the pixel
     * what lies in front smears over it and what is behind shows where the pixel's own thing smears away */
    "float4 kps(BO i) : SV_Target { int2 size; moves.GetDimensions(size.x, size.y); int2 at = int2(i.pos.xy) * 16; float2 best = 0; float bl = 0;\n"
    "  for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) { float2 v = moves.Load(int3(min(at + int2(x, y), size - 1), 0)).xy * size; float l = dot(v, v);\n"
    "    if (l > bl) bl = l, best = v; }\n"
    "  return float4(best, 0, 0); }\n"
    "float4 zps(BO i) : SV_Target { int2 p = int2(i.pos.xy), size, ts; tex.GetDimensions(size.x, size.y); tiles.GetDimensions(ts.x, ts.y);\n"
    "  float k = calm.z, top = calm2.y * size.y, ln = 0; float2 vn = 0; int2 t = p / 16;\n"
    "  for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) { float2 v = tiles.Load(int3(clamp(t + int2(x, y), 0, ts - 1), 0)).xy * k; float l = dot(v, v); if (l > ln) ln = l, vn = v; }\n"
    "  float3 c0 = tex.Load(int3(p, 0)).rgb; ln = sqrt(ln); if (ln < 0.5) return float4(c0, 1);\n"
    "  if (ln > top) vn *= top / ln, ln = top;\n"
    "  float4 m0 = moves.Load(int3(p, 0)); float lc = min(length(m0.xy * size) * k, top), zc = m0.z, soft = 0.05 * zc + 1, wsum = 1 / max(lc, 1); float3 sum = c0 * wsum;\n"
    "  float j = hash(i.pos.xy) - 0.5;\n"
    "  for (int s = 0; s < 12; s++) { float f = (s + 0.5 + j) / 12 - 0.5; float2 q = p + 0.5 + vn * f; int2 qi = clamp(int2(q), 0, size - 1);\n"
    "    float4 ms = moves.Load(int3(qi, 0)); float ls = min(length(ms.xy * size) * k, top), far = abs(f) * ln;\n"
    "    float fg = saturate(1 - (ms.z - zc) / soft), bg = saturate(1 - (zc - ms.z) / soft);\n"
    "    float w = fg * saturate(1 - far / max(ls, 1)) + bg * saturate(1 - far / max(lc, 1))\n"
    "      + 2 * (1 - smoothstep(0.95 * ls, 1.05 * ls, far)) * (1 - smoothstep(0.95 * lc, 1.05 * lc, far));\n"
    "    sum += tex.SampleLevel(smp, q / size, 0).rgb * w, wsum += w; }\n"
    "  return float4(sum / wsum, 1); }\n";

static const D3D_SHADER_MACRO many[] = {{"MS", "1"}, {NULL, NULL}}, *defines;
static ID3DBlob *compile(const char *entry, const char *target)
{
    ID3DBlob *code = NULL, *msg = NULL;
    HRESULT hr = D3DCompile(hlsl, sizeof hlsl - 1, "opennice", defines, NULL, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &msg);
    if (FAILED(hr))
        snprintf(err, sizeof err, "shader %s: %s", entry, msg ? (char *)ID3D10Blob_GetBufferPointer(msg) : "?");
    REL(msg);
    return code;
}

static ID3D11VertexShader *make_vs(const char *entry, int with_layout)
{
    static const D3D11_INPUT_ELEMENT_DESC el[] = {
        {"P", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"N", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"T", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"C", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"M", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 44, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"S", 0, DXGI_FORMAT_R32_FLOAT, 0, 60, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    ID3D11VertexShader *s = NULL;
    ID3DBlob *b = compile(entry, "vs_5_0");
    if (b) {
        ID3D11Device_CreateVertexShader(dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &s);
        if (with_layout)
            ID3D11Device_CreateInputLayout(dev, el, 6, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), &layout);
    }
    REL(b);
    return s;
}

static ID3D11PixelShader *make_ps(const char *entry)
{
    ID3D11PixelShader *s = NULL;
    ID3DBlob *b = compile(entry, "ps_5_0");
    if (b)
        ID3D11Device_CreatePixelShader(dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &s);
    REL(b);
    return s;
}

static int make_states(void)
{
    D3D11_BUFFER_DESC d = {sizeof(cbuf), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    D3D11_SAMPLER_DESC s = {0};
    D3D11_RASTERIZER_DESC r = {0};
    D3D11_DEPTH_STENCIL_DESC z = {0};
    D3D11_BLEND_DESC bl = {0};
    ID3D11Device_CreateBuffer(dev, &d, NULL, &cb);
    s.Filter = D3D11_FILTER_ANISOTROPIC, s.MaxAnisotropy = 16, s.MaxLOD = D3D11_FLOAT32_MAX;
    s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    s.ComparisonFunc = D3D11_COMPARISON_NEVER;
    ID3D11Device_CreateSamplerState(dev, &s, &aniso);
    s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    ID3D11Device_CreateSamplerState(dev, &s, &linear_clamp);
    s.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, s.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    ID3D11Device_CreateSamplerState(dev, &s, &compare);
    r.FillMode = D3D11_FILL_SOLID, r.CullMode = D3D11_CULL_NONE, r.SlopeScaledDepthBias = 1.5f;     /* nothing in front of a map is lost */
    ID3D11Device_CreateRasterizerState(dev, &r, &rs_cast);
    r.SlopeScaledDepthBias = 0;
    r.FillMode = D3D11_FILL_SOLID, r.CullMode = D3D11_CULL_BACK, r.DepthClipEnable = TRUE, r.MultisampleEnable = samples > 1;
    ID3D11Device_CreateRasterizerState(dev, &r, &rs_cull);
    r.CullMode = D3D11_CULL_NONE;
    ID3D11Device_CreateRasterizerState(dev, &r, &rs_both);
    /* reversed depth (1 = near): keeps precision over a whole track */
    z.DepthEnable = TRUE, z.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, z.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    ID3D11Device_CreateDepthStencilState(dev, &z, &ds_on);
    z.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    ID3D11Device_CreateDepthStencilState(dev, &z, &ds_cast);
    z.DepthEnable = FALSE, z.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, z.DepthFunc = D3D11_COMPARISON_ALWAYS;
    ID3D11Device_CreateDepthStencilState(dev, &z, &ds_off);
    bl.AlphaToCoverageEnable = samples > 1;
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ID3D11Device_CreateBlendState(dev, &bl, &a2c);
    bl.AlphaToCoverageEnable = FALSE;                    /* picture * (1 - shadow) */
    bl.RenderTarget[0].BlendEnable = TRUE;
    bl.RenderTarget[0].SrcBlend = D3D11_BLEND_ZERO, bl.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_COLOR;
    bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO, bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bl.RenderTarget[0].BlendOp = bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    ID3D11Device_CreateBlendState(dev, &bl, &darken);
    bl.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE, bl.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    ID3D11Device_CreateBlendState(dev, &bl, &cover);     /* covers with alpha 1, adds light with alpha 0 */
    bl.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    ID3D11Device_CreateBlendState(dev, &bl, &plus);
    bl.RenderTarget[0].SrcBlend = bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_BLEND_FACTOR;
    bl.RenderTarget[0].DestBlend = bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_BLEND_FACTOR;
    ID3D11Device_CreateBlendState(dev, &bl, &mix);
    bl.RenderTarget[0].RenderTargetWriteMask = 0;
    ID3D11Device_CreateBlendState(dev, &bl, &unseen);
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA;           /* the strongest mark */
    bl.RenderTarget[0].SrcBlendAlpha = bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE, bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_MAX;
    ID3D11Device_CreateBlendState(dev, &bl, &mark_state);
    z.DepthEnable = TRUE, z.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    ID3D11Device_CreateDepthStencilState(dev, &z, &ds_test);
    d.ByteWidth = DYN_MAX * sizeof(draw_vertex), d.Usage = D3D11_USAGE_DYNAMIC, d.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ID3D11Device_CreateBuffer(dev, &d, NULL, &dyn);
    return mix && unseen && compare && rs_cast && ds_cast && plus && cover && darken && ds_test && dyn && cb && aniso && linear_clamp && rs_cull && rs_both && ds_on && ds_off && a2c ? 1 : fail("state objects", E_FAIL);
}

static void drop_states(void)
{
    REL(compare);
    REL(rs_cast);
    REL(ds_cast);
    REL(plus);
    REL(dyn);
    REL(darken);
    REL(cover);
    REL(ds_test);
    REL(mix);
    REL(unseen);
    REL(cb);
    REL(aniso);
    REL(linear_clamp);
    REL(rs_cull);
    REL(rs_both);
    REL(ds_on);
    REL(ds_off);
    REL(a2c);
}

static void drop_target(target *t)
{
    REL(t->dsv);
    REL(t->depth_srv);
    REL(t->dsv_look);
    REL(t->mips);
    REL(t->srv);
    REL(t->rtv);
    REL(t->scene);
    REL(t->resolved);
    REL(t->depth);
    t->w = t->h = 0;
}

static void drop_layer(layer *l)
{
    REL(l->rtv);
    REL(l->srv);
    REL(l->tex);
    l->w = l->h = 0;
}

static int make_layer(layer *l, int w, int h, DXGI_FORMAT format)        /* kept while the size stays */
{
    D3D11_TEXTURE2D_DESC d = {0};
    w = w < 1 ? 1 : w, h = h < 1 ? 1 : h;
    if (l->rtv && l->w == w && l->h == h)
        return 1;
    drop_layer(l);
    d.Width = (UINT)w, d.Height = (UINT)h, d.MipLevels = d.ArraySize = 1, d.SampleDesc.Count = 1, d.Format = format;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    ID3D11Device_CreateTexture2D(dev, &d, NULL, &l->tex);
    if (l->tex) {
        ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)l->tex, NULL, &l->srv);
        ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)l->tex, NULL, &l->rtv);
    }
    l->w = w, l->h = h;
    return l->srv && l->rtv;
}

static void drop_maps(void)
{
    int i;
    for (i = 0; i < DRAW_SUNS; i++)
        REL(sun_dsv[i]);
    for (i = 0; i < DRAW_BEAMS; i++)
        REL(beam_dsv[i]);
    REL(roof_dsv[0]);
    REL(roof_srv);
    REL(roof_tex);
    roof_ready = 0;
    REL(sun_srv);
    REL(beam_srv);
    REL(sun_tex);
    REL(beam_tex);
    sun_ready = beams_ready = 0;
}

static int make_map(ID3D11Texture2D **t, ID3D11ShaderResourceView **srv, ID3D11DepthStencilView **dsv, int n, int size)
{
    D3D11_TEXTURE2D_DESC d = {0};
    D3D11_SHADER_RESOURCE_VIEW_DESC s = {0};
    D3D11_DEPTH_STENCIL_VIEW_DESC z = {0};
    int i, ok = 1;
    if (*t)
        return 1;
    d.Width = d.Height = (UINT)size, d.MipLevels = 1, d.ArraySize = (UINT)n, d.SampleDesc.Count = 1, d.Format = DXGI_FORMAT_R32_TYPELESS;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(ID3D11Device_CreateTexture2D(dev, &d, NULL, t)))
        return 0;
    s.Format = DXGI_FORMAT_R32_FLOAT, s.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    s.Texture2DArray.MipLevels = 1, s.Texture2DArray.ArraySize = (UINT)n;
    ok = SUCCEEDED(ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)*t, &s, srv));
    z.Format = DXGI_FORMAT_D32_FLOAT, z.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY, z.Texture2DArray.ArraySize = 1;
    for (i = 0; i < n && ok; i++) {
        z.Texture2DArray.FirstArraySlice = (UINT)i;
        ok = SUCCEEDED(ID3D11Device_CreateDepthStencilView(dev, (ID3D11Resource *)*t, &z, &dsv[i]));
    }
    if (!ok)
        drop_maps();
    return ok;
}

static void drop_around(void)
{
    int i;
    REL(face[0].dsv);                                    /* one for all */
    for (i = 0; i < 6; i++) {
        REL(face[i].rtv);
        memset(&face[i], 0, sizeof face[i]);
    }
    REL(around_srv);
    REL(around_tex);
    REL(around_depth);
    around_ready = around_size = 0;
}

static int make_around(int size)
{
    D3D11_TEXTURE2D_DESC d = {0};
    D3D11_RENDER_TARGET_VIEW_DESC r = {DXGI_FORMAT_R11G11B10_FLOAT, D3D11_RTV_DIMENSION_TEXTURE2DARRAY, {{0}}};
    ID3D11DepthStencilView *z = NULL;
    int i, ok;
    if (around_size == size)
        return 1;
    drop_around();
    d.Width = d.Height = (UINT)size, d.ArraySize = 6, d.SampleDesc.Count = 1, d.Format = r.Format;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS | D3D11_RESOURCE_MISC_TEXTURECUBE;
    ok = SUCCEEDED(ID3D11Device_CreateTexture2D(dev, &d, NULL, &around_tex)) && SUCCEEDED(ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)around_tex, NULL, &around_srv));
    d.MipLevels = d.ArraySize = 1, d.Format = DXGI_FORMAT_D32_FLOAT, d.BindFlags = D3D11_BIND_DEPTH_STENCIL, d.MiscFlags = 0;
    ok = ok && SUCCEEDED(ID3D11Device_CreateTexture2D(dev, &d, NULL, &around_depth)) && SUCCEEDED(ID3D11Device_CreateDepthStencilView(dev, (ID3D11Resource *)around_depth, NULL, &z));
    r.Texture2DArray.ArraySize = 1;
    for (i = 0; i < 6 && ok; i++) {
        r.Texture2DArray.FirstArraySlice = (UINT)i;
        ok = SUCCEEDED(ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)around_tex, &r, &face[i].rtv));
        face[i].dsv = z, face[i].w = face[i].h = size;
    }
    if (ok)
        around_size = size;
    else {
        if (!face[0].dsv)
            REL(z);
        drop_around();
    }
    return ok;
}

static void drop_targets(void)
{
    int i;
    drop_layer(&corner);
    drop_layer(&airs), drop_layer(&airs2);
    drop_layer(&moves), drop_layer(&eyelevel[0]), drop_layer(&eyelevel[1]), drop_layer(&obj), drop_layer(&tiles), drop_layer(&history[0]), drop_layer(&history[1]), drop_layer(&blurred), drop_layer(&sharpened);
    REL(obj_dsv);
    REL(obj_depth);
    obj_w = obj_h = history_ok = 0;
    for (i = 0; i < GLOWS; i++)
        drop_layer(&glows[i]);
    if (ctx)
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    REL(out_rtv);
    drop_target(&whole);
    drop_target(&mirror);
    REL(out_tex);
}

static int make_target(target *t, int w, int h)
{
    D3D11_TEXTURE2D_DESC d = {0};
    d.MipLevels = d.ArraySize = 1, d.SampleDesc.Count = 1, d.Format = SCENE_FORMAT;
    d.Width = (UINT)w, d.Height = (UINT)h, d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    d.MipLevels = 7, d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    if (w < 64 || h < 64)
        d.MipLevels = 1;
    ID3D11Device_CreateTexture2D(dev, &d, NULL, &t->resolved);
    d.MipLevels = 1, d.MiscFlags = 0;
    d.SampleDesc.Count = (UINT)samples, d.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Device_CreateTexture2D(dev, &d, NULL, &t->scene);
    d.Format = DXGI_FORMAT_R32_TYPELESS, d.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    ID3D11Device_CreateTexture2D(dev, &d, NULL, &t->depth);
    if (t->resolved && t->scene && t->depth) {
        D3D11_SHADER_RESOURCE_VIEW_DESC one = {SCENE_FORMAT, D3D11_SRV_DIMENSION_TEXTURE2D};
        one.Texture2D.MipLevels = 1;
        ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)t->resolved, &one, &t->srv);
        ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)t->resolved, NULL, &t->mips);
        ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)t->scene, NULL, &t->rtv);
        D3D11_DEPTH_STENCIL_VIEW_DESC z = {DXGI_FORMAT_D32_FLOAT, samples > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D, 0, {{0}}};
        D3D11_SHADER_RESOURCE_VIEW_DESC s = {0};
        ID3D11Device_CreateDepthStencilView(dev, (ID3D11Resource *)t->depth, &z, &t->dsv);
        z.Flags = D3D11_DSV_READ_ONLY_DEPTH;
        ID3D11Device_CreateDepthStencilView(dev, (ID3D11Resource *)t->depth, &z, &t->dsv_look);
        s.Format = DXGI_FORMAT_R32_FLOAT, s.ViewDimension = samples > 1 ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
        if (samples == 1)
            s.Texture2D.MipLevels = 1;
        ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)t->depth, &s, &t->depth_srv);
    }
    t->w = w, t->h = h;
    if (t->srv && t->rtv && t->dsv)
        return 1;
    drop_target(t);
    return 0;
}

static int make_targets(void)
{
    D3D11_TEXTURE2D_DESC d = {0};
    HRESULT hr;
    ren_w = (int)(win_w * scale + 0.5f), ren_h = (int)(win_h * scale + 0.5f);
    ren_w = ren_w < 16 ? 16 : ren_w > 16384 ? 16384 : ren_w;
    ren_h = ren_h < 16 ? 16 : ren_h > 16384 ? 16384 : ren_h;
    d.MipLevels = d.ArraySize = 1, d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    if (swap)
        hr = IDXGISwapChain_GetBuffer(swap, 0, &IID_ID3D11Texture2D, (void **)&out_tex);
    else {
        d.Width = (UINT)win_w, d.Height = (UINT)win_h, d.BindFlags = D3D11_BIND_RENDER_TARGET;
        hr = ID3D11Device_CreateTexture2D(dev, &d, NULL, &out_tex);
    }
    if (FAILED(hr))
        return fail("output picture", hr);
    ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)out_tex, NULL, &out_rtv);
    return out_rtv && make_target(&whole, ren_w, ren_h) ? 1 : fail("render targets", E_OUTOFMEMORY);
}

int draw_mirror(int w, int h)
{
    w = (int)(w * scale + 0.5f), h = (int)(h * scale + 0.5f);
    w = w < 8 ? 8 : w > 8192 ? 8192 : w, h = h < 8 ? 8 : h > 8192 ? 8192 : h;
    if (w != mirror.w || h != mirror.h) {
        drop_target(&mirror);
        if (!make_target(&mirror, w, h))
            return 0;
    }
    into = &mirror;
    return 1;
}

static void pick_samples(int want)
{
    UINT q = 0;
    for (samples = want < 1 ? 1 : want; samples > 1; samples /= 2)
        if (SUCCEEDED(ID3D11Device_CheckMultisampleQualityLevels(dev, DXGI_FORMAT_R16G16B16A16_FLOAT, (UINT)samples, &q)) && q)
            break;
}

int draw_samples(int n)
{
    int before = samples;
    pick_samples(n);
    if (samples == before)
        return 1;
    drop_targets();
    drop_states();
    return make_targets() && make_states();
}

int draw_init(void *hwnd, int w, int h, int want_samples)
{
    HRESULT hr;
    win_w = w, win_h = h;
    if (hwnd) {
        DXGI_SWAP_CHAIN_DESC s = {0};
        s.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        s.SampleDesc.Count = 1;
        s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        s.BufferCount = 2;
        s.OutputWindow = hwnd;
        s.Windowed = TRUE;
        s.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &s, &swap, &dev, NULL, &ctx);
    } else
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &dev, NULL, &ctx);
    if (FAILED(hr))
        return fail("Direct3D 11 start", hr);
    if (ID3D11Device_GetFeatureLevel(dev) < D3D_FEATURE_LEVEL_11_0)
        return fail("a graphics card of Direct3D 11 (feature level 11.0)", ID3D11Device_GetFeatureLevel(dev));
    pick_samples(want_samples);
    {
        IDXGIDevice *d = NULL;
        IDXGIAdapter *a = NULL;
        DXGI_ADAPTER_DESC about;
        if (SUCCEEDED(ID3D11Device_QueryInterface(dev, &IID_IDXGIDevice, (void **)&d)) && SUCCEEDED(IDXGIDevice_GetAdapter(d, &a))
            && SUCCEEDED(IDXGIAdapter_GetDesc(a, &about)))
            log_line("graphics: %ls, %d MB, picture %d x %d, %d samples", about.Description, (int)(about.DedicatedVideoMemory >> 20), w, h, samples);
        REL(a);
        REL(d);
    }
    vs = make_vs("vs", 1);
    blit_vs = make_vs("bvs", 0);
    ps = make_ps("ps");
    holes_ps = make_ps("hps");
    blit_ps = make_ps("bps");
    shadow_ps = make_ps("sps");
    glow_ps = make_ps("gps");
    ui_vs = make_vs("uvs", 0);
    ui_ps = make_ps("ups");
    cast_ps = make_ps("cps");
    corner_ps = make_ps("aps"), corner_put_ps = make_ps("pps"), heat_ps = make_ps("hzps"), cine_ps = make_ps("cnps");
    defines = many;
    corner_ms_ps = make_ps("aps"), heat_ms_ps = make_ps("hzps"), cine_ms_ps = make_ps("cnps"), wet_ms_ps = make_ps("wps"), lens_ms_vs = make_vs("fvs", 0), glow_ms_ps = make_ps("gps");
    air_ms_ps = make_ps("vps"), air_put_ms_ps = make_ps("qps"), room_x_ms_ps = make_ps("vxps"), room_y_ms_ps = make_ps("vyps");
    motion_ms_ps = make_ps("xps");
    if (samples > 1)
        mark_ps = make_ps("rps");
    defines = NULL;
    if (samples <= 1)
        mark_ps = make_ps("rps");
    motion_ps = make_ps("xps"), move_vs = make_vs("mvs", 0), move_ps = make_ps("mops");
    eye_ps = make_ps("eps");
    calm_ps = make_ps("tps"), tile_ps = make_ps("kps"), blur_ps = make_ps("zps"), sharpen_ps = make_ps("shps");
    if (!eye_ps || !mark_ps || !motion_ps || !motion_ms_ps || !move_vs || !move_ps || !calm_ps || !sharpen_ps || !tile_ps || !blur_ps)
        return err[0] ? 0 : fail("shader creation", E_FAIL);
    grass_vs = make_vs("gvs", 0);
    if (!grass_vs)
        return err[0] ? 0 : fail("shader creation", E_FAIL);
    air_ps = make_ps("vps"), air_put_ps = make_ps("qps"), room_x_ps = make_ps("vxps"), room_y_ps = make_ps("vyps");
    if (!air_ps || !air_ms_ps || !air_put_ps || !air_put_ms_ps || !room_x_ps || !room_y_ps || !room_x_ms_ps || !room_y_ms_ps)
        return err[0] ? 0 : fail("shader creation", E_FAIL);
    wet_ps = make_ps("wps"), lens_vs = make_vs("fvs", 0), lens_ps = make_ps("fps");
    if (!wet_ps || !wet_ms_ps || !lens_vs || !lens_ms_vs || !lens_ps || !glow_ms_ps)
        return err[0] ? 0 : fail("shader creation", E_FAIL);
    bright_ps = make_ps("gbps"), down_ps = make_ps("gdps"), up_ps = make_ps("gups");
    if (!cast_ps || !corner_ps || !corner_ms_ps || !corner_put_ps || !bright_ps || !down_ps || !up_ps)
        return err[0] ? 0 : fail("shader creation", E_FAIL);
    if (!vs || !blit_vs || !ps || !holes_ps || !blit_ps || !shadow_ps || !glow_ps || !ui_vs || !ui_ps || !layout)
        return err[0] ? 0 : fail("shader creation", E_FAIL);
    return make_targets() && make_states();
}

void draw_quit(void)
{
    int i;
    drop_targets();
    drop_around();
    drop_maps();
    REL(cast_ps);
    REL(motion_ps);
    REL(motion_ms_ps);
    REL(move_vs);
    REL(move_ps);
    REL(calm_ps);
    REL(mark_ps);
    REL(eye_ps);
    REL(mark_state);
    REL(tile_ps);
    REL(blur_ps);
    REL(sharpen_ps);
    REL(wet_ps);
    REL(wet_ms_ps);
    REL(air_ps);
    REL(grass_vs);
    REL(air_ms_ps);
    REL(air_put_ps);
    REL(air_put_ms_ps);
    REL(room_x_ps);
    REL(room_y_ps);
    REL(room_x_ms_ps);
    REL(room_y_ms_ps);
    REL(lens_ps);
    REL(glow_ms_ps);
    REL(lens_vs);
    REL(lens_ms_vs);
    REL(corner_ps);
    REL(corner_ms_ps);
    REL(corner_put_ps);
    REL(bright_ps);
    REL(down_ps);
    REL(up_ps);
    for (i = 0; i < ntex; i++)
        REL(tex_srv[i]);
    free(tex_srv);
    tex_srv = NULL, ntex = captex = 0;
    REL(vs);
    REL(ps);
    REL(holes_ps);
    free(tex_holes);
    tex_holes = NULL;
    REL(blit_vs);
    REL(blit_ps);
    REL(shadow_ps);
    REL(glow_ps);
    REL(ui_vs);
    REL(ui_ps);
    drop_states();
    REL(layout);
    REL(swap);
    REL(ctx);
    REL(dev);
}

void draw_resize(int w, int h)
{
    if (!dev || w < 1 || h < 1 || (w == win_w && h == win_h))
        return;
    win_w = w, win_h = h;
    drop_targets();
    if (swap)
        IDXGISwapChain_ResizeBuffers(swap, 0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, 0);
    make_targets();
}

void draw_scale(float s)
{
    scale = s < 0.25f ? 0.25f : s > 4.0f ? 4.0f : s;
    if (dev) {
        drop_targets();
        make_targets();
    }
}

int draw_texture(const uint8_t *rgba, int w, int h, int keyed)
{
    D3D11_TEXTURE2D_DESC d = {0};
    ID3D11Texture2D *t = NULL;
    ID3D11ShaderResourceView *v = NULL;
    uint8_t *c = NULL;
    if (ntex == captex) {
        ID3D11ShaderResourceView **n = realloc(tex_srv, sizeof *n * (size_t)(captex + 256));
        uint8_t *k = realloc(tex_holes, (size_t)captex + 256);
        if (n)
            tex_srv = n;
        if (k)
            tex_holes = k;
        if (!n || !k)
            return -1;
        captex += 256;
    }
    if (keyed && (c = malloc((size_t)w * h * 4)) != NULL) {
        /* give transparent texels the mean colour, or filtering draws black edges */
        uint64_t s[3] = {0}, n = 0;
        int i, k;
        for (i = 0; i < w * h; i++)
            if (rgba[4 * i + 3]) {
                for (k = 0; k < 3; k++)
                    s[k] += rgba[4 * i + k];
                n++;
            }
        memcpy(c, rgba, (size_t)w * h * 4);
        for (i = 0; n && i < w * h; i++)
            if (!c[4 * i + 3])
                for (k = 0; k < 3; k++)
                    c[4 * i + k] = (uint8_t)(s[k] / n);
        rgba = c;
    }
    d.Width = (UINT)w, d.Height = (UINT)h, d.ArraySize = 1, d.Format = DXGI_FORMAT_R8G8B8A8_UNORM, d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    if (SUCCEEDED(ID3D11Device_CreateTexture2D(dev, &d, NULL, &t))) {
        ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)t, 0, NULL, rgba, (UINT)w * 4, 0);
        ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)t, NULL, &v);
        if (v)
            ID3D11DeviceContext_GenerateMips(ctx, v);
        REL(t);
    }
    free(c);
    if (!v)
        return -1;
    tex_holes[ntex] = (uint8_t)(keyed != 0);
    tex_srv[ntex] = v;
    return ntex++;
}

int draw_texture_again(int id, const uint8_t *rgba, int w, int h)
{
    ID3D11Resource *t = NULL;
    if (id < 0 || id >= ntex || !tex_srv[id])
        return draw_texture(rgba, w, h, 0);
    ID3D11ShaderResourceView_GetResource(tex_srv[id], &t);
    ID3D11DeviceContext_UpdateSubresource(ctx, t, 0, NULL, rgba, (UINT)w * 4, 0);
    ID3D11DeviceContext_GenerateMips(ctx, tex_srv[id]);
    REL(t);
    return id;
}

draw_mesh *draw_mesh_new(const draw_vertex *v, int nv, const draw_part *p, int np)
{
    D3D11_BUFFER_DESC d = {0};
    D3D11_SUBRESOURCE_DATA s = {0};
    draw_mesh *m;
    if (nv < 3 || np < 1 || (m = calloc(1, sizeof *m)) == NULL)
        return NULL;
    d.ByteWidth = (UINT)(nv * sizeof *v), d.Usage = D3D11_USAGE_IMMUTABLE, d.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    s.pSysMem = v;
    m->part = malloc(sizeof *p * (size_t)np);
    ID3D11Device_CreateBuffer(dev, &d, &s, &m->vb);
    if (!m->part || !m->vb) {
        draw_mesh_free(m);
        return NULL;
    }
    memcpy(m->part, p, sizeof *p * (size_t)np);
    m->nparts = np;
    return m;
}

void draw_mesh_free(draw_mesh *m)
{
    if (m) {
        REL(m->vb);
        free(m->part);
        free(m);
    }
}

void draw_light(int shadows, int corners, int glow)
{
    if (shadows != want_shadows)
        drop_maps();
    want_shadows = shadows, want_corners = corners, want_glow = glow;
    if (!shadows)
        sun_ready = beams_ready = 0;
}

void draw_paint(int hdr, int gloss)
{
    want_gloss = gloss;
    if (hdr == want_hdr)
        return;
    if (dev)
        drop_targets();
    want_hdr = hdr;
    if (dev)
        make_targets();
}

void draw_motion(int blur, int calm)
{
    want_blur = blur < 0 ? 0 : blur > 2 ? 2 : blur, want_calm = calm != 0;
    then_ok = history_ok = 0;
}

static void cast_to(ID3D11DepthStencilView *z, int size, const float *from)      /* cbv.viewproj is set */
{
    D3D11_VIEWPORT vp = {0, 0, (float)size, (float)size, 0, 1};
    ID3D11ShaderResourceView *none[2] = {NULL, NULL};
    ID3D11DeviceContext_PSSetShaderResources(ctx, 2, 2, none);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 5, 1, none);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, z);
    ID3D11DeviceContext_ClearDepthStencilView(ctx, z, D3D11_CLEAR_DEPTH, 1, 0);
    ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(ctx, layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(ctx, vs, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(ctx, 0, 1, &cb);
    ID3D11DeviceContext_PSSetConstantBuffers(ctx, 0, 1, &cb);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &aniso);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_cast, 0);
    ID3D11DeviceContext_OMSetBlendState(ctx, NULL, NULL, 0xffffffff);
    memcpy(cbv.eye, from, 12);                           /* pictures of trees turn to the light */
    casting = 1;
}

void draw_grain(int tex) { grain_tex = tex; }

static void blow(const draw_view *v) { cbv.wind[0] = v->time, cbv.wind[1] = v->wind, cbv.wind[2] = v->grain && grain_tex >= 0 ? 1.0f : 0; }

draw_field *draw_field_new(const draw_tuft *t, int n)
{
    D3D11_BUFFER_DESC d = {0};
    D3D11_SUBRESOURCE_DATA s = {0};
    D3D11_SHADER_RESOURCE_VIEW_DESC r = {DXGI_FORMAT_UNKNOWN, D3D11_SRV_DIMENSION_BUFFER};
    draw_field *f = calloc(1, sizeof *f);
    if (!f || n < 1) {
        free(f);
        return NULL;
    }
    d.ByteWidth = (UINT)(n * sizeof *t), d.Usage = D3D11_USAGE_IMMUTABLE, d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    d.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, d.StructureByteStride = sizeof *t;
    s.pSysMem = t, r.Buffer.NumElements = (UINT)n;
    if (FAILED(ID3D11Device_CreateBuffer(dev, &d, &s, &f->b)) || FAILED(ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)f->b, &r, &f->srv))) {
        draw_field_free(f);
        return NULL;
    }
    return f;
}

void draw_field_free(draw_field *f)
{
    if (f) {
        REL(f->srv);
        REL(f->b);
        free(f);
    }
}

void draw_field_draw(const draw_field *f, int first, int count, int tex, float far_off)
{
    const float all[4] = {1, 1, 1, 1};
    if (!f || tex < 0 || tex >= ntex || count < 1)
        return;
    cbv.flags[0] = 2, cbv.flags[1] = 0, cbv.wind[3] = far_off, cbv.from[0] = (float)first;
    ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
    ID3D11DeviceContext_IASetInputLayout(ctx, NULL);
    ID3D11DeviceContext_VSSetShader(ctx, grass_vs, NULL, 0);
    ID3D11DeviceContext_VSSetShaderResources(ctx, 8, 1, &f->srv);
    ID3D11DeviceContext_PSSetShader(ctx, holes_ps, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &linear_clamp);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &tex_srv[tex]);
    ID3D11DeviceContext_OMSetBlendState(ctx, a2c, all, 0xffffffff);
    ID3D11DeviceContext_RSSetState(ctx, rs_both);
    ID3D11DeviceContext_Draw(ctx, (UINT)count * 12, 0);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &aniso);
    ID3D11DeviceContext_IASetInputLayout(ctx, layout);
    ID3D11DeviceContext_VSSetShader(ctx, vs, NULL, 0);
}

int draw_cast_sun(const draw_view *v, int map)
{
    static const float reach[DRAW_SUNS] = {140, 480, 1900, 8000};
    const float deep = 9000;
    int size = want_shadows > 1 ? 4096 : 2048, i;
    float r[3], u[3], f[3], l, R = reach[map], x = 0, y = 0, z = 0, texel = 2 * R / size, *m = cbv.sunmap[map], from[3];
    if (!want_shadows || v->shade <= 0 || !make_map(&sun_tex, &sun_srv, sun_dsv, DRAW_SUNS, size)) {
        sun_ready = 0;
        return 0;
    }
    for (i = 0; i < 3; i++)
        f[i] = -v->sun[i];
    r[0] = f[2], r[1] = 0, r[2] = -f[0], l = sqrtf(r[0] * r[0] + r[2] * r[2]);
    r[0] /= l, r[2] /= l;
    u[0] = f[1] * r[2] - f[2] * r[1], u[1] = f[2] * r[0] - f[0] * r[2], u[2] = f[0] * r[1] - f[1] * r[0];
    for (i = 0; i < 3; i++) {                            /* around the eye, more of it ahead; in whole texels, or the edges would crawl */
        float c = v->eye[i] + 0.35f * R * v->fwd[i];
        x += c * r[i], y += c * u[i], z += c * f[i], from[i] = c + v->sun[i] * 1e5f;
    }
    x = floorf(x / texel) * texel, y = floorf(y / texel) * texel;
    memset(m, 0, sizeof cbv.sunmap[map]);
    for (i = 0; i < 3; i++)
        m[4 * i] = r[i] / R, m[4 * i + 1] = u[i] / R, m[4 * i + 2] = f[i] / (2 * deep);
    m[12] = -x / R, m[13] = -y / R, m[14] = 0.5f - z / (2 * deep), m[15] = 1;
    memcpy(cbv.viewproj, m, sizeof cbv.viewproj);
    blow(v);
    cast_to(sun_dsv[map], size, from);
    cbv.cast[1] = (float)size, sun_ready = 1;
    return 1;
}

int draw_cast_lamp(const draw_view *v, int k)
{
    const float wide = 2, high = 1, n = 4, end = 620;
    int size = want_shadows > 1 ? 2048 : 1024, i;
    float *m, x = 0, y = 0, z = 0, p[3];
    if (!k)
        beams_ready = 0;
    if (!want_shadows || !v->night || k >= v->nlamps || k >= DRAW_BEAMS || !make_map(&beam_tex, &beam_srv, beam_dsv, DRAW_BEAMS, size))
        return 0;
    m = cbv.beam[k];
    for (i = 0; i < 3; i++)                              /* the light counts from the ground under the car, the lamps sit higher and in front */
        p[i] = v->lamp[k].pos[i] + 9 * v->lamp[k].up[i] + 8 * v->lamp[k].fwd[i];
    for (i = 0; i < 3; i++) {
        const float *r = v->lamp[k].right, *u = v->lamp[k].up, *f = v->lamp[k].fwd;
        m[4 * i] = r[i] / wide, m[4 * i + 1] = u[i] / high, m[4 * i + 2] = f[i] * end / (end - n), m[4 * i + 3] = f[i];
        x += p[i] * r[i], y += p[i] * u[i], z += p[i] * f[i];
    }
    m[12] = -x / wide, m[13] = -y / high, m[14] = -(z + n) * end / (end - n), m[15] = -z;
    memcpy(cbv.viewproj, m, sizeof cbv.viewproj);
    cast_to(beam_dsv[k], size, p);
    cbv.cast[3] = (float)size, beams_ready = k + 1;
    return 1;
}

int draw_cast_roof(const draw_view *v)
{
    const float R = 700, deep = 4000;
    const int size = 1024;
    float *m = cbv.roof, texel = 2 * R / size, x, z, from[3] = {v->eye[0], v->eye[1] + 1e5f, v->eye[2] + 1};
    roof_ready = 0;
    if (!make_map(&roof_tex, &roof_srv, roof_dsv, 1, size))
        return 0;
    x = floorf((v->eye[0] + 0.5f * R * v->fwd[0]) / texel) * texel, z = floorf((v->eye[2] + 0.5f * R * v->fwd[2]) / texel) * texel;
    memset(m, 0, sizeof cbv.roof);
    m[0] = 1 / R, m[9] = 1 / R, m[6] = -0.5f / deep;     /* right = x, up = z, away = down */
    m[12] = -x / R, m[13] = -z / R, m[14] = 0.5f + 0.5f * v->eye[1] / deep, m[15] = 1;
    memcpy(cbv.viewproj, m, sizeof cbv.viewproj);
    cast_to(roof_dsv[0], size, from);
    cbv.rain[1] = (float)size, roof_ready = 1;
    return 1;
}

void draw_cast_end(void)
{
    casting = 0;
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
}

int draw_around(const draw_view *v, const float at[3], int k)
{
    static const float way[6][3][3] = {                  /* right, up, ahead, as the card wants the faces */
        {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}}, {{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}}, {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},
        {{1, 0, 0}, {0, 0, 1}, {0, -1, 0}}, {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {{-1, 0, 0}, {0, 1, 0}, {0, 0, -1}}};
    draw_view a = *v;
    around_ready = 0;
    if (!at || !want_gloss || k > 5 || !make_around(want_gloss > 1 ? 512 : 256))
        return 0;
    memcpy(a.eye, at, 12), memcpy(a.right, way[k][0], 12), memcpy(a.up, way[k][1], 12), memcpy(a.fwd, way[k][2], 12);
    a.tan_y = 1;
    into = &face[k];
    draw_begin(&a);
    return 1;
}

void draw_around_end(void)
{
    if (into == &face[5]) {
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
        ID3D11DeviceContext_GenerateMips(ctx, around_srv);
        around_ready = 1;
    }
    into = &whole;
}

void draw_begin(const draw_view *v)
{
    float ty = 1.0f / v->tan_y, tx = ty * into->h / into->w, n = v->znear, f = v->zfar;
    float za = n / (n - f), zb = -n * f / (n - f);       /* reversed: near -> 1, far -> 0 */
    float clear[4] = {v->fog_color[0], v->fog_color[1], v->fog_color[2], 1};
    float *m = cbv.viewproj, r = 0, u = 0, w = 0;
    D3D11_VIEWPORT vp = {0, 0, (float)into->w, (float)into->h, 0, 1};
    int i;
    for (i = 0; i < 3; i++) {
        m[4 * i + 0] = v->right[i] * tx;
        m[4 * i + 1] = v->up[i] * ty;
        m[4 * i + 2] = v->fwd[i] * za;
        m[4 * i + 3] = v->fwd[i];
        r += v->eye[i] * v->right[i], u += v->eye[i] * v->up[i], w += v->eye[i] * v->fwd[i];
    }
    m[12] = -r * tx, m[13] = -u * ty, m[14] = -w * za + zb, m[15] = -w;
    cbv.calm[0] = cbv.calm[1] = cbv.calm[2] = 0, cbv.calm[3] = (float)want_calm;
    recording = 0;
    if (into == &whole) {                                /* the eye: a cut starts it again */
        float jump = 0;
        for (i = 0; i < 3; i++)
            jump += (v->eye[i] - eye_was[i]) * (v->eye[i] - eye_was[i]);
        if (v->since <= 0 || v->since > 0.25f || sqrtf(jump) > 30 + 3000 * v->since)
            eye_ok = 0;
        memcpy(eye_was, v->eye, 12), eye_open = v->night ? 0 : v->eye_open, eye_since = v->since;
    }
    if (into == &whole && (want_blur || want_calm)) {    /* the picture before: was it a cut? */
        static const float h2[8] = {0.5f, 0.25f, 0.75f, 0.125f, 0.625f, 0.375f, 0.875f, 0.0625f};
        static const float h3[8] = {1 / 3.0f, 2 / 3.0f, 1 / 9.0f, 4 / 9.0f, 7 / 9.0f, 2 / 9.0f, 5 / 9.0f, 8 / 9.0f};
        float jump = 0, turn = 0, jx, jy;
        for (i = 0; i < 3; i++)
            jump += (v->eye[i] - then_eye[i]) * (v->eye[i] - then_eye[i]), turn += v->fwd[i] * then_fwd[i];
        memcpy(cbv.unshifted, m, sizeof cbv.unshifted);
        if (!then_ok || v->since <= 0 || v->since > 0.25f || sqrtf(jump) > 30 + 3000 * v->since || turn < 0.8f) {
            memcpy(cbv.before, m, sizeof cbv.before);
            nmove_then = 0, history_ok = 0;
        } else {
            memcpy(cbv.before, then_viewproj, sizeof cbv.before);
            if (want_blur)                               /* exposure: light a 240th of a second, strong a 90th */
                cbv.calm[2] = fminf((want_blur > 1 ? 1 / 90.0f : 1 / 240.0f) / v->since, 4);
            cbv.calm2[1] = want_blur > 1 ? 0.04f : 0.015f;
        }
        memcpy(then_eye, v->eye, 12), memcpy(then_fwd, v->fwd, 12);
        if (want_calm && history_ok) {                   /* 8 places within the pixel, spread evenly (Halton 2, 3); not after a cut */
            jx = (h2[shift_n & 7] - 0.5f) * 2 / into->w, jy = (h3[shift_n & 7] - 0.5f) * 2 / into->h;
            shift_n++;
            for (i = 0; i < 4; i++)
                m[4 * i + 0] += jx * m[4 * i + 3], m[4 * i + 1] += jy * m[4 * i + 3];
            cbv.calm[0] = jx, cbv.calm[1] = jy;
        }
        recording = 1, nmove_now = 0;
    }
    cbv.flags[2] = env_tex >= 0 ? 1.0f : 0.0f;
    if (env_tex >= 0)
        ID3D11DeviceContext_PSSetShaderResources(ctx, 1, 1, &tex_srv[env_tex]);
    memcpy(cbv.sun, v->sun, 12), cbv.sun[3] = v->sun_scale;
    memcpy(cbv.eye, v->eye, 12), cbv.eye[3] = v->ambient;
    memcpy(cbv.fog, v->fog_color, 12), cbv.fog[3] = v->fog_density;
    memcpy(cbv.tint, v->tint, 12), cbv.tint[3] = (float)v->nlamps;
    cbv.cast[0] = sun_ready ? v->shade : 0, cbv.cast[2] = v->night ? (float)beams_ready : 0;
    ID3D11ShaderResourceView *seen = around_ready ? around_srv : NULL;
    ID3D11DeviceContext_PSSetShaderResources(ctx, 6, 1, &seen);
    blow(v);
    if (grain_tex >= 0)
        ID3D11DeviceContext_PSSetShaderResources(ctx, 7, 1, &tex_srv[grain_tex]);
    cbv.look[3] = (float)v->air;
    memcpy(cbv.ray[0], v->right, 12), memcpy(cbv.ray[1], v->up, 12), memcpy(cbv.ray[2], v->fwd, 12);
    cbv.air[0] = v->shafts, cbv.air[1] = v->cones, cbv.air[2] = v->haze;
    memcpy(cbv.vol, v->room, 12);
    memcpy(cbv.haze, v->haze_color, 12), cbv.haze[3] = v->air ? (float)v->nflashes : 0;
    for (i = 0; i < v->nflashes; i++) {
        memcpy(cbv.flash[2 * i], v->flash[i].pos, 12), cbv.flash[2 * i][3] = 1 / (v->flash[i].reach * v->flash[i].reach);
        memcpy(cbv.flash[2 * i + 1], v->flash[i].color, 12), cbv.flash[2 * i + 1][3] = 1 - v->flash[i].clear;
    }
    cbv.look[0] = (float)want_hdr, cbv.look[1] = (float)around_ready, cbv.look[2] = around_size > 256 ? 9.0f : 8.0f;
    if (!roof_ready)
        cbv.rain[1] = 0;
    cbv.depth[0] = za, cbv.depth[1] = zb, cbv.depth[2] = 1 / tx, cbv.depth[3] = 1 / ty;
    if (into == &whole)                                  /* the shimmer needs the main picture's depth after the mirror */
        heat_view = *v, memcpy(cbv.heatz, cbv.depth, 16), cbv.heatcam[0] = v->right[1], cbv.heatcam[1] = v->up[1], cbv.heatcam[2] = v->fwd[1];
    memcpy(cbv.sky, v->sky, 12), cbv.flags[3] = (float)v->night;
    for (i = 0; i < v->nlamps; i++) {
        memcpy(cbv.lamp[i].pos, v->lamp[i].pos, 12), memcpy(cbv.lamp[i].right, v->lamp[i].right, 12);
        memcpy(cbv.lamp[i].up, v->lamp[i].up, 12), memcpy(cbv.lamp[i].fwd, v->lamp[i].fwd, 12);
    }
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &into->rtv, into->dsv);
    ID3D11DeviceContext_ClearRenderTargetView(ctx, into->rtv, clear);
    ID3D11DeviceContext_ClearDepthStencilView(ctx, into->dsv, D3D11_CLEAR_DEPTH, 0.0f, 0);
    ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(ctx, layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(ctx, vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(ctx, ps, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(ctx, 0, 1, &cb);
    ID3D11DeviceContext_PSSetConstantBuffers(ctx, 0, 1, &cb);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &aniso);
    ID3D11DeviceContext_PSSetSamplers(ctx, 1, 1, &compare);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 2, 1, &sun_srv);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 3, 1, &beam_srv);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 5, 1, &roof_srv);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_on, 0);
    ID3D11DeviceContext_OMSetBlendState(ctx, NULL, NULL, 0xffffffff);
}

static void draw_parts(const draw_mesh *m, const float w[12], int sky)
{
    UINT stride = sizeof(draw_vertex), off = 0;
    float *o = cbv.world;
    int i, textured, holes, last = -1, last_holes = -1, mirrored = 0;
    memset(o, 0, sizeof cbv.world);
    o[0] = o[5] = o[10] = o[15] = 1;
    if (w) {
        for (i = 0; i < 4; i++)
            memcpy(o + 4 * i, w + 3 * i, 12);
        mirrored = w[0] * (w[4] * w[8] - w[5] * w[7]) - w[1] * (w[3] * w[8] - w[5] * w[6]) + w[2] * (w[3] * w[7] - w[4] * w[6]) < 0;
    }
    cbv.flags[1] = (float)sky;
    ID3D11DeviceContext_RSSetState(ctx, casting ? rs_cast : mirrored || sky ? rs_both : rs_cull);
    ID3D11DeviceContext_IASetVertexBuffers(ctx, 0, 1, &m->vb, &stride, &off);
    for (i = 0; i < m->nparts; i++) {
        int t = m->part[i].tex;
        textured = t >= 0 && t < ntex;
        if (textured != last) {
            cbv.flags[0] = (float)textured;
            ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
            last = textured;
        }
        holes = textured && tex_holes[t];
        if (holes != last_holes) {
            ID3D11DeviceContext_PSSetShader(ctx, casting ? holes ? cast_ps : NULL : holes ? holes_ps : ps, NULL, 0);
            const float part[4] = {fade, fade, fade, fade};
            ID3D11DeviceContext_OMSetBlendState(ctx, fade < 1 ? fade > 0 ? mix : unseen : holes && !casting ? a2c : NULL, part, 0xffffffff);
            last_holes = holes;
        }
        if (textured)
            ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &tex_srv[t]);
        ID3D11DeviceContext_Draw(ctx, (UINT)m->part[i].count, (UINT)m->part[i].first);
    }
}

void draw_mesh_draw(const draw_mesh *m, const float world[12])
{
    if (!m)
        return;
    if (recording && world && !casting && into == &whole && nmove_now < MOVES) {      /* moves itself: where was it before? */
        moving *d = &move_now[nmove_now];
        int i, seen = 0;
        for (i = 0; i < nmove_now; i++)                  /* the same mesh again (wheels): the n-th one is the n-th one before */
            seen += move_now[i].m == m;
        d->m = m;
        memcpy(d->now, world, sizeof d->now), memcpy(d->then, world, sizeof d->then);
        for (i = 0; i < nmove_then; i++)
            if (move_then[i].m == m && seen-- == 0) {
                memcpy(d->then, move_then[i].now, sizeof d->then);
                break;
            }
        nmove_now++;
    }
    draw_parts(m, world, 0);
}

void draw_grime(float mud, float wet, float radius, const float col[3])
{
    cbv.grime[0] = mud, cbv.grime[1] = wet, cbv.grime[2] = radius > 1 ? radius : 1;
    if (col)
        memcpy(cbv.grime_col, col, 12);
}

void draw_fade(float a)
{
    fade = a;
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_on, 0);          /* the sky before it left another one */
}

void draw_reflection(int tex) { env_tex = tex < ntex ? tex : -1; }

static void draw_loose(const draw_vertex *v, int nv, int tex, ID3D11PixelShader *with, ID3D11BlendState *blend)
{
    UINT stride = sizeof *v, off = 0;
    D3D11_MAPPED_SUBRESOURCE m;
    int i, again = 0;                                    /* the picture repeats (lightning) */
    for (; nv > DYN_MAX; v += DYN_MAX, nv -= DYN_MAX)
        draw_loose(v, DYN_MAX, tex, with, blend);
    if (tex >= ntex || nv < 3 || FAILED(ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)dyn, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
        return;
    memcpy(m.pData, v, sizeof *v * (size_t)nv);
    ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)dyn, 0);
    memset(cbv.world, 0, sizeof cbv.world);
    cbv.world[0] = cbv.world[5] = cbv.world[10] = cbv.world[15] = 1;
    cbv.flags[0] = tex >= 0 ? 1.0f : 0.0f, cbv.flags[1] = 0;
    ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
    ID3D11DeviceContext_PSSetShader(ctx, with, NULL, 0);
    for (i = 0; i < nv && !again; i++)
        again = v[i].uv[0] < -0.01f || v[i].uv[0] > 1.01f || v[i].uv[1] < -0.01f || v[i].uv[1] > 1.01f;
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, again ? &aniso : &linear_clamp);
    if (tex >= 0)
        ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &tex_srv[tex]);
    ID3D11DeviceContext_OMSetBlendState(ctx, blend, NULL, 0xffffffff);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_test, 0);
    ID3D11DeviceContext_RSSetState(ctx, rs_both);
    ID3D11DeviceContext_IASetVertexBuffers(ctx, 0, 1, &dyn, &stride, &off);
    ID3D11DeviceContext_Draw(ctx, (UINT)nv, 0);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &aniso);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_on, 0);
}

void draw_shadow(const draw_vertex *v, int nv, int tex)
{
    if (tex >= 0)
        draw_loose(v, nv, tex, shadow_ps, darken);
}

void draw_rain(const draw_vertex *v, int nv)
{
    draw_glow(v, nv, -1);
    if (into == &whole)
        rain_v = v, rain_n = nv;
}

void draw_glow(const draw_vertex *v, int nv, int tex)
{
    ID3D11ShaderResourceView *none = NULL;
    if (nv < 3)
        return;
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &into->rtv, into->dsv_look);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &into->depth_srv);
    draw_loose(v, nv, tex, samples > 1 ? glow_ms_ps : glow_ps, cover);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &none);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &into->rtv, into->dsv);
}

void draw_sky(const draw_mesh *m, float s)
{
    float w[12] = {0};
    if (!m)
        return;
    w[0] = w[4] = w[8] = s;
    memcpy(w + 9, cbv.eye, 12);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_test, 0);         /* only where nothing else was drawn */
    draw_parts(m, w, 1);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_on, 0);
}

static void whole_picture(ID3D11RenderTargetView *to, int w, int h, ID3D11PixelShader *with, ID3D11BlendState *blend, ID3D11ShaderResourceView *from)
{
    D3D11_VIEWPORT vp = {0, 0, (float)w, (float)h, 0, 1};
    ID3D11ShaderResourceView *none = NULL;
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &none);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &to, NULL);
    ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
    ID3D11DeviceContext_RSSetState(ctx, rs_both);
    ID3D11DeviceContext_OMSetBlendState(ctx, blend, NULL, 0xffffffff);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_off, 0);
    ID3D11DeviceContext_IASetInputLayout(ctx, NULL);
    ID3D11DeviceContext_VSSetShader(ctx, blit_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(ctx, with, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &linear_clamp);
    if (from)
        ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &from);
    ID3D11DeviceContext_Draw(ctx, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &none);
}

static void scene_again(void)                            /* after whole_picture */
{
    D3D11_VIEWPORT vp = {0, 0, (float)into->w, (float)into->h, 0, 1};
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &into->rtv, into->dsv);
    ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(ctx, layout);
    ID3D11DeviceContext_VSSetShader(ctx, vs, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &aniso);
    ID3D11DeviceContext_OMSetBlendState(ctx, NULL, NULL, 0xffffffff);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_on, 0);
}

void draw_corners(void)
{
    ID3D11ShaderResourceView *none = NULL;
    if (!want_corners || into != &whole || !into->depth_srv || !make_layer(&corner, (into->w + 1) / 2, (into->h + 1) / 2, DXGI_FORMAT_R16G16_FLOAT))
        return;
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &into->depth_srv);
    whole_picture(corner.rtv, corner.w, corner.h, samples > 1 ? corner_ms_ps : corner_ps, NULL, NULL);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &none);
    whole_picture(into->rtv, into->w, into->h, corner_put_ps, darken, corner.srv);
    scene_again();
}

void draw_air(void)
{
    ID3D11ShaderResourceView *none = NULL;
    if (!cbv.look[3] || into != &whole || !into->depth_srv || !make_layer(&airs, (into->w + 1) / 2, (into->h + 1) / 2, DXGI_FORMAT_R16G16B16A16_FLOAT))
        return;
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &into->depth_srv);
    whole_picture(airs.rtv, airs.w, airs.h, samples > 1 ? air_ms_ps : air_ps, NULL, NULL);
    if (cbv.vol[0] > 0 && make_layer(&airs2, airs.w, airs.h, DXGI_FORMAT_R16G16B16A16_FLOAT)) {   /* light in the room: blurred */
        whole_picture(airs2.rtv, airs2.w, airs2.h, samples > 1 ? room_x_ms_ps : room_x_ps, NULL, airs.srv);
        whole_picture(airs.rtv, airs.w, airs.h, samples > 1 ? room_y_ms_ps : room_y_ps, NULL, airs2.srv);
    }
    whole_picture(into->rtv, into->w, into->h, samples > 1 ? air_put_ms_ps : air_put_ps, cover, airs.srv);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &none);
    scene_again();
}

static void resolve(void)
{
    if (samples > 1)
        ID3D11DeviceContext_ResolveSubresource(ctx, (ID3D11Resource *)into->resolved, 0, (ID3D11Resource *)into->scene, 0, SCENE_FORMAT);
    else
        ID3D11DeviceContext_CopySubresourceRegion(ctx, (ID3D11Resource *)into->resolved, 0, 0, 0, 0, (ID3D11Resource *)into->scene, 0, NULL);
}

void draw_wet(const draw_mesh *m, float strength, float time)
{
    ID3D11ShaderResourceView *none = NULL;
    UINT stride = sizeof(draw_vertex), off = 0;
    int i;
    if (!m || into != &whole || !into->mips || !into->depth_srv || !into->dsv_look)
        return;
    resolve();
    ID3D11DeviceContext_GenerateMips(ctx, into->mips);
    memset(cbv.world, 0, sizeof cbv.world);
    cbv.world[0] = cbv.world[5] = cbv.world[10] = cbv.world[15] = 1;
    cbv.flags[0] = cbv.flags[1] = 0, cbv.rain[0] = strength, cbv.rain[2] = fmodf(time, 1000);
    ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &into->rtv, into->dsv_look);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &into->mips);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &into->depth_srv);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &linear_clamp);
    ID3D11DeviceContext_PSSetShader(ctx, samples > 1 ? wet_ms_ps : wet_ps, NULL, 0);
    ID3D11DeviceContext_OMSetBlendState(ctx, cover, NULL, 0xffffffff);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_test, 0);
    ID3D11DeviceContext_RSSetState(ctx, rs_cull);
    ID3D11DeviceContext_IASetVertexBuffers(ctx, 0, 1, &m->vb, &stride, &off);
    for (i = 0; i < m->nparts; i++)
        if (m->part[i].tex < 0 || m->part[i].tex >= ntex || !tex_holes[m->part[i].tex])
            ID3D11DeviceContext_Draw(ctx, (UINT)m->part[i].count, (UINT)m->part[i].first);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &none);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &none);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &aniso);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &into->rtv, into->dsv);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_on, 0);
}

void draw_lens(const draw_view *v, const float at[3], const draw_vertex *q, int nv, int tex)
{
    ID3D11ShaderResourceView *none = NULL;
    UINT stride = sizeof *q, off = 0;
    D3D11_MAPPED_SUBRESOURCE map;
    float c[4] = {0};
    int i;
    for (i = 0; i < 4; i++)
        c[i] = at[0] * cbv.viewproj[i] + at[1] * cbv.viewproj[4 + i] + at[2] * cbv.viewproj[8 + i] + cbv.viewproj[12 + i];
    if (into != &whole || !into->depth_srv || c[3] <= 0 || tex < 0 || tex >= ntex || nv < 3 || nv > DYN_MAX
        || FAILED(ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)dyn, 0, D3D11_MAP_WRITE_DISCARD, 0, &map)))
        return;
    memcpy(map.pData, q, sizeof *q * (size_t)nv);
    ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)dyn, 0);
    cbv.star[0] = c[0] / c[3] * 0.5f + 0.5f, cbv.star[1] = 0.5f - c[1] / c[3] * 0.5f;
    cbv.star[3] = 0.012f, cbv.star[2] = cbv.star[3] * into->h / into->w;
    ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &into->rtv, NULL);
    ID3D11DeviceContext_VSSetShader(ctx, samples > 1 ? lens_ms_vs : lens_vs, NULL, 0);
    ID3D11DeviceContext_VSSetShaderResources(ctx, 4, 1, &into->depth_srv);
    ID3D11DeviceContext_PSSetShader(ctx, lens_ps, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &linear_clamp);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &tex_srv[tex]);
    ID3D11DeviceContext_OMSetBlendState(ctx, cover, NULL, 0xffffffff);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_off, 0);
    ID3D11DeviceContext_RSSetState(ctx, rs_both);
    ID3D11DeviceContext_IASetVertexBuffers(ctx, 0, 1, &dyn, &stride, &off);
    ID3D11DeviceContext_Draw(ctx, (UINT)nv, 0);
    ID3D11DeviceContext_VSSetShaderResources(ctx, 4, 1, &none);
    ID3D11DeviceContext_VSSetShader(ctx, vs, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &aniso);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &into->rtv, into->dsv);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_on, 0);
}

#define MOTION_FORMAT DXGI_FORMAT_R16G16B16A16_FLOAT
static int motion_pass(void)                             /* the way of every pixel since the picture before: moves */
{
    ID3D11ShaderResourceView *none = NULL;
    UINT stride = sizeof(draw_vertex), off = 0;
    D3D11_VIEWPORT vp = {0, 0, (float)whole.w, (float)whole.h, 0, 1};
    float clear[4] = {0};
    int i, k, j;
    if (!whole.depth_srv || !make_layer(&moves, whole.w, whole.h, MOTION_FORMAT) || !make_layer(&obj, whole.w, whole.h, MOTION_FORMAT))
        return 0;
    if (obj_w != whole.w || obj_h != whole.h) {
        D3D11_TEXTURE2D_DESC d = {0};
        REL(obj_dsv);
        REL(obj_depth);
        d.Width = (UINT)whole.w, d.Height = (UINT)whole.h, d.MipLevels = d.ArraySize = 1, d.SampleDesc.Count = 1;
        d.Format = DXGI_FORMAT_D32_FLOAT, d.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        if (FAILED(ID3D11Device_CreateTexture2D(dev, &d, NULL, &obj_depth)) || FAILED(ID3D11Device_CreateDepthStencilView(dev, (ID3D11Resource *)obj_depth, NULL, &obj_dsv)))
            return 0;
        obj_w = whole.w, obj_h = whole.h;
    }
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &obj.rtv, obj_dsv);
    ID3D11DeviceContext_ClearRenderTargetView(ctx, obj.rtv, clear);
    ID3D11DeviceContext_ClearDepthStencilView(ctx, obj_dsv, D3D11_CLEAR_DEPTH, 0.0f, 0);
    if (nmove_now) {                                     /* cars and wheels: their own way */
        ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
        ID3D11DeviceContext_IASetInputLayout(ctx, layout);
        ID3D11DeviceContext_IASetPrimitiveTopology(ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11DeviceContext_VSSetShader(ctx, move_vs, NULL, 0);
        ID3D11DeviceContext_PSSetShader(ctx, move_ps, NULL, 0);
        ID3D11DeviceContext_VSSetConstantBuffers(ctx, 0, 1, &cb);
        ID3D11DeviceContext_OMSetBlendState(ctx, NULL, NULL, 0xffffffff);
        ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_on, 0);
        ID3D11DeviceContext_RSSetState(ctx, rs_both);
        for (k = 0; k < nmove_now; k++) {
            const moving *a = &move_now[k];
            memset(cbv.world, 0, sizeof cbv.world), memset(cbv.world_before, 0, sizeof cbv.world_before);
            for (i = 0; i < 4; i++)
                memcpy(cbv.world + 4 * i, a->now + 3 * i, 12), memcpy(cbv.world_before + 4 * i, a->then + 3 * i, 12);
            cbv.world[15] = cbv.world_before[15] = 1;
            ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
            ID3D11DeviceContext_IASetVertexBuffers(ctx, 0, 1, &a->m->vb, &stride, &off);
            for (j = 0; j < a->m->nparts; j++)
                ID3D11DeviceContext_Draw(ctx, (UINT)a->m->part[j].count, (UINT)a->m->part[j].first);
        }
    }
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &whole.depth_srv);
    if (want_calm && rain_n >= 3) {                      /* rain: new in every picture, the pictures before do not hold it */
        float keep[16];
        memcpy(keep, cbv.world, sizeof keep);
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &obj.rtv, NULL);
        ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
        ID3D11DeviceContext_IASetInputLayout(ctx, layout);
        ID3D11DeviceContext_IASetPrimitiveTopology(ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11DeviceContext_VSSetShader(ctx, vs, NULL, 0);
        draw_loose(rain_v, rain_n, -1, mark_ps, mark_state);
        memcpy(cbv.world, keep, sizeof keep);
    }
    rain_n = 0;
    ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    whole_picture(moves.rtv, moves.w, moves.h, samples > 1 ? motion_ms_ps : motion_ps, NULL, obj.srv);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &none);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);       /* read from now on */
    return 1;
}

static ID3D11ShaderResourceView *calm_pass(ID3D11ShaderResourceView *src)        /* mixed with the pictures before */
{
    layer *out = &history[history_at], *prev = &history[1 - history_at];
    ID3D11ShaderResourceView *none = NULL;
    void *was[2] = {out->tex, prev->tex};
    if (!make_layer(out, whole.w, whole.h, MOTION_FORMAT) || !make_layer(prev, whole.w, whole.h, MOTION_FORMAT))
        return src;
    if (was[0] != (void *)out->tex || was[1] != (void *)prev->tex)
        history_ok = 0;
    cbv.calm2[0] = history_ok ? 0.0f : 1.0f;
    ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 9, 1, &moves.srv);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 10, 1, &prev->srv);
    whole_picture(out->rtv, out->w, out->h, calm_ps, NULL, src);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 10, 1, &none);
    history_ok = 1, history_at ^= 1;
    if (make_layer(&sharpened, out->w, out->h, MOTION_FORMAT))
        whole_picture(sharpened.rtv, sharpened.w, sharpened.h, sharpen_ps, NULL, out->srv);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 9, 1, &none);
    return sharpened.srv ? sharpened.srv : out->srv;
}

static ID3D11ShaderResourceView *blur_pass(ID3D11ShaderResourceView *src)        /* smeared along the way */
{
    ID3D11ShaderResourceView *none = NULL;
    if (cbv.calm[2] <= 0 || !make_layer(&tiles, (whole.w + 15) / 16, (whole.h + 15) / 16, MOTION_FORMAT) || !make_layer(&blurred, whole.w, whole.h, MOTION_FORMAT))
        return src;
    ID3D11DeviceContext_PSSetShaderResources(ctx, 9, 1, &moves.srv);
    whole_picture(tiles.rtv, tiles.w, tiles.h, tile_ps, NULL, NULL);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 11, 1, &tiles.srv);
    whole_picture(blurred.rtv, blurred.w, blurred.h, blur_ps, NULL, src);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 9, 1, &none);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 11, 1, &none);
    return blurred.srv;
}

static int make_glow(ID3D11ShaderResourceView *src)      /* into glows[0] */
{
    int i, w = win_w, h = win_h;
    for (i = 0; i < GLOWS; i++) {
        w = (w + 1) / 2, h = (h + 1) / 2;
        if (!make_layer(&glows[i], w, h, DXGI_FORMAT_R11G11B10_FLOAT))
            return 0;
    }
    whole_picture(glows[0].rtv, glows[0].w, glows[0].h, bright_ps, NULL, src);
    for (i = 1; i < GLOWS; i++)
        whole_picture(glows[i].rtv, glows[i].w, glows[i].h, down_ps, NULL, glows[i - 1].srv);
    for (i = GLOWS - 1; i > 0; i--)
        whole_picture(glows[i - 1].rtv, glows[i - 1].w, glows[i - 1].h, up_ps, plus, glows[i].srv);
    return 1;
}

void draw_heat_set(int on) { want_heat = on; }
void draw_relief(float strength) { cbv.heatcam[3] = strength; }

void draw_heat(float ground, float time)
{
    heat_far = ground, heat_time = time;
}

void draw_hot(const float pos[3], float size, float strength)   /* a place of hot air in the main picture */
{
    const draw_view *v = &heat_view;
    float r[3], z, x, y, ty = v->tan_y > 0 ? v->tan_y : 1, tx = ty * whole.w / (whole.h > 0 ? whole.h : 1);
    int k;
    if (!want_heat || into != &whole || nhot >= DRAW_HOT || strength <= 0)
        return;
    for (k = 0; k < 3; k++)
        r[k] = pos[k] - v->eye[k];
    z = r[0] * v->fwd[0] + r[1] * v->fwd[1] + r[2] * v->fwd[2];
    if (z < v->znear * 2)
        return;
    x = (r[0] * v->right[0] + r[1] * v->right[1] + r[2] * v->right[2]) / (z * tx);
    y = (r[0] * v->up[0] + r[1] * v->up[1] + r[2] * v->up[2]) / (z * ty);
    if (fabsf(x) > 1.5f || fabsf(y) > 1.5f)
        return;
    cbv.hot[2 * nhot][0] = x * 0.5f + 0.5f, cbv.hot[2 * nhot][1] = 0.5f - y * 0.5f, cbv.hot[2 * nhot][2] = size / (z * ty * 2), cbv.hot[2 * nhot][3] = z;
    cbv.hot[2 * nhot + 1][0] = strength;
    nhot++;
}

static ID3D11ShaderResourceView *heat_pass(ID3D11ShaderResourceView *src)
{
    ID3D11ShaderResourceView *none = NULL;
    if (!want_heat || (heat_far <= 0 && !nhot) || !whole.depth_srv || !heat_ps || !heat_ms_ps || !make_layer(&heated, whole.w, whole.h, MOTION_FORMAT))
        return src;
    cbv.heat[0] = heat_far, cbv.heat[1] = heat_time, cbv.heat[2] = (float)nhot, cbv.heat[3] = (float)whole.w / (whole.h > 0 ? whole.h : 1);
    ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &whole.depth_srv);
    whole_picture(heated.rtv, heated.w, heated.h, samples > 1 ? heat_ms_ps : heat_ps, NULL, src);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &none);
    return heated.srv;
}

void draw_cinema(float sharp, float blur, const float tint[3], float vignette)
{
    cine_set[0] = sharp, cine_set[1] = blur, cine_set[2] = vignette;
    cine_set[4] = tint ? tint[0] : 1, cine_set[5] = tint ? tint[1] : 1, cine_set[6] = tint ? tint[2] : 1;
}

static ID3D11ShaderResourceView *cine_pass(ID3D11ShaderResourceView *src)
{
    ID3D11ShaderResourceView *none = NULL;
    if ((cine_set[1] <= 0 && cine_set[2] <= 0) || !whole.depth_srv || !cine_ps || !cine_ms_ps || !make_layer(&filmed, whole.w, whole.h, MOTION_FORMAT))
        return src;
    memcpy(cbv.cine, cine_set, 16), memcpy(cbv.cine_tint, cine_set + 4, 16);
    ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &whole.depth_srv);
    whole_picture(filmed.rtv, filmed.w, filmed.h, samples > 1 ? cine_ms_ps : cine_ps, NULL, src);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 4, 1, &none);
    return filmed.srv;
}

void draw_finish(void)
{
    D3D11_VIEWPORT vp = {0, 0, (float)win_w, (float)win_h, 0, 1};
    ID3D11ShaderResourceView *none = NULL, *src = whole.srv;
    int glowing;
    resolve();
    if (into == &mirror) {
        into = &whole;
        return;
    }
    if (recording && motion_pass()) {
        if (want_calm)
            src = calm_pass(src);
        if (want_blur)
            src = blur_pass(src);
    }
    src = heat_pass(src), nhot = 0;
    src = cine_pass(src), cine_set[1] = cine_set[2] = 0;        /* asked for again every picture */
    if (recording) {                                     /* for the next picture */
        memcpy(then_viewproj, cbv.unshifted, sizeof then_viewproj);
        memcpy(move_then, move_now, sizeof *move_now * (size_t)nmove_now);
        nmove_then = nmove_now, then_ok = 1, recording = 0;
    } else
        then_ok = 0;
    cbv.eyes[3] = 0;
    if (eye_open > 0 && make_layer(&eyelevel[0], 1, 1, DXGI_FORMAT_R32_FLOAT) && make_layer(&eyelevel[1], 1, 1, DXGI_FORMAT_R32_FLOAT)) {
        layer *to = &eyelevel[eye_at], *was = &eyelevel[1 - eye_at];
        cbv.eyes[0] = 1 - expf(-eye_since / 1.5f), cbv.eyes[1] = 1 - expf(-eye_since / 0.4f), cbv.eyes[2] = eye_ok ? 0.0f : 1.0f;
        ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
        ID3D11DeviceContext_PSSetShaderResources(ctx, 1, 1, &was->srv);
        whole_picture(to->rtv, 1, 1, eye_ps, NULL, src);
        ID3D11DeviceContext_PSSetShaderResources(ctx, 1, 1, &none);
        ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
        ID3D11DeviceContext_PSSetShaderResources(ctx, 12, 1, &to->srv);
        cbv.eyes[3] = eye_open, eye_ok = 1, eye_at ^= 1;
        ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
    } else
        eye_ok = 0;
    glowing = want_glow && make_glow(src);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &out_rtv, NULL);       /* first: the glow was the target, as one it cannot be read */
    ID3D11DeviceContext_PSSetShaderResources(ctx, 1, 1, glowing ? &glows[0].srv : &none);
    ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
    ID3D11DeviceContext_RSSetState(ctx, rs_both);
    ID3D11DeviceContext_OMSetBlendState(ctx, NULL, NULL, 0xffffffff);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_off, 0);
    ID3D11DeviceContext_IASetInputLayout(ctx, NULL);
    ID3D11DeviceContext_VSSetShader(ctx, blit_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(ctx, blit_ps, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &linear_clamp);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &src);
    ID3D11DeviceContext_Draw(ctx, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &none);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 1, 1, &none);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 12, 1, &none);
}

void draw_ui(const draw_vertex *v, int nv, int tex)      /* after draw_finish: the window is the target */
{
    UINT stride = sizeof *v, off = 0;
    D3D11_MAPPED_SUBRESOURCE m;
    ID3D11ShaderResourceView *pic = tex == DRAW_MIRROR ? mirror.srv : tex >= 0 && tex < ntex ? tex_srv[tex] : NULL, *none = NULL;
    if (tex >= ntex || nv < 3 || nv > DYN_MAX || (tex == DRAW_MIRROR && !pic) || FAILED(ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)dyn, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
        return;
    memcpy(m.pData, v, sizeof *v * (size_t)nv);
    ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)dyn, 0);
    cbv.flags[0] = pic ? 1.0f : 0.0f;
    ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)cb, 0, NULL, &cbv, 0, 0);
    ID3D11DeviceContext_IASetInputLayout(ctx, layout);
    ID3D11DeviceContext_IASetVertexBuffers(ctx, 0, 1, &dyn, &stride, &off);
    ID3D11DeviceContext_VSSetShader(ctx, ui_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(ctx, ui_ps, NULL, 0);
    ID3D11DeviceContext_OMSetBlendState(ctx, cover, NULL, 0xffffffff);
    if (pic)
        ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &pic);
    ID3D11DeviceContext_Draw(ctx, (UINT)nv, 0);
    if (tex == DRAW_MIRROR)                              /* the next scene is drawn into it again */
        ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &none);
}

/* the card's own clock around each picture, read some pictures later so that nothing waits for it */
enum { CLOCKS = 4 };
static ID3D11Query *clock_all[CLOCKS], *clock_from[CLOCKS], *clock_to[CLOCKS];
static int clock_at, clock_open;
static float gpu_ms = -1;
void draw_frame_start(void)
{
    int k = clock_at % CLOCKS, i;
    if (clock_open || !dev)
        return;
    if (!clock_all[0]) {
        D3D11_QUERY_DESC q = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0}, t = {D3D11_QUERY_TIMESTAMP, 0};
        for (i = 0; i < CLOCKS; i++)
            if (FAILED(ID3D11Device_CreateQuery(dev, &q, &clock_all[i])) || FAILED(ID3D11Device_CreateQuery(dev, &t, &clock_from[i])) || FAILED(ID3D11Device_CreateQuery(dev, &t, &clock_to[i])))
                return;
    }
    ID3D11DeviceContext_Begin(ctx, (ID3D11Asynchronous *)clock_all[k]);
    ID3D11DeviceContext_End(ctx, (ID3D11Asynchronous *)clock_from[k]);
    clock_open = 1;
}
static void clock_stop(void)
{
    int k = clock_at % CLOCKS, old = (clock_at + 1) % CLOCKS;
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d;
    UINT64 a, b;
    if (!clock_open)
        return;
    ID3D11DeviceContext_End(ctx, (ID3D11Asynchronous *)clock_to[k]);
    ID3D11DeviceContext_End(ctx, (ID3D11Asynchronous *)clock_all[k]);
    clock_open = 0, clock_at++;
    if (clock_at > CLOCKS && ID3D11DeviceContext_GetData(ctx, (ID3D11Asynchronous *)clock_all[old], &d, sizeof d, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && !d.Disjoint && d.Frequency
        && ID3D11DeviceContext_GetData(ctx, (ID3D11Asynchronous *)clock_from[old], &a, sizeof a, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK
        && ID3D11DeviceContext_GetData(ctx, (ID3D11Asynchronous *)clock_to[old], &b, sizeof b, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK)
        gpu_ms = (float)((double)(b - a) * 1000 / (double)d.Frequency);
}
float draw_gpu_ms(void) { return gpu_ms; }

int draw_refresh(void)
{
    IDXGIOutput *o = NULL;
    DXGI_OUTPUT_DESC d;
    DEVMODEW m = {0};
    int hz = 0;
    m.dmSize = sizeof m;
    if (swap && SUCCEEDED(IDXGISwapChain_GetContainingOutput(swap, &o))) {
        if (SUCCEEDED(IDXGIOutput_GetDesc(o, &d)) && EnumDisplaySettingsW(d.DeviceName, ENUM_CURRENT_SETTINGS, &m))
            hz = (int)m.dmDisplayFrequency;
        IDXGIOutput_Release(o);
    }
    return hz;
}

void draw_present(int vsync)
{
    clock_stop();
    if (swap)
    {
        static HRESULT last;
        HRESULT hr = IDXGISwapChain_Present(swap, vsync ? 1 : 0, 0);
        if (FAILED(hr) && hr != last)
            log_line("picture not shown: %08lx, graphics card says %08lx", (unsigned long)hr, (unsigned long)ID3D11Device_GetDeviceRemovedReason(dev));
        last = hr;
    }
}

int draw_read(uint8_t *rgba, int w, int h)
{
    D3D11_TEXTURE2D_DESC d;
    D3D11_MAPPED_SUBRESOURCE m;
    ID3D11Texture2D *t = NULL;
    int y, ok = 0;
    if (w != win_w || h != win_h)
        return 0;
    ID3D11Texture2D_GetDesc(out_tex, &d);
    d.Usage = D3D11_USAGE_STAGING, d.BindFlags = 0, d.CPUAccessFlags = D3D11_CPU_ACCESS_READ, d.MiscFlags = 0;
    if (FAILED(ID3D11Device_CreateTexture2D(dev, &d, NULL, &t)))
        return 0;
    ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)t, (ID3D11Resource *)out_tex);
    if (SUCCEEDED(ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)t, 0, D3D11_MAP_READ, 0, &m))) {
        for (y = 0; y < h; y++)
            memcpy(rgba + (size_t)y * w * 4, (uint8_t *)m.pData + (size_t)y * m.RowPitch, (size_t)w * 4);
        ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)t, 0);
        ok = 1;
    }
    REL(t);
    return ok;
}
