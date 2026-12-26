#include "dark_edges.h"

#include "log.h"

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sonsvr::dark_edges {

namespace {

using Microsoft::WRL::ComPtr;

// A triangle that covers everything. The angle counts from straight ahead of the head and not from the middle of the
// picture, so both eyes see the same ring whatever their lenses are like.
constexpr char kShader[] = R"(
cbuffer Values : register(b0) {
    float4 tangents; // left, right, down, up
    float4 ahead;    // of the head, seen from the eye; then how dark
    float4 ring;     // cosines of where it begins and is complete
};
struct Point { float4 at : SV_Position; float2 uv : TEXCOORD0; };
Point vertex(uint id : SV_VertexID) {
    Point p;
    p.uv = float2((id << 1) & 2, id & 2);
    p.at = float4(p.uv.x * 2 - 1, 1 - p.uv.y * 2, 0, 1);
    return p;
}
float4 pixel(Point p) : SV_Target {
    float3 to = float3(lerp(tangents.x, tangents.y, p.uv.x), lerp(tangents.w, tangents.z, p.uv.y), 1);
    float dark = smoothstep(0, 1, saturate((ring.x - dot(normalize(to), ahead.xyz)) / (ring.x - ring.y)));
    float noise = frac(52.9829189 * frac(dot(p.at.xy, float2(0.06711056, 0.00583715)))) - 0.5;
    return float4(0, 0, 0, saturate(dark * ahead.w + (dark > 0 ? noise / 128 : 0)));
}
)";

struct Values {
    float tangents[4], ahead[4], ring[4];
};

struct Tools {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11Buffer> values;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11DepthStencilState> depth;
    ComPtr<ID3DDeviceContextState> state; // everything set here, apart from what Unity has set
    bool ready = false;
};
Tools g_tools;

bool make(ID3D11DeviceContext* context) {
    Tools& t = g_tools;
    static bool failed = false;
    if (t.ready || failed) {
        return t.ready;
    }
    failed = true;
    context->GetDevice(&t.device);
    const HMODULE library = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto compile = library != nullptr ? reinterpret_cast<pD3DCompile>(GetProcAddress(library, "D3DCompile")) : nullptr;
    ComPtr<ID3DBlob> vertex, pixel, errors;
    ComPtr<ID3D11Device1> device;
    if (compile == nullptr || FAILED(t.device.As(&device)) ||
        FAILED(compile(kShader, sizeof(kShader) - 1, nullptr, nullptr, nullptr, "vertex", "vs_5_0", 0, 0, &vertex, &errors)) ||
        FAILED(compile(kShader, sizeof(kShader) - 1, nullptr, nullptr, nullptr, "pixel", "ps_5_0", 0, 0, &pixel, &errors))) {
        LOG_ERROR("No dark edges: %s", errors != nullptr ? static_cast<const char*>(errors->GetBufferPointer()) : "no compiler");
        return false;
    }
    D3D11_BUFFER_DESC buffer{sizeof(Values), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    D3D11_BLEND_DESC blend{};
    blend.RenderTarget[0] = {TRUE, D3D11_BLEND_ZERO, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO,
                             D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    D3D11_DEPTH_STENCIL_DESC depth{}; // off
    depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
    depth.FrontFace = depth.BackFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP,
                                        D3D11_COMPARISON_ALWAYS};
    const D3D_FEATURE_LEVEL level = t.device->GetFeatureLevel();
    const UINT flags = (t.device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0
                           ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0;
    t.ready = SUCCEEDED(t.device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &t.vertex)) &&
              SUCCEEDED(t.device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, &t.pixel)) &&
              SUCCEEDED(t.device->CreateBuffer(&buffer, nullptr, &t.values)) &&
              SUCCEEDED(t.device->CreateBlendState(&blend, &t.blend)) &&
              SUCCEEDED(t.device->CreateRasterizerState(&raster, &t.raster)) &&
              SUCCEEDED(t.device->CreateDepthStencilState(&depth, &t.depth)) &&
              SUCCEEDED(device->CreateDeviceContextState(flags, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1),
                                                         nullptr, &t.state));
    failed = !t.ready;
    if (failed) {
        LOG_ERROR("No dark edges: Direct3D refused");
    }
    return t.ready;
}

} // namespace

void draw(ID3D11DeviceContext* context, ID3D11Resource* picture, const EyeView& eye, float amount) {
    constexpr float kWidest = 50, kNarrowest = 20, kSoft = 15; // degrees from straight ahead
    constexpr float kDarkest = 0.97f, kFadeIn = 0.15f;
    if (amount <= 0.001f || picture == nullptr || !make(context)) {
        return;
    }
    ComPtr<ID3D11DeviceContext1> context1;
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(context->QueryInterface(IID_PPV_ARGS(&context1))) || FAILED(picture->QueryInterface(IID_PPV_ARGS(&texture)))) {
        return;
    }
    D3D11_TEXTURE2D_DESC description;
    texture->GetDesc(&description);
    D3D11_RENDER_TARGET_VIEW_DESC view{};
    view.Format = description.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : description.Format;
    view.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    ComPtr<ID3D11RenderTargetView> target;
    if (FAILED(g_tools.device->CreateRenderTargetView(texture.Get(), &view, &target))) {
        return;
    }

    amount = std::min(amount, 1.0f);
    const float begins = kWidest + (kNarrowest - kWidest) * amount;
    const Vec3 ahead = rotate(conjugate(eye.pose.rotation), {0, 0, 1});
    const Values values{{eye.tangents.left, eye.tangents.right, eye.tangents.down, eye.tangents.up},
                        {ahead.x, ahead.y, ahead.z, kDarkest * std::min(amount / kFadeIn, 1.0f)},
                        {std::cos(begins * kDegrees), std::cos((begins + kSoft) * kDegrees), 0, 0}};
    const D3D11_VIEWPORT viewport{0, 0, static_cast<float>(description.Width), static_cast<float>(description.Height), 0, 1};

    ComPtr<ID3DDeviceContextState> before;
    context1->SwapDeviceContextState(g_tools.state.Get(), &before);
    context->UpdateSubresource(g_tools.values.Get(), 0, nullptr, &values, 0, 0);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(g_tools.vertex.Get(), nullptr, 0);
    context->PSSetShader(g_tools.pixel.Get(), nullptr, 0);
    context->PSSetConstantBuffers(0, 1, g_tools.values.GetAddressOf());
    context->RSSetState(g_tools.raster.Get());
    context->RSSetViewports(1, &viewport);
    context->OMSetBlendState(g_tools.blend.Get(), nullptr, 0xffffffff);
    context->OMSetDepthStencilState(g_tools.depth.Get(), 0);
    context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
    context->Draw(3, 0);
    ID3D11RenderTargetView* none = nullptr;
    context->OMSetRenderTargets(1, &none, nullptr);
    context1->SwapDeviceContextState(before.Get(), nullptr);
}

} // namespace sonsvr::dark_edges
