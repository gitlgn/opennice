/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * Direct3D 11 drawing: multisampled scene at a free render scale, then scaled to the window. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include "draw.h"
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DYN_MAX 12288
#define REL(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

struct draw_mesh { ID3D11Buffer *vb; draw_part *part; int nparts; };

typedef struct {
    float viewproj[16], world[16];
    float sun[4];                /* xyz, scale */
    float eye[4];                /* xyz, ambient */
    float fog[4];                /* rgb, density */
    float flags[4];              /* x: textured, y: sky, z: reflection picture set, w: night */
    float tint[4];               /* xyz, number of lamps */
    float sky[4];
    struct { float pos[4], right[4], up[4], fwd[4]; } lamp[DRAW_LAMPS];
} cbuf;

static ID3D11Device *dev;
static ID3D11DeviceContext *ctx;
static IDXGISwapChain *swap;
typedef struct {
    int w, h;                    /* 0 = not there */
    ID3D11Texture2D *scene, *resolved, *depth;
    ID3D11RenderTargetView *rtv;
    ID3D11DepthStencilView *dsv;
    ID3D11ShaderResourceView *srv;
} target;
static target whole, mirror, *into = &whole;             /* the scene; the picture for the rear-view mirror */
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
static ID3D11BlendState *a2c, *darken, *cover;
static int env_tex = -1, ntex, captex, win_w, win_h, ren_w, ren_h, samples;
static float scale = 1.0f;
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
    "  float4 sun; float4 eye; float4 fog; float4 flags; float4 tint; float4 sky; float4 lamp[32]; };\n"
    "Texture2D tex : register(t0); Texture2D env : register(t1); SamplerState smp : register(s0);\n"
    "struct VI { float3 pos : P; float3 n : N; float2 uv : T; float3 col : C; float4 m : M; float s : S; };\n"
    "struct VO { float4 pos : SV_Position; float2 uv : T; float3 col : C; float4 m : M; float3 w : W; float3 n : N; float s : S; };\n"
    "VO vs(VI i) { VO o;\n"
    "  if (i.m.w > 3.5) { float2 f = normalize(i.pos.xz - eye.xz + float2(0, 0.001));\n"
    "    i.pos += float3(f.y * i.n.x + f.x * i.n.z, i.n.y, f.y * i.n.z - f.x * i.n.x); i.n = 0; }\n"
    "  float4 w = mul(float4(i.pos, 1), world); o.w = w.xyz; o.m = i.m; o.s = i.s;\n"
    "  o.pos = mul(w, viewproj); o.uv = i.uv; o.col = i.col; o.n = mul(i.n, (float3x3)world);\n"
    "  if (flags.y > 0.5) o.pos.z = 0;\n"
    "  return o; }\n"
    /* light and shine as n2_arc 0x41902d..0x4193be and 0x4198b4, but per pixel; the original turns the
     * reflected ray by the camera twice, here the reflection stays fixed to the world */
    /* headlights as the vertex light of 0x417dc0: a cone that starts 100 behind the car and ends 600 in front of
     * it; here for every car, per pixel, and fading out evenly behind the lamps (the original jumps there) */
    "float lamps(float3 p) { float sum = 0;\n"
    "  for (int k = 0; k < (int)tint.w; k++) { float3 d = p - lamp[4 * k].xyz;\n"
    "    float z = dot(d, lamp[4 * k + 3].xyz), x = abs(dot(d, lamp[4 * k + 1].xyz)), y = abs(dot(d, lamp[4 * k + 2].xyz));\n"
    "    if (z > -100 && z < 600) sum += max(1 - x / (z + 100), 0) * max(1 - 2 * y / (z + 100), 0) * (z < 0 ? 2 + z / 50 : 2 - z / 300); }\n"
    "  return sum; }\n"
    "float clear_air(float3 p) { float f = 1 - saturate((distance(p, eye.xyz) - 15) * fog.w); return f * f * f; }\n"
    "float4 shade(VO i, bool holes) { float4 c = float4(i.col, 1);\n"
    "  if (flags.x > 0.5) c = tex.Sample(smp, i.uv);\n"
    "  if (holes) {\n"
    "    c.a = saturate((c.a - 0.5) / max(fwidth(c.a), 0.0001) + 0.5); clip(c.a - 0.02); }\n"
    "  if (flags.y > 0.5) { c.rgb = lerp(fog.rgb, c.rgb * sky.rgb, clear_air(i.w)); return c; }\n"
    "  float l2 = dot(i.n, i.n); float3 n = l2 > 0 ? i.n / sqrt(l2) : i.n, add = 0;\n"
    "  float s = dot(n, sun.xyz), L, dim = flags.w > 0.5 ? 0.1 : 1, sk = sun.w * dim;\n"
    "  if (i.m.w < 0.5) L = (s < 0 ? -0.3 * s : s) * sk + eye.w;\n"
    "  else if (i.m.w < 1.5) L = i.m.z * dim;\n"
    "  else if (i.m.w < 2.5) L = saturate(s) * i.m.z * sk + eye.w;\n"
    "  else if (i.m.w > 3.5) L = (i.m.z * sun.w + eye.w) * 0.71 * dim;\n"
    "  else L = (s < 0 ? -0.1 * s : s) * i.m.z * sk + eye.w;\n"
    "  L += lamps(i.w);\n"
    "  float3 r = reflect(normalize(i.w - eye.xyz), n);\n"
    "  if (i.s > 0.5 && i.s < 2.5 && flags.w < 0.5 && fog.w == 0) { float h = max(dot(r, sun.xyz), 0);\n"
    "    L = min(0.4 * L + 0.6 * (h * h * sun.w * i.m.z + 0.5 * eye.w), 1); add = pow(max(h - 0.75, 0) * 4, 3); }\n"
    "  L = i.s > 2.5 && flags.w > 0.5 ? 1 : saturate(i.m.x * saturate(L) + i.m.y);\n"
    "  if (i.s > 1.5 && i.s < 2.5 && flags.z > 0.5) { float k = 0.5 * sqrt(max(2 - 2 * r.y, 0));\n"
    "    add += env.Sample(smp, 0.5 - k * r.xz).rgb * (0.025 + 0.15 * L); }\n"
    "  c.rgb = saturate(c.rgb * L + add) * tint.rgb;\n"
    "  if (fog.w > 0) c.rgb = lerp(fog.rgb, c.rgb, clear_air(i.w));\n"
    "  return c; }\n"
    /* faces without holes get their own shader: only then can the card skip hidden pixels */
    "[earlydepthstencil] float4 ps(VO i) : SV_Target { return float4(shade(i, false).rgb, 1); }\n"
    "float4 hps(VO i) : SV_Target { return shade(i, true); }\n"
    "float4 sps(VO i) : SV_Target { return float4(tex.Sample(smp, i.uv).aaa * i.m.y, 1); }\n"
    "float4 gps(VO i) : SV_Target { float4 t = flags.x > 0.5 ? tex.Sample(smp, i.uv) : 1; float k = clear_air(i.w);\n"
    "  if (i.m.y > 0.5) return float4(t.rgb * t.a * i.col * (i.m.x * k), 0);\n"
    "  return float4(lerp(fog.rgb, i.col * tint.rgb, k), 1) * (t.a * i.m.x); }\n"
    "VO uvs(VI i) { VO o = (VO)0; o.pos = float4(i.pos.xy, 0, 1); o.uv = i.uv; o.col = i.col; o.m = i.m; return o; }\n"
    "float4 ups(VO i) : SV_Target { float4 t = flags.x > 0.5 ? tex.Sample(smp, i.uv) : 1; float a = t.a * i.m.x;\n"
    "  return float4(saturate(t.rgb * i.col) * a, a); }\n"
    "struct BO { float4 pos : SV_Position; float2 uv : T; };\n"
    "BO bvs(uint id : SV_VertexID) { BO o; o.uv = float2((id << 1) & 2, id & 2);\n"
    "  o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
    "float4 bps(BO i) : SV_Target { return float4(tex.Sample(smp, i.uv).rgb, 1); }\n";

static ID3DBlob *compile(const char *entry, const char *target)
{
    ID3DBlob *code = NULL, *msg = NULL;
    HRESULT hr = D3DCompile(hlsl, sizeof hlsl - 1, "opennice2", NULL, NULL, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &msg);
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
    r.FillMode = D3D11_FILL_SOLID, r.CullMode = D3D11_CULL_BACK, r.DepthClipEnable = TRUE, r.MultisampleEnable = samples > 1;
    ID3D11Device_CreateRasterizerState(dev, &r, &rs_cull);
    r.CullMode = D3D11_CULL_NONE;
    ID3D11Device_CreateRasterizerState(dev, &r, &rs_both);
    /* reversed depth (1 = near): keeps precision over a whole track */
    z.DepthEnable = TRUE, z.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, z.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    ID3D11Device_CreateDepthStencilState(dev, &z, &ds_on);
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
    z.DepthEnable = TRUE, z.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    ID3D11Device_CreateDepthStencilState(dev, &z, &ds_test);
    d.ByteWidth = DYN_MAX * sizeof(draw_vertex), d.Usage = D3D11_USAGE_DYNAMIC, d.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ID3D11Device_CreateBuffer(dev, &d, NULL, &dyn);
    return cover && darken && ds_test && dyn && cb && aniso && linear_clamp && rs_cull && rs_both && ds_on && ds_off && a2c ? 1 : fail("state objects", E_FAIL);
}

static void drop_states(void)
{
    REL(dyn);
    REL(darken);
    REL(cover);
    REL(ds_test);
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
    REL(t->srv);
    REL(t->rtv);
    REL(t->scene);
    REL(t->resolved);
    REL(t->depth);
    t->w = t->h = 0;
}

static void drop_targets(void)
{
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
    d.MipLevels = d.ArraySize = 1, d.SampleDesc.Count = 1, d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.Width = (UINT)w, d.Height = (UINT)h, d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ID3D11Device_CreateTexture2D(dev, &d, NULL, &t->resolved);
    d.SampleDesc.Count = (UINT)samples, d.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Device_CreateTexture2D(dev, &d, NULL, &t->scene);
    d.Format = DXGI_FORMAT_D32_FLOAT, d.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ID3D11Device_CreateTexture2D(dev, &d, NULL, &t->depth);
    if (t->resolved && t->scene && t->depth) {
        ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)t->resolved, NULL, &t->srv);
        ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)t->scene, NULL, &t->rtv);
        ID3D11Device_CreateDepthStencilView(dev, (ID3D11Resource *)t->depth, NULL, &t->dsv);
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
        if (SUCCEEDED(ID3D11Device_CheckMultisampleQualityLevels(dev, DXGI_FORMAT_R8G8B8A8_UNORM, (UINT)samples, &q)) && q)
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
    pick_samples(want_samples);
    vs = make_vs("vs", 1);
    blit_vs = make_vs("bvs", 0);
    ps = make_ps("ps");
    holes_ps = make_ps("hps");
    blit_ps = make_ps("bps");
    shadow_ps = make_ps("sps");
    glow_ps = make_ps("gps");
    ui_vs = make_vs("uvs", 0);
    ui_ps = make_ps("ups");
    if (!vs || !blit_vs || !ps || !holes_ps || !blit_ps || !shadow_ps || !glow_ps || !ui_vs || !ui_ps || !layout)
        return err[0] ? 0 : fail("shader creation", E_FAIL);
    return make_targets() && make_states();
}

void draw_quit(void)
{
    int i;
    drop_targets();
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
    cbv.flags[2] = env_tex >= 0 ? 1.0f : 0.0f;
    if (env_tex >= 0)
        ID3D11DeviceContext_PSSetShaderResources(ctx, 1, 1, &tex_srv[env_tex]);
    memcpy(cbv.sun, v->sun, 12), cbv.sun[3] = v->sun_scale;
    memcpy(cbv.eye, v->eye, 12), cbv.eye[3] = v->ambient;
    memcpy(cbv.fog, v->fog_color, 12), cbv.fog[3] = v->fog_density;
    memcpy(cbv.tint, v->tint, 12), cbv.tint[3] = (float)v->nlamps;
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
    ID3D11DeviceContext_RSSetState(ctx, mirrored || sky ? rs_both : rs_cull);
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
            ID3D11DeviceContext_PSSetShader(ctx, holes ? holes_ps : ps, NULL, 0);
            ID3D11DeviceContext_OMSetBlendState(ctx, holes ? a2c : NULL, NULL, 0xffffffff);
            last_holes = holes;
        }
        if (textured)
            ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &tex_srv[t]);
        ID3D11DeviceContext_Draw(ctx, (UINT)m->part[i].count, (UINT)m->part[i].first);
    }
}

void draw_mesh_draw(const draw_mesh *m, const float world[12])
{
    if (m)
        draw_parts(m, world, 0);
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

void draw_glow(const draw_vertex *v, int nv, int tex) { draw_loose(v, nv, tex, glow_ps, cover); }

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

void draw_finish(void)
{
    D3D11_VIEWPORT vp = {0, 0, (float)win_w, (float)win_h, 0, 1};
    ID3D11ShaderResourceView *none = NULL;
    if (samples > 1)
        ID3D11DeviceContext_ResolveSubresource(ctx, (ID3D11Resource *)into->resolved, 0, (ID3D11Resource *)into->scene, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
    else
        ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)into->resolved, (ID3D11Resource *)into->scene);
    if (into == &mirror) {
        into = &whole;
        return;
    }
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &out_rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(ctx, 1, &vp);
    ID3D11DeviceContext_RSSetState(ctx, rs_both);
    ID3D11DeviceContext_OMSetBlendState(ctx, NULL, NULL, 0xffffffff);
    ID3D11DeviceContext_OMSetDepthStencilState(ctx, ds_off, 0);
    ID3D11DeviceContext_IASetInputLayout(ctx, NULL);
    ID3D11DeviceContext_VSSetShader(ctx, blit_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(ctx, blit_ps, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(ctx, 0, 1, &linear_clamp);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &whole.srv);
    ID3D11DeviceContext_Draw(ctx, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(ctx, 0, 1, &none);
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

void draw_present(int vsync)
{
    if (swap)
        IDXGISwapChain_Present(swap, vsync ? 1 : 0, 0);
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
