/**
 * @file FDeferredLightingPass.cpp
 * @brief GBuffer를 읽어 조명 결과 또는 선택한 버퍼 시각화를 출력합니다.
 * @ingroup Renderer
 */

#include "Core/Types.h"
#include "FDeferredLightingPass.h"

#include "Engine/FSceneViewFamily.h"
#include "FPassTarget.h"
#include "FShadowResources.h"
#include "RenderTarget.h"

namespace Renderer {

    bool Renderer::FDeferredLightingPass::Initialize(ID3D11Device* Device) {
        Core::FString Error{};

        return mConstants.Create(Device, Error);
    }

    bool Renderer::FDeferredLightingPass::CreateShaders(ID3D11Device* Device, std::span<const Uint8> VertexCode, std::span<const Uint8> PixelCode, std::span<const Uint8> DirectionalProjectionCode) {
        Microsoft::WRL::ComPtr<ID3D11VertexShader> Vertex{};
        Microsoft::WRL::ComPtr<ID3D11PixelShader> Pixel{};
        Microsoft::WRL::ComPtr<ID3D11PixelShader> DirectionalProjection{};

        if (FAILED(Device->CreateVertexShader(VertexCode.data(), VertexCode.size(), nullptr, Vertex.GetAddressOf())) || FAILED(Device->CreatePixelShader(PixelCode.data(), PixelCode.size(), nullptr, Pixel.GetAddressOf())) || FAILED(Device->CreatePixelShader(DirectionalProjectionCode.data(), DirectionalProjectionCode.size(), nullptr, DirectionalProjection.GetAddressOf()))) {
            return false;
        }

        mVertexShader = std::move(Vertex);
        mPixelShader = std::move(Pixel);
        mDirectionalProjectionShader = std::move(DirectionalProjection);

        return true;
    }

    bool FDeferredLightingPass::ResizeDirectionalMask(ID3D11DeviceContext* Context, Uint32 Width, Uint32 Height) {
        if (mDirectionalMaskResource != nullptr && mDirectionalMaskWidth == Width && mDirectionalMaskHeight == Height) {
            return true;
        }

        Microsoft::WRL::ComPtr<ID3D11Device> Device{};
        Context->GetDevice(Device.GetAddressOf());

        D3D11_TEXTURE2D_DESC Description{};
        Description.Width = Width;
        Description.Height = Height;
        Description.MipLevels = 1;
        Description.ArraySize = 1;
        Description.Format = DXGI_FORMAT_R8_UNORM;
        Description.SampleDesc.Count = 1;
        Description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> Mask{};
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> Target{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> Resource{};

        if (FAILED(Device->CreateTexture2D(&Description, nullptr, Mask.GetAddressOf())) || FAILED(Device->CreateRenderTargetView(Mask.Get(), nullptr, Target.GetAddressOf())) || FAILED(Device->CreateShaderResourceView(Mask.Get(), nullptr, Resource.GetAddressOf()))) {
            return false;
        }

        mDirectionalMaskTarget = std::move(Target);
        mDirectionalMaskResource = std::move(Resource);
        mDirectionalMaskWidth = Width;
        mDirectionalMaskHeight = Height;
        return true;
    }

    Uint32 Renderer::FDeferredLightingPass::Render(ID3D11DeviceContext* Context, const Renderer::FDXRenderTarget& Target, const Renderer::FPassTarget& Output, const Engine::FSceneViewFamily& Family, ID3D11RasterizerState* Rasterizer, const FShadowResources* Shadows) {
        FConstants Constants{};
        FMatrix CameraRelativeView{Family.mView.mView};
        CameraRelativeView(3, 0) = 0.0f;
        CameraRelativeView(3, 1) = 0.0f;
        CameraRelativeView(3, 2) = 0.0f;

        if (!(CameraRelativeView * Family.mView.mProjection).TryInverse(Constants.mInverseCameraRelativeViewProjection)) {
            return 0;
        }

        Constants.mViewOrigin = {Family.mView.mLocation, 0.0f};
        const Engine::EViewMode Mode{Family.mViewMode == Engine::EViewMode::Wireframe ? Engine::EViewMode::Unlit : Family.mViewMode};
        Constants.mInverseSize = {1.0f / static_cast<float>(Target.GetWidth()), 1.0f / static_cast<float>(Target.GetHeight())};
        Constants.mViewMode = static_cast<Uint32>(Mode);
        const bool ProjectDirectional{Shadows != nullptr && Shadows->GetDirectionalShadowCount() > 0 && ResizeDirectionalMask(Context, Target.GetWidth(), Target.GetHeight())};
        if (ProjectDirectional) {
            Constants.mDirectionalShadowCount = Shadows->GetDirectionalShadowCount();
            Constants.mDirectionalShadowStart = Shadows->GetDirectionalShadowStart();
            const FVector& Direction{Shadows->GetDirectionalShadowDirection()};
            Constants.mDirectionalShadowDirection = {Direction.x, Direction.y, Direction.z};
        }

        mConstants.Update(Context, Constants);
        mConstants.Bind(Context, RenderCore::EShaderStage::Pixel, 0);

        constexpr UINT ResourceSlot{11};
        Core::TStaticArray<ID3D11ShaderResourceView*, Renderer::GBuffer::AttachmentCount + 2> Resources{};

        for (Index_t Index{}; Index < Target.GetGBuffer().size(); ++Index) {
            Resources[Index] = Target.GetGBuffer()[Index]->GetShaderResourceView();
        }

        Resources[Renderer::GBuffer::AttachmentCount] = Target.GetSceneDepth()->GetShaderResourceView();
        Resources[Renderer::GBuffer::AttachmentCount + 1] = Target.GetStencilResource();

        Context->OMSetRenderTargets(1, &Output.mColor, nullptr);
        Context->OMSetDepthStencilState(nullptr, 0);
        Context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
        Context->RSSetViewports(1, &Output.mViewport);
        Context->RSSetState(Rasterizer);
        Context->IASetInputLayout(nullptr);
        Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        Context->VSSetShader(mVertexShader.Get(), nullptr, 0);
        Context->PSSetShaderResources(ResourceSlot, static_cast<UINT>(Resources.size()), Resources.data());

        constexpr UINT DirectionalMaskSlot{19};
        ID3D11ShaderResourceView* MaskResource{};
        if (ProjectDirectional) {
            ID3D11RenderTargetView* MaskTarget{mDirectionalMaskTarget.Get()};
            Context->OMSetRenderTargets(1, &MaskTarget, nullptr);
            Context->PSSetShader(mDirectionalProjectionShader.Get(), nullptr, 0);
            Context->Draw(3, 0);
            Context->OMSetRenderTargets(1, &Output.mColor, nullptr);

            MaskResource = mDirectionalMaskResource.Get();
            Context->PSSetShaderResources(DirectionalMaskSlot, 1, &MaskResource);
        }

        Context->PSSetShader(mPixelShader.Get(), nullptr, 0);
        Context->Draw(3, 0);

        if (ProjectDirectional) {
            MaskResource = nullptr;
            Context->PSSetShaderResources(DirectionalMaskSlot, 1, &MaskResource);
        }

        Resources.fill(nullptr);
        Context->PSSetShaderResources(ResourceSlot, static_cast<UINT>(Resources.size()), Resources.data());

        return ProjectDirectional ? 2 : 1;
    }

}
