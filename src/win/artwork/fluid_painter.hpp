#pragma once
// Draws theme::FluidField with Direct3D 11 into any render target: it knows nothing of XAML nor of where the picture is
// shown (fluid_background.*). One thread at a time. A Direct3D failure throws winrt::hresult_error.

#if defined(AMPIFY_WITH_XAML)

#include <d3d11.h>

#include <winrt/base.h>

#include "../../core/theme/fluid_drive.hpp"
#include "../../core/theme/fluid_field.hpp"
#include "../../core/theme/fluid_look.hpp"

namespace ampify::win {

class FluidPainter {
public:
    // `size` is that of the picture, stretched to where it is shown: the folds are soft. Both sides are even.
    FluidPainter(winrt::com_ptr<ID3D11Device> device, SIZE size);

    // The whole picture into `target` from `corner`, in the style, relief and blur of `look`.
    void Draw(ID3D11Texture2D* target, POINT corner, const theme::FluidField& field, const theme::FluidPalette& palette,
              const theme::FluidLook& look);

private:
    // A picture on its way to the blur, half the size.
    struct Layer {
        winrt::com_ptr<ID3D11RenderTargetView> target;
        winrt::com_ptr<ID3D11ShaderResourceView> picture;
    };

    void Upload(const theme::FluidField& field, const theme::FluidPalette& palette, const theme::FluidLook& asked);
    void Spread(float x, float y);
    void Pass(ID3D11RenderTargetView* target, const D3D11_VIEWPORT& viewport, ID3D11PixelShader* shader,
              ID3D11ShaderResourceView* picture);
    Layer MakeLayer() const;

    winrt::com_ptr<ID3D11Device> m_device;
    SIZE m_size;
    winrt::com_ptr<ID3D11DeviceContext> m_context;
    winrt::com_ptr<ID3D11VertexShader> m_cover;
    winrt::com_ptr<ID3D11PixelShader> m_folds;
    winrt::com_ptr<ID3D11SamplerState> m_smooth;
    winrt::com_ptr<ID3D11Buffer> m_look;
    winrt::com_ptr<ID3D11Texture2D> m_dyes;
    winrt::com_ptr<ID3D11ShaderResourceView> m_dyesView;
    winrt::com_ptr<ID3D11PixelShader> m_blur;
    winrt::com_ptr<ID3D11Buffer> m_spread;
    Layer m_sharp;  // made with the first blur
    Layer m_half;   // blurred along the rows
};

}  // namespace ampify::win

#endif  // AMPIFY_WITH_XAML
