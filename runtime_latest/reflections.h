// Ray traced reflections in screen space. Used by render.cpp only.
// Personal project; not for redistribution.
//
// The game's shiny things look up one fixed picture of the stadium (a 256x256 cube map taken at midfield when the match loads), so a helmet never
// shows the field under it or the player beside it. Here the same lookup first follows the reflected ray through the scene as it was drawn a frame
// ago, and only falls back to the game's picture where the ray leaves the screen or passes behind something. All the rest of the shader (how shiny,
// how much more at the edges, the finish of the helmet) stays the game's own. Both pictures hold square roots of linear light, so they can be mixed.
#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include "volumetric.h"

namespace reflections
{
struct Constants
{
    float right[4], up[4], back[4];     // rows of the camera's matrix: world = row . (view, 1)
    float lens[4];                      // projection: x, y, and the two numbers of the depth
    float old[4][4];                    // view * projection of the frame the picture is from: x * [0] + y * [1] + z * [2] + [3]
    float size[4];                      // 1 / width, 1 / height of the target; how strong what the rays meet is (0: no rays); 1 = show where rays hit (tests)
};

// goes into the game's shader in front of its main function
inline const char* const kTrace = R"(
cbuffer Reflect : register(b5) { float4 RfRight, RfUp, RfBack, RfLens; float4 RfOld[4]; float4 RfSize; };
Texture2D<float4> RfScene : register(t60);
float3 RfWhere(float3 p) { float4 c = p.x * RfOld[0] + p.y * RfOld[1] + p.z * RfOld[2] + RfOld[3]; return float3(c.xy / max(c.w, 1e-3f) * float2(0.5f, -0.5f) + 0.5f, c.w); }
float RfDepth(float2 uv) { uint w, h; RfScene.GetDimensions(w, h); return RfScene.Load(int3(uv * float2(w, h), 0)).a; }
float3 RfPlace(float4 pos)
{
    float d = RfLens.w / min(pos.z + RfLens.z, -1e-6f); float2 n = pos.xy * RfSize.xy * float2(2, -2) + float2(-1, 1);
    float4 v = float4(n * d / RfLens.xy, -d, 1); return float3(dot(RfRight, v), dot(RfUp, v), dot(RfBack, v));
}
// .rgb: what the ray meets, .a: how much to trust it
float4 RfFollow(float3 from, float3 dir, float first, int steps, float reach)
{
    float last = 0, t = first, hit = -1;
    [loop] for (int k = 0; k < steps; k++)
    {
        float3 w = RfWhere(from + dir * t);
        if (w.z < 0.2f || any(w.xy != saturate(w.xy))) break;
        float behind = w.z - RfDepth(w.xy);
        if (behind > 0.01f && behind < max(0.35f, (t - last) * 1.3f)) { hit = t; break; }
        last = t; t *= 1.23f;
    }
    float4 found = 0;
    [branch] if (hit > 0)
    {
        float a = last, b = hit;
        [loop] for (int n = 0; n < 5; n++) { float m = (a + b) * 0.5f; float3 w = RfWhere(from + dir * m); if (w.z > RfDepth(w.xy)) b = m; else a = m; }
        float3 w = RfWhere(from + dir * b); float gap = w.z - RfDepth(w.xy);
        float2 edge = saturate(min(w.xy, 1 - w.xy) * 12);
        found = float4(RfScene.SampleLevel(RF_SMOOTH, w.xy, 0).rgb, edge.x * edge.y * saturate(1.5f - gap / max(0.25f, b * 0.05f)) * saturate(2 - b / reach));
    }
    return found;
}
float4 RfTrace(float4 fixedPicture, float3 reversed, float4 pos)
{
    float4 seen = fixedPicture;
    [branch] if (RfSize.z > 0)
    {
        float4 h = RfFollow(RfPlace(pos), normalize(-reversed), 0.12f, 30, 60);
        seen.rgb = RfSize.w > 0 ? (h.a > 0 ? float3(0, 3, 0) * h.a : float3(3, 0, 0)) : lerp(fixedPicture.rgb, min(h.rgb * RfSize.z, 4), h.a);
    }
    return seen;
}
)";

// The pixel shaders that look things up in the sharp cube map, and the slot it is in; -1 for all others
inline int CubeSlot(uint64_t ps)
{
    switch (ps)
    {
    case 0x1C1A395532844317ull: return 5;       // helmets during a play
    case 0x32090110AA852304ull: return 6;       // helmets in close-ups
    case 0x3BD164C329583BAEull: return 3;       // see-through parts in close-ups
    }
    return -1;
}

// Sends the shader's lookup in that cube map through RfTrace. False if the text isn't as expected.
inline bool Patch(std::string& hlsl, int slot)
{
    const std::string n = std::to_string(slot), a = "XSwz(T" + n + ".Sample(S" + n + ", XCubeDir(", b = ")), XTexInfo[" + n + "].x)";
    const size_t i = hlsl.find(a), j = i == std::string::npos ? i : hlsl.find(b, i), m = hlsl.find("XPSOut main(");
    if (j == std::string::npos || m == std::string::npos || i < m) return false;
    const std::string where = hlsl.substr(i + a.size(), j - i - a.size());      // (the text between XCubeDir's brackets, its own closing one left out)
    hlsl.replace(i, j + b.size() - i, "RfTrace(" + hlsl.substr(i, j + b.size() - i) + ", XCubeDir(" + where + "), input.pos)");
    std::string trace = kTrace;
    trace.replace(trace.find("RF_SMOOTH"), 9, "S" + n);                         // a sampler the shader has anyway
    hlsl.insert(m, trace);
    return true;
}

// Keeps the finished scene for the next frame: colour, and distance from the camera in alpha.
class History
{
    pD3DCompile compile;
    ID3D11VertexShader* vs = nullptr; ID3D11PixelShader* ps = nullptr; ID3D11Buffer* constants = nullptr; ID3D11SamplerState* smooth = nullptr;
    ID3D11RasterizerState* plain = nullptr; ID3D11DepthStencilState* noDepth = nullptr;
    ID3D11Texture2D* tex = nullptr; ID3D11RenderTargetView* rtv = nullptr; bool tried = false, ready = false;

    bool Prepare(ID3D11Device* dev)
    {
        if (tried) return ready;
        tried = true;
        static const char code[] = R"(
cbuffer K : register(b0) { float4 Lens; }; Texture2D<float4> Color : register(t0); Texture2D<float4> Depth : register(t1); SamplerState S : register(s0);
struct P { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
P vs(uint id : SV_VertexID) { P o; float2 t = float2((id << 1) & 2, id & 2); o.uv = t; o.pos = float4(t * float2(2, -2) + float2(-1, 1), 0, 1); return o; }
float4 ps(P i) : SV_Target
{
    uint w, h; Depth.GetDimensions(w, h); float z = Depth.Load(int3(i.uv * float2(w, h), 0)).x;
    return float4(Color.SampleLevel(S, i.uv, 0).rgb, clamp(Lens.w / min(z + Lens.z, -1e-6f), 0.05f, 20000));
})";
        ID3DBlob *a = nullptr, *b = nullptr, *e = nullptr;
        if (FAILED(compile(code, sizeof code - 1, "reflections", nullptr, nullptr, "vs", "vs_5_0", 0, 0, &a, &e)) ||
            FAILED(compile(code, sizeof code - 1, "reflections", nullptr, nullptr, "ps", "ps_5_0", 0, 0, &b, &e)))
        { fprintf(stderr, "[reflections] %s\n", e ? (const char*)e->GetBufferPointer() : "?"); return false; }
        dev->CreateVertexShader(a->GetBufferPointer(), a->GetBufferSize(), nullptr, &vs); dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &ps);
        a->Release(); b->Release();
        D3D11_BUFFER_DESC bd{ 16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 }; dev->CreateBuffer(&bd, nullptr, &constants);
        D3D11_SAMPLER_DESC sd{}; sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; dev->CreateSamplerState(&sd, &smooth);
        D3D11_RASTERIZER_DESC rd{}; rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE; dev->CreateRasterizerState(&rd, &plain);
        D3D11_DEPTH_STENCIL_DESC dd{}; dd.DepthFunc = D3D11_COMPARISON_ALWAYS; dev->CreateDepthStencilState(&dd, &noDepth);
        D3D11_TEXTURE2D_DESC td{ 1280, 720, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0 };
        if (FAILED(dev->CreateTexture2D(&td, nullptr, &tex)) || FAILED(dev->CreateShaderResourceView(tex, nullptr, &srv)) || FAILED(dev->CreateRenderTargetView(tex, nullptr, &rtv))) return false;
        return ready = vs && ps && constants && smooth && plain && noDepth;
    }

public:
    ID3D11ShaderResourceView* srv = nullptr;
    explicit History(pD3DCompile c) : compile(c) {}
    // Leaves the state of the context cleared.
    bool Keep(ID3D11Device* dev, ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* color, ID3D11ShaderResourceView* depth, const float lens[4])
    {
        if (!Prepare(dev)) return false;
        ctx->ClearState();
        ctx->UpdateSubresource(constants, 0, nullptr, lens, 0, 0);
        ID3D11ShaderResourceView* in[2] = { color, depth }; const D3D11_VIEWPORT vp{ 0, 0, 1280, 720, 0, 1 };
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx->VSSetShader(vs, nullptr, 0); ctx->PSSetShader(ps, nullptr, 0);
        ctx->RSSetState(plain); ctx->RSSetViewports(1, &vp); ctx->OMSetDepthStencilState(noDepth, 0); ctx->OMSetRenderTargets(1, &rtv, nullptr);
        ctx->PSSetConstantBuffers(0, 1, &constants); ctx->PSSetSamplers(0, 1, &smooth); ctx->PSSetShaderResources(0, 2, in);
        ctx->Draw(3, 0);
        ctx->ClearState();
        return true;
    }
};

// ---- the wet field. In the rain the game only draws the drops; its grass looks the same as on a dry day.
constexpr uint64_t kRainPs = 0xBD06D477F8616104ull;     // the falling drops

struct WetConstants
{
    Constants ray;                      // (old: this frame's own view * projection)
    float wet[4];                       // how wet, roughness, number of lamps, 1 = show what the rays bring back (tests)
    float lampColor[4];
    float lamp[volumetric::kLamps][4];  // place, how many
};

inline const char* const kWet = R"(
cbuffer Wet : register(b6) { float4 Wt, WtLampColor; float4 WtLamp[LAMPS]; };
Texture2D<float4> Depth : register(t0); Texture2D<float4> Mirror : register(t1); SamplerState S : register(s0);
struct P { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
P vs(uint id : SV_VertexID) { P o; float2 t = float2((id << 1) & 2, id & 2); o.uv = t; o.pos = float4(t * float2(2, -2) + float2(-1, 1), 0, 1); return o; }

float3 Place(float2 uv, float d) { float2 n = uv * float2(2, -2) + float2(-1, 1); float4 v = float4(n * d / RfLens.xy, -d, 1); return float3(dot(RfRight, v), dot(RfUp, v), dot(RfBack, v)); }
float Ground(float3 p) { return saturate(3 - abs(p.y) * 20) * saturate((42 - abs(p.x)) / 4) * saturate((74 - abs(p.z)) / 4); }      // the field and what lies around it
float Hash(float2 p) { float3 q = frac(p.xyx * 0.1031f); q += dot(q, q.yzx + 33.33f); return frac((q.x + q.y) * q.z); }
float Noise(float2 p) { float2 i = floor(p), f = p - i; f = f * f * (3 - 2 * f); return lerp(lerp(Hash(i), Hash(i + float2(1, 0)), f.x), lerp(Hash(i + float2(0, 1)), Hash(i + 1), f.x), f.y); }

// .rgb: what the ground mirrors (times .a), .a: how much of it was found; -1 where there is no ground
float4 trace(P i) : SV_Target
{
    float d = RfDepth(i.uv); float3 p = Place(i.uv, d), eye = float3(RfRight.w, RfUp.w, RfBack.w), v = normalize(p - eye);
    if (Ground(p) <= 0 || v.y > -0.004f) return float4(0, 0, 0, -1);
    float4 sum = 0; float near = 0;
    [loop] for (int k = 0; k < 4; k++)
    {
        float a = frac(52.9829189f * frac(dot(i.pos.xy + k * 5.588238f, float2(0.06711056f, 0.00583715f)))), b = Hash(i.pos.xy + k * 17);
        float s, c; sincos(a * 6.2831853f, s, c);
        float2 slope = float2(c, s) * Wt.y * sqrt(-2 * log(max(b, 0.02f)));
        float3 r = reflect(v, normalize(float3(slope.x, 1, slope.y))); r.y = max(r.y, 0.01f); r = normalize(r);
        float4 h = RfFollow(p, r, 0.12f, 38, 300);
        near += h.a;
        if (h.a <= 0)       // nothing in the way: the sky, if it is on the picture
        {
            float3 w = RfWhere(p + r * 400); float2 e = saturate(min(w.xy, 1 - w.xy) * 12);
            if (w.z > 1 && all(w.xy == saturate(w.xy)) && RfDepth(w.xy) > 300) h = float4(RfScene.SampleLevel(S, w.xy, 0).rgb, e.x * e.y);
        }
        sum += float4(min(h.rgb, 4) * h.a, h.a) / 4;
    }
    // the lamps, whether they are on the picture or not: long streaks, as the slopes of the surface allow
    float3 lamps = 0;
    [loop] for (int n = 0; n < int(Wt.z); n++)
    {
        float3 l = WtLamp[n].xyz - p; float far2 = dot(l, l); float3 h = normalize(l / sqrt(far2) - v); float2 m = h.xz / max(h.y, 0.05f);
        lamps += WtLampColor.rgb * WtLamp[n].w * exp(-dot(m, m) / (2 * Wt.w * Wt.w)) * (10000 / (10000 + far2));
    }
    return float4(sum.rgb + lamps * (1 - near / 4), sum.a);
}
float4 blur(P i) : SV_Target
{
    uint w, h; Mirror.GetDimensions(w, h); int2 at = int2(i.pos.xy); float4 mid = Mirror.Load(int3(at, 0)); if (mid.a < 0) return mid;
    float4 sum = 0; float n = 0;
    [loop] for (int y = -4; y <= 4; y++) [loop] for (int x = -1; x <= 1; x++)
    {
        float4 c = Mirror.Load(int3(clamp(at + int2(x, y), 0, int2(w, h) - 1), 0)); float g = c.a < 0 ? 0 : exp(-(y * y) / 10.0f - x * x / 2.0f);
        sum += c * g; n += g;
    }
    return sum / max(n, 1e-4f);
}
float4 lay(P i) : SV_Target
{
    uint w, h; Depth.GetDimensions(w, h); float z = Depth.Load(int3(i.uv * float2(w, h), 0)).x, d = clamp(RfLens.w / min(z + RfLens.z, -1e-6f), 0.05f, 20000);
    float3 p = Place(i.uv, d), v = normalize(p - float3(RfRight.w, RfUp.w, RfBack.w)); float ground = Ground(p);
    if (ground <= 0) discard;
    Mirror.GetDimensions(w, h); float2 t = i.uv * float2(w, h) - 0.5f, f = frac(t); int2 o = int2(floor(t)); float4 sum = 0; float n = 0;
    [unroll] for (int k = 0; k < 4; k++)
    {
        int2 q = int2(k & 1, k >> 1); float4 c = Mirror.Load(int3(clamp(o + q, 0, int2(w, h) - 1), 0));
        float g = c.a < 0 ? 0 : (q.x ? f.x : 1 - f.x) * (q.y ? f.y : 1 - f.y) + 1e-4f; sum += c * g; n += g;
    }
    if (n <= 0) discard;
    sum /= n;
    if (RfSize.w > 0) return float4(sum.rgb, 1);
    float puddle = lerp(0.35f, 1, smoothstep(0.25f, 0.75f, Noise(p.xz * 0.35f) * 0.6f + Noise(p.xz * 1.3f) * 0.4f));
    float shine = min(0.08f + 0.92f * pow(saturate(1 + v.y), 5), 0.38f) * puddle * Wt.x * ground;
    if (!all(sum >= 0)) discard;
    return float4(min(sum.rgb, 8) * shine, shine * sum.a * 0.6f + 0.03f * Wt.x * ground);      // (the grass keeps most of its own light: a dark stand in the mirror must not make it black)
}
)";

class WetField
{
    pD3DCompile compile; bool tried = false, ready = false;
    ID3D11VertexShader* vs = nullptr; ID3D11PixelShader *trace = nullptr, *blur = nullptr, *lay = nullptr; ID3D11Buffer *ray = nullptr, *wet = nullptr;
    ID3D11SamplerState* smooth = nullptr; ID3D11BlendState* over = nullptr; ID3D11RasterizerState* plain = nullptr; ID3D11DepthStencilState* noDepth = nullptr;
    struct Picture { ID3D11Texture2D* tex = nullptr; ID3D11ShaderResourceView* srv = nullptr; ID3D11RenderTargetView* rtv = nullptr; } half[2];
    static constexpr uint32_t kWide = 640, kHigh = 360;

    bool Prepare(ID3D11Device* dev)
    {
        if (tried) return ready;
        tried = true;
        std::string code = std::string(kTrace) + kWet;
        code.replace(code.find("RF_SMOOTH"), 9, "S_"); code.replace(code.find("LAMPS]"), 5, std::to_string(volumetric::kLamps));
        code = "SamplerState S_ : register(s0);\n" + code; code.replace(code.find("SamplerState S : register(s0);"), 30, "\n#define S S_\n");
        auto make = [&](const char* entry, const char* target) -> ID3DBlob*
        {
            ID3DBlob *b = nullptr, *e = nullptr;
            if (FAILED(compile(code.data(), code.size(), "wet field", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &e))) fprintf(stderr, "[reflections] %s: %s\n", entry, e ? (const char*)e->GetBufferPointer() : "?");
            if (e) e->Release();
            return b;
        };
        ID3DBlob* b = make("vs", "vs_5_0");
        if (!b) return false;
        dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &vs); b->Release();
        for (auto& [name, shader] : { std::pair{ "trace", &trace }, std::pair{ "blur", &blur }, std::pair{ "lay", &lay } })
        {
            if (!(b = make(name, "ps_5_0"))) return false;
            dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, shader); b->Release();
        }
        D3D11_BUFFER_DESC bd{ sizeof(Constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 }; dev->CreateBuffer(&bd, nullptr, &ray);
        bd.ByteWidth = sizeof(WetConstants) - sizeof(Constants); dev->CreateBuffer(&bd, nullptr, &wet);
        D3D11_SAMPLER_DESC sd{}; sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; dev->CreateSamplerState(&sd, &smooth);
        D3D11_BLEND_DESC ld{}; ld.RenderTarget[0] = { TRUE, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, 7 }; dev->CreateBlendState(&ld, &over);
        D3D11_RASTERIZER_DESC rd{}; rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE; dev->CreateRasterizerState(&rd, &plain);
        D3D11_DEPTH_STENCIL_DESC dd{}; dd.DepthFunc = D3D11_COMPARISON_ALWAYS; dev->CreateDepthStencilState(&dd, &noDepth);
        D3D11_TEXTURE2D_DESC td{ kWide, kHigh, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0 };
        for (auto& p : half)
            if (FAILED(dev->CreateTexture2D(&td, nullptr, &p.tex)) || FAILED(dev->CreateShaderResourceView(p.tex, nullptr, &p.srv)) || FAILED(dev->CreateRenderTargetView(p.tex, nullptr, &p.rtv))) return false;
        return ready = vs && trace && blur && lay && ray && wet && smooth && over && plain && noDepth;
    }

public:
    explicit WetField(pD3DCompile c) : compile(c) {}
    // scene: History's picture of this very frame. Leaves the state of the context cleared.
    bool Draw(ID3D11Device* dev, ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* scene, ID3D11ShaderResourceView* depth, ID3D11RenderTargetView* target, uint32_t width, uint32_t height, const WetConstants& c)
    {
        if (!Prepare(dev)) return false;
        ctx->ClearState();
        ctx->UpdateSubresource(ray, 0, nullptr, &c.ray, 0, 0); ctx->UpdateSubresource(wet, 0, nullptr, c.wet, 0, 0);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx->VSSetShader(vs, nullptr, 0); ctx->RSSetState(plain); ctx->OMSetDepthStencilState(noDepth, 0);
        ID3D11Buffer* b[2] = { ray, wet }; ctx->PSSetConstantBuffers(5, 2, b); ctx->PSSetSamplers(0, 1, &smooth); ctx->PSSetShaderResources(60, 1, &scene);
        auto pass = [&](ID3D11PixelShader* ps, ID3D11RenderTargetView* to, ID3D11ShaderResourceView* mirror, uint32_t w, uint32_t h)
        {
            ID3D11ShaderResourceView *in[2] = { depth, mirror }, *none[2]{}; const D3D11_VIEWPORT vp{ 0, 0, float(w), float(h), 0, 1 };
            ctx->PSSetShaderResources(0, 2, none); ctx->OMSetRenderTargets(1, &to, nullptr); ctx->RSSetViewports(1, &vp); ctx->PSSetShaderResources(0, 2, in); ctx->PSSetShader(ps, nullptr, 0);
            ctx->Draw(3, 0);
        };
        pass(trace, half[0].rtv, nullptr, kWide, kHigh);
        pass(blur, half[1].rtv, half[0].srv, kWide, kHigh);
        ctx->OMSetBlendState(over, nullptr, 0xFFFFFFFF);
        pass(lay, target, half[1].srv, width, height);
        ctx->ClearState();
        return true;
    }
};
}
