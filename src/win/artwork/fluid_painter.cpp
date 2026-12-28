#if defined(AMPIFY_WITH_XAML)

#include "fluid_painter.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// Made from fluid.hlsl at build time.
#include "fluid_blur.h"
#include "fluid_cover.h"
#include "fluid_folds.h"

namespace ampify::win {

namespace {

using theme::FluidField;

constexpr float kMostBlur = 0.27f;  // how far the strongest blur reaches, in heights of the picture: three deviations
constexpr float kBlurSteps = 16;    // reads on each side (Steps in fluid.hlsl)

struct Look {
    std::array<std::array<float, 4>, theme::kFluidSide * theme::kFluidSide> palette;
    std::array<float, 4> crest;
    std::array<float, 4> field;
    float style, density, relief, unused;
};

// The memory of a resource written whole at each frame, unmapped however the scope ends.
class Mapped {
public:
    Mapped(ID3D11DeviceContext* context, ID3D11Resource* resource) : m_context(context), m_resource(resource) {
        winrt::check_hresult(context->Map(resource, 0, D3D11_MAP_WRITE_DISCARD, 0, &m_memory));
    }
    ~Mapped() { m_context->Unmap(m_resource, 0); }
    Mapped(const Mapped&) = delete;
    Mapped& operator=(const Mapped&) = delete;
    template <typename T>
    T* Row(int row) const {
        return reinterpret_cast<T*>(static_cast<std::byte*>(m_memory.pData) + static_cast<std::size_t>(row) * m_memory.RowPitch);
    }

private:
    ID3D11DeviceContext* m_context;
    ID3D11Resource* m_resource;
    D3D11_MAPPED_SUBRESOURCE m_memory{};
};

std::uint16_t Unorm(float value) { return static_cast<std::uint16_t>(std::clamp(value, 0.0f, 1.0f) * 65535.0f + 0.5f); }

constexpr int kSoftPasses = 3;  // three means in a row are close to a Gaussian

// How many cells on each side the dyes are averaged over: Contour's crisp lines would show the steps of the grid, and
// Bloom's clouds have no fine threads.
int SoftReach(theme::FluidStyle style) {
    return style == theme::FluidStyle::Bloom ? 3 : style == theme::FluidStyle::Contour ? 1 : 0;
}

std::vector<float> Softened(std::vector<float> dye, int reach) {
    if (reach == 0) return dye;
    constexpr int kW = FluidField::kWidth, kH = FluidField::kHeight;
    std::vector<float> line(static_cast<std::size_t>(std::max(kW, kH)));
    const auto mean = [&](float* first, int count, int stride) {
        for (int i = 0; i < count; i++) line[static_cast<std::size_t>(i)] = first[i * stride];
        const auto at = [&](int i) { return line[static_cast<std::size_t>(std::clamp(i, 0, count - 1))]; };
        float sum = 0;
        for (int i = -reach; i <= reach; i++) sum += at(i);
        for (int i = 0; i < count; i++) {
            first[i * stride] = sum / static_cast<float>(2 * reach + 1);
            sum += at(i + reach + 1) - at(i - reach);
        }
    };
    for (int pass = 0; pass < kSoftPasses; pass++) {
        for (int y = 0; y < kH; y++) mean(dye.data() + y * kW, kW, 1);
        for (int x = 0; x < kW; x++) mean(dye.data() + x, kH, kW);
    }
    return dye;
}

}  // namespace

FluidPainter::FluidPainter(winrt::com_ptr<ID3D11Device> device, SIZE size) : m_device(std::move(device)), m_size(size) {
    m_device->GetImmediateContext(m_context.put());
    winrt::check_hresult(m_device->CreateVertexShader(kFluidCover, sizeof kFluidCover, nullptr, m_cover.put()));
    winrt::check_hresult(m_device->CreatePixelShader(kFluidFolds, sizeof kFluidFolds, nullptr, m_folds.put()));
    winrt::check_hresult(m_device->CreatePixelShader(kFluidBlur, sizeof kFluidBlur, nullptr, m_blur.put()));

    D3D11_SAMPLER_DESC smooth{};
    smooth.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    smooth.AddressU = smooth.AddressV = smooth.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    smooth.MaxLOD = D3D11_FLOAT32_MAX;
    winrt::check_hresult(m_device->CreateSamplerState(&smooth, m_smooth.put()));

    const CD3D11_BUFFER_DESC look(sizeof(Look), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
    winrt::check_hresult(m_device->CreateBuffer(&look, nullptr, m_look.put()));
    const CD3D11_BUFFER_DESC spread(sizeof(std::array<float, 4>), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC,
                                    D3D11_CPU_ACCESS_WRITE);
    winrt::check_hresult(m_device->CreateBuffer(&spread, nullptr, m_spread.put()));
    const CD3D11_TEXTURE2D_DESC dyes(DXGI_FORMAT_R16G16_UNORM, FluidField::kWidth, FluidField::kHeight, 1, 1,
                                     D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
    winrt::check_hresult(m_device->CreateTexture2D(&dyes, nullptr, m_dyes.put()));
    winrt::check_hresult(m_device->CreateShaderResourceView(m_dyes.get(), nullptr, m_dyesView.put()));
}

void FluidPainter::Upload(const FluidField& field, const theme::FluidPalette& palette, const theme::FluidLook& asked) {
    {
        const std::vector<float> softDye = Softened(field.Dye(), SoftReach(asked.style));
        const std::vector<float> softInk = Softened(field.Ink(), SoftReach(asked.style));
        const Mapped memory(m_context.get(), m_dyes.get());
        const float* dye = softDye.data();
        const float* ink = softInk.data();
        for (int y = 0; y < FluidField::kHeight; y++) {
            auto* row = memory.Row<std::uint16_t>(y);
            for (int x = 0; x < FluidField::kWidth; x++) {
                *row++ = Unorm(*dye++);
                *row++ = Unorm(*ink++);
            }
        }
    }
    const Mapped memory(m_context.get(), m_look.get());
    Look& look = *memory.Row<Look>(0);
    for (std::size_t i = 0; i < palette.size(); i++) look.palette[i] = {palette[i].r, palette[i].g, palette[i].b, 1};
    const theme::LinearColour lightest = *std::max_element(palette.begin(), palette.end(), [](const auto& a, const auto& b) {
        return theme::Luminance(a) < theme::Luminance(b);
    });
    look.crest = {lightest.r, lightest.g, lightest.b, 1};
    look.field = {FluidField::kWidth, FluidField::kHeight, 1.0f / FluidField::kWidth, 1.0f / FluidField::kHeight};
    look.style = static_cast<float>(asked.style);
    look.density = 100 / std::max(asked.scale, 1.0f);
    look.relief = asked.relief / 100;
}

void FluidPainter::Spread(float x, float y) {
    const Mapped memory(m_context.get(), m_spread.get());
    *memory.Row<std::array<float, 4>>(0) = {x, y, 0, 0};
}

FluidPainter::Layer FluidPainter::MakeLayer() const {
    // Sixteen bits: eight would show their steps once spread over a dark picture.
    const CD3D11_TEXTURE2D_DESC half(DXGI_FORMAT_R16G16B16A16_FLOAT, static_cast<UINT>(m_size.cx / 2), static_cast<UINT>(m_size.cy / 2), 1, 1,
                                     D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    winrt::com_ptr<ID3D11Texture2D> texture;
    winrt::check_hresult(m_device->CreateTexture2D(&half, nullptr, texture.put()));
    Layer layer;
    winrt::check_hresult(m_device->CreateRenderTargetView(texture.get(), nullptr, layer.target.put()));
    winrt::check_hresult(m_device->CreateShaderResourceView(texture.get(), nullptr, layer.picture.put()));
    return layer;
}

// One picture read, one written. Every state the drawing reads is set: the compositor may have used the context since
// the last frame, and a layer written by one pass is read by the next.
void FluidPainter::Pass(ID3D11RenderTargetView* target, const D3D11_VIEWPORT& viewport, ID3D11PixelShader* shader,
                        ID3D11ShaderResourceView* picture) {
    ID3D11DeviceContext* context = m_context.get();
    context->ClearState();
    context->OMSetRenderTargets(1, &target, nullptr);
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(m_cover.get(), nullptr, 0);
    context->PSSetShader(shader, nullptr, 0);
    context->PSSetShaderResources(0, 1, &picture);
    ID3D11SamplerState* samplers[] = {m_smooth.get()};
    context->PSSetSamplers(0, 1, samplers);
    ID3D11Buffer* buffers[] = {m_look.get(), m_spread.get()};
    context->PSSetConstantBuffers(0, 2, buffers);
    context->Draw(3, 0);
    context->ClearState();  // lets go of the target
}

void FluidPainter::Draw(ID3D11Texture2D* target, POINT corner, const FluidField& field, const theme::FluidPalette& palette,
                        const theme::FluidLook& look) {
    Upload(field, palette, look);
    const float width = static_cast<float>(m_size.cx), height = static_cast<float>(m_size.cy);
    winrt::com_ptr<ID3D11RenderTargetView> view;
    winrt::check_hresult(m_device->CreateRenderTargetView(target, nullptr, view.put()));
    const CD3D11_VIEWPORT whole(static_cast<float>(corner.x), static_cast<float>(corner.y), width, height);
    if (look.blur <= 0) return Pass(view.get(), whole, m_folds.get(), m_dyesView.get());

    if (!m_sharp.target) m_sharp = MakeLayer();
    if (!m_half.target) m_half = MakeLayer();
    const CD3D11_VIEWPORT half(0.0f, 0.0f, width / 2, height / 2);
    const float reach = kMostBlur * std::min(look.blur / 100, 1.0f) / kBlurSteps;
    Pass(m_sharp.target.get(), half, m_folds.get(), m_dyesView.get());
    Spread(reach * height / width, 0);
    Pass(m_half.target.get(), half, m_blur.get(), m_sharp.picture.get());
    Spread(0, reach);
    Pass(view.get(), whole, m_blur.get(), m_half.picture.get());
}

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
