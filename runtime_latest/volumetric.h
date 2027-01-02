// Volumetric lighting: the air in the stadium is lit. Used by render.cpp only.
// Personal project; not for redistribution.
//
// Just before the tone mapping (PS 609EE242) the scene is finished, in linear HDR, and the game has copied its depth. For every second pixel a
// ray is followed from the camera to what is seen there, and the light that haze would send back from each step is added up:
//   - at night and under a roof, from the stadium's own lamps: the game draws a glare sprite for each (VS BBDCDEED, 32 bytes per corner: place,
//     size, direction away from the beam), which says where they hang and where they point. Lamps close together are one light here.
//   - by day, from the sun. The game's map of the stadium's shadow on the field (slot 2 of the field's shader, alpha) is followed up along the
//     sun's rays, so the beams end where the shadow of the stands does. When the sun is in view, rays also spread from it around what hides it.
// The result is smoothed along surfaces of the same depth and added to the scene, so exposure and colour grading treat it like the rest.
#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace volumetric
{
struct Lamp { float place[3], power; float aim[3], seed; };             // power: how many lamps are in it
constexpr int kLamps = 24;
struct Constants
{
    float right[4], up[4], back[4];     // rows of the camera's matrix: world = row . (view, 1)
    float lens[4];                      // projection: x, y, and the two numbers of the depth
    float sun[4];                       // direction to it, strength
    float sunColor[4];                  // .w: haze
    float lampColor[4];                 // .w: seconds
    float sunAt[4];                     // the sun on the picture (uv), how much of it is in view, aspect ratio
    float size[4];                      // of the small picture, and of one pixel of it
    uint32_t lamps, shade; float most, pad;       // most: the haze comes near this brightness, but never gets past it
    Lamp lamp[kLamps];
};
struct Scene
{
    ID3D11ShaderResourceView* depth; ID3D11ShaderResourceView* color; ID3D11RenderTargetView* target; uint32_t width, height; ID3D11ShaderResourceView* shade;
};

inline const char* const kCode = R"(
cbuffer Volume : register(b0)
{
    float4 Right, Up, Back, Lens, Sun, SunColor, LampColor, SunAt, Size; uint Lamps, Shade; float Most, Pad;
    struct { float3 place; float power; float3 aim; float seed; } Lamp[24];
};
Texture2D<float4> Depth : register(t0); Texture2D<float4> Color : register(t1); Texture2D<float4> ShadeMap : register(t2); Texture2D<float4> Haze : register(t3);
SamplerState Smooth : register(s0); SamplerState Exact : register(s1);
struct P { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
P vs(uint id : SV_VertexID) { P o; float2 t = float2((id << 1) & 2, id & 2); o.uv = t; o.pos = float4(t * float2(2, -2) + float2(-1, 1), 0, 1); return o; }

float Hash(float3 p) { p = frac(p * 0.3183099f + 0.1f); p *= 17.0f; return frac(p.x * p.y * p.z * (p.x + p.y + p.z)); }
float Noise(float3 x)
{
    float3 i = floor(x), f = frac(x); f = f * f * (3 - 2 * f);
    return lerp(lerp(lerp(Hash(i), Hash(i + float3(1,0,0)), f.x), lerp(Hash(i + float3(0,1,0)), Hash(i + float3(1,1,0)), f.x), f.y),
                lerp(lerp(Hash(i + float3(0,0,1)), Hash(i + float3(1,0,1)), f.x), lerp(Hash(i + float3(0,1,1)), Hash(i + float3(1,1,1)), f.x), f.y), f.z);
}
float Stripe(float x) { float i = floor(x), f = frac(x); f = f * f * (3 - 2 * f); return lerp(frac(sin(i * 12.9898f) * 43758.5453f), frac(sin((i + 1) * 12.9898f) * 43758.5453f), f); }
float Phase(float c, float g) { float d = 1 + g * g - 2 * g * c; return (1 - g * g) / (d * sqrt(d)); }   // 1 for g = 0
float Distance(float2 uv) { float z = Depth.SampleLevel(Exact, uv, 0).x; return clamp(Lens.w / min(z + Lens.z, -1e-6f), 0.05f, 20000.0f); }

static const float kFar = 260.0f; static const int kSteps = 20;
float4 march(P i) : SV_Target
{
    float far = Distance(i.uv);
    float3 view = float3((i.uv * float2(2, -2) + float2(-1, 1)) / Lens.xy, -1);
    float3 ray = float3(dot(Right.xyz, view), dot(Up.xyz, view), dot(Back.xyz, view)), eye = float3(Right.w, Up.w, Back.w);
    float stretch = length(ray); float3 dir = ray / stretch;
    static const float kOrder[16] = { 0,8,2,10, 12,4,14,6, 3,11,1,9, 15,7,13,5 };
    uint2 px = uint2(i.pos.xy) & 3; float jitter = (kOrder[px.y * 4 + px.x] + 0.5f) / 16;
    float span = min(far, kFar / stretch), part = span / kSteps * stretch;
    float sunny = Sun.w * Phase(dot(dir, Sun.xyz), 0.55f);
    float3 sum = 0; float clear = 1;
    [loop] for (int k = 0; k < kSteps; k++)
    {
        float3 p = eye + ray * (span * (k + jitter) / kSteps);
        float thick = SunColor.w * exp(-max(p.y, 0) / 70.0f) * (0.55f + 0.9f * Noise(p * 0.045f + float3(LampColor.w * 0.05f, 0, LampColor.w * 0.03f)));
        float3 light = 0;
        if (Sun.w > 0)
        {
            float lit = 1;
            if (Shade)
            {
                float2 g = p.xz - Sun.xz / max(Sun.y, 0.05f) * p.y;                         // where this sunbeam reaches the ground
                float2 m = g * float2(0.01258f, 0.0063f);
                float inside = saturate((1.15f - max(abs(m.x), abs(m.y)) * 2) * 4);
                lit = lerp(0.6f, ShadeMap.SampleLevel(Smooth, m + 0.5f, 0).a, inside);
            }
            light += SunColor.rgb * (sunny * lit);
        }
        [loop] for (uint n = 0; n < Lamps; n++)
        {
            float3 to = p - Lamp[n].place; float d2 = dot(to, to); to /= sqrt(d2 + 0.01f);
            float c = dot(to, Lamp[n].aim), beam = smoothstep(0.62f, 0.97f, c);
            if (beam <= 0) continue;
            float3 side = normalize(cross(Lamp[n].aim, float3(0, 1, 0)));
            float streak = Stripe(dot(to, side) / c * 11 + Lamp[n].seed * 7.3f); beam *= 0.12f + 1.9f * streak * streak;      // each row of lamps leaves its own streak
            light += LampColor.rgb * (Lamp[n].power * beam * (0.35f + 0.65f * min(Phase(dot(-to, dir), 0.6f), 4)) / (d2 + 300));
        }
        sum += light * (clear * thick * part);
        clear *= exp(-thick * part * 0.25f);
    }
    if (SunAt.z > 0)                                                                    // from the sun outwards, past whatever covers it
    {
        float2 pace = (SunAt.xy - i.uv) / 28; float open = 0, left = 1, total = 0;
        [loop] for (int n = 0; n < 28; n++)
        {
            float2 at = i.uv + pace * (n + jitter);
            open += left * (Depth.SampleLevel(Exact, at, 0).x > 0.9999f && all(at == saturate(at)) ? 1 : 0); total += left; left *= 1.02f;
        }
        float2 off = (SunAt.xy - i.uv) * float2(SunAt.w, 1); open /= total;
        sum += SunColor.rgb * (Sun.w * SunAt.z * open * open * 0.5f * exp(-dot(off, off) * 4));
    }
    if (Sun.w > 0) sum *= lerp(1, 0.3f, smoothstep(60, 180, far));                       // (the painted sky has its own glow already; lamp posts before it must match)
    return float4(sum, far);
}
float4 blur(P i) : SV_Target                // a 4 x 4 square takes in every step of the pattern above once
{
    int2 at = int2(i.pos.xy); float own = Haze.Load(int3(at, 0)).a; float4 sum = 0;
    [unroll] for (int y = -2; y < 2; y++) [unroll] for (int x = -2; x < 2; x++)
    {
        float4 h = Haze.Load(int3(clamp(at + int2(x, y), 0, int2(Size.xy) - 1), 0));
        float w = 0.001f + saturate(1 - abs(min(h.a, kFar) - min(own, kFar)) / (0.06f * own + 0.5f));
        sum += float4(h.rgb * w, w);
    }
    return float4(sum.rgb / sum.a, own);
}
float4 add(P i) : SV_Target
{
    float own = Distance(i.uv); float2 t = i.uv * Size.xy - 0.5f; int2 at = int2(floor(t)); float2 f = t - at; float4 sum = 0;
    [unroll] for (int y = 0; y < 2; y++) [unroll] for (int x = 0; x < 2; x++)
    {
        float4 h = Haze.Load(int3(clamp(at + int2(x, y), 0, int2(Size.xy) - 1), 0));
        float w = (x ? f.x : 1 - f.x) * (y ? f.y : 1 - f.y) * (0.002f + saturate(1 - abs(min(h.a, kFar) - min(own, kFar)) / (0.08f * own + 0.5f))) + 1e-5f;
        sum += float4(h.rgb * w, w);
    }
    float3 light = sum.rgb / sum.a;
    light *= Most / (Most + max(light.r, max(light.g, light.b)));                       // (right beside the lamps it would be a white wall)
    return float4(all(light >= 0) ? min(light, 8) : 0, 0);                              // (no such thing as NaN may reach the picture: the blur of the glare would spread it)
}
)";

class Pass
{
    ID3D11VertexShader* vs = nullptr; ID3D11PixelShader *march = nullptr, *blur = nullptr, *add = nullptr;
    ID3D11Buffer* constants = nullptr; ID3D11SamplerState *smooth = nullptr, *exact = nullptr; pD3DCompile compile; ID3D11BlendState* plus = nullptr;
    ID3D11DepthStencilState* noDepth = nullptr; ID3D11RasterizerState* plain = nullptr;
    struct Picture { ID3D11Texture2D* tex = nullptr; ID3D11ShaderResourceView* srv = nullptr; ID3D11RenderTargetView* rtv = nullptr; } half[2];
    uint32_t w = 0, h = 0; bool tried = false, ready = false;

    ID3DBlob* Compile(const char* entry, const char* target)
    {
        ID3DBlob *code = nullptr, *errors = nullptr;
        if (FAILED(compile(kCode, strlen(kCode), "volumetric", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
            fprintf(stderr, "[volumetric] %s: %s\n", entry, errors ? (const char*)errors->GetBufferPointer() : "?");
        if (errors) errors->Release();
        return code;
    }
    bool Prepare(ID3D11Device* dev)
    {
        if (tried) return ready;
        tried = true;
        ID3DBlob* b = Compile("vs", "vs_5_0");
        if (!b) return false;
        dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &vs); b->Release();
        for (auto& [name, shader] : { std::pair{ "march", &march }, std::pair{ "blur", &blur }, std::pair{ "add", &add } })
        {
            if (!(b = Compile(name, "ps_5_0"))) return false;
            dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, shader); b->Release();
        }
        D3D11_BUFFER_DESC bd{ sizeof(Constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 };
        dev->CreateBuffer(&bd, nullptr, &constants);
        D3D11_SAMPLER_DESC sd{}; sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = D3D11_FLOAT32_MAX;
        dev->CreateSamplerState(&sd, &smooth);
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; dev->CreateSamplerState(&sd, &exact);
        D3D11_BLEND_DESC ld{}; ld.RenderTarget[0] = { TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, 7 };
        dev->CreateBlendState(&ld, &plus);
        D3D11_DEPTH_STENCIL_DESC dd{}; dd.DepthFunc = D3D11_COMPARISON_ALWAYS; dev->CreateDepthStencilState(&dd, &noDepth);
        D3D11_RASTERIZER_DESC rd{}; rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE; dev->CreateRasterizerState(&rd, &plain);
        return ready = vs && march && blur && add && constants && smooth && exact && plus && noDepth && plain;
    }
    bool Resize(ID3D11Device* dev, uint32_t width, uint32_t height)
    {
        if (w == width && h == height) return half[1].rtv != nullptr;
        for (auto& p : half) { if (p.srv) p.srv->Release(); if (p.rtv) p.rtv->Release(); if (p.tex) p.tex->Release(); p = {}; }
        w = width; h = height;
        D3D11_TEXTURE2D_DESC td{ w, h, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0 };
        for (auto& p : half)
            if (FAILED(dev->CreateTexture2D(&td, nullptr, &p.tex)) || FAILED(dev->CreateShaderResourceView(p.tex, nullptr, &p.srv)) || FAILED(dev->CreateRenderTargetView(p.tex, nullptr, &p.rtv))) return false;
        return true;
    }

public:
    explicit Pass(pD3DCompile c) : compile(c) {}
    // Leaves the state of the context cleared.
    bool Draw(ID3D11Device* dev, ID3D11DeviceContext* ctx, const Scene& s, Constants& c)
    {
        const uint32_t sw = 640, sh = 360;
        if (!Prepare(dev) || !Resize(dev, sw, sh)) return false;
        const float size[4] = { float(w), float(h), 1.0f / w, 1.0f / h }; memcpy(c.size, size, sizeof size);
        c.shade = s.shade != nullptr;
        ctx->ClearState();
        ctx->UpdateSubresource(constants, 0, nullptr, &c, 0, 0);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs, nullptr, 0); ctx->RSSetState(plain); ctx->OMSetDepthStencilState(noDepth, 0);
        ctx->PSSetConstantBuffers(0, 1, &constants); ID3D11SamplerState* samplers[2] = { smooth, exact }; ctx->PSSetSamplers(0, 2, samplers);
        auto pass = [&](ID3D11PixelShader* ps, ID3D11RenderTargetView* to, ID3D11ShaderResourceView* haze, uint32_t width, uint32_t height)
        {
            ID3D11ShaderResourceView* in[4] = { s.depth, nullptr, s.shade, haze };
            const D3D11_VIEWPORT vp{ 0, 0, float(width), float(height), 0, 1 };
            ID3D11ShaderResourceView* none[4]{}; ctx->PSSetShaderResources(0, 4, none);
            ctx->OMSetRenderTargets(1, &to, nullptr); ctx->RSSetViewports(1, &vp); ctx->PSSetShaderResources(0, 4, in); ctx->PSSetShader(ps, nullptr, 0);
            ctx->Draw(3, 0);
        };
        pass(march, half[0].rtv, nullptr, w, h);
        pass(blur, half[1].rtv, half[0].srv, w, h);
        ctx->OMSetBlendState(plus, nullptr, 0xFFFFFFFF);
        pass(add, s.target, half[1].srv, s.width, s.height);
        ctx->ClearState();
        return true;
    }
};

// Lamps that hang close together become one light. corners: 4 per lamp, 8 numbers each, as the game's own memory has them (already in our byte order)
inline std::vector<Lamp> Gather(const std::vector<float>& corners)
{
    std::vector<Lamp> out;
    for (size_t i = 0; i + 32 <= corners.size(); i += 32)
    {
        const float* q = &corners[i];
        // The game's list has room for more lamps than it holds. Behind the last one lie zeros or whatever was in that memory before, in each of its two
        // buffers something else, so taking those for lamps made the light jump from frame to frame.
        bool real = true;
        for (int c = 0; c < 4 && real; c++)
        {
            const float* v = q + c * 8; const float m = sqrtf(v[4] * v[4] + v[5] * v[5] + v[6] * v[6]);
            real = fabsf(v[7] - 1) < 0.001f && fabsf(v[0]) < 400 && fabsf(v[2]) < 400 && v[1] > -5 && v[1] < 200 && m > 0.05f && m < 1.5f &&     // (false for NaN, too)
                   fabsf(v[0] - q[0]) < 20 && fabsf(v[1] - q[1]) < 20 && fabsf(v[2] - q[2]) < 20;
        }
        if (!real) continue;
        const float n = sqrtf(q[4] * q[4] + q[5] * q[5] + q[6] * q[6]);
        const float aim[3] = { -q[4] / n, -q[5] / n, -q[6] / n };
        if (q[1] < 8 || aim[1] > 0.1f) continue;         // (one stadium has some on the ground, shining up)
        Lamp* best = nullptr; float closest = 15 * 15;
        for (Lamp& l : out)
        {
            float d = 0; for (int k = 0; k < 3; k++) { const float e = l.place[k] / l.power - q[k]; d += e * e; }
            if (d < closest) { closest = d; best = &l; }
        }
        if (!best) { out.push_back({}); best = &out.back(); }
        for (int k = 0; k < 3; k++) { best->place[k] += q[k]; best->aim[k] += aim[k]; }
        best->power += 1;
    }
    for (Lamp& l : out)
    {
        float n = 1e-6f; for (float a : l.aim) n += a * a;
        n = sqrtf(n);
        for (int k = 0; k < 3; k++) { l.place[k] /= l.power; l.aim[k] /= n; }
        l.seed = fabsf(l.place[0] * 0.37f + l.place[2] * 0.71f);
    }
    std::sort(out.begin(), out.end(), [](const Lamp& a, const Lamp& b) { return a.power > b.power; });
    return out;
}
}
