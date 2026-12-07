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

    bool Renderer::FDeferredLightingPass::CreateShaders(ID3D11Device* Device, std::span<const Uint8> VertexCode, std::span<const Uint8> PixelCode, std::span<const Uint8> DirectionalProjectionCode, std::span<const Uint8> AmbientOcclusionCode) {
        Microsoft::WRL::ComPtr<ID3D11VertexShader> Vertex{};
        Microsoft::WRL::ComPtr<ID3D11PixelShader> Pixel{};
        Microsoft::WRL::ComPtr<ID3D11PixelShader> DirectionalProjection{};
        Microsoft::WRL::ComPtr<ID3D11PixelShader> AmbientOcclusion{};

        if (FAILED(Device->CreateVertexShader(VertexCode.data(), VertexCode.size(), nullptr, Vertex.GetAddressOf())) || FAILED(Device->CreatePixelShader(PixelCode.data(), PixelCode.size(), nullptr, Pixel.GetAddressOf())) || FAILED(Device->CreatePixelShader(DirectionalProjectionCode.data(), DirectionalProjectionCode.size(), nullptr, DirectionalProjection.GetAddressOf())) || FAILED(Device->CreatePixelShader(AmbientOcclusionCode.data(), AmbientOcclusionCode.size(), nullptr, AmbientOcclusion.GetAddressOf()))) {
            return false;
        }

        mVertexShader = std::move(Vertex);
        mPixelShader = std::move(Pixel);
        mDirectionalProjectionShader = std::move(DirectionalProjection);
        mAmbientOcclusionShader = std::move(AmbientOcclusion);

        return true;
    }

    bool FDeferredLightingPass::ResizeScreenMask(ID3D11DeviceContext* Context, FScreenMask& Mask, Uint32 Width, Uint32 Height, DXGI_FORMAT Format) {
        if (Mask.mResource != nullptr && Mask.mWidth == Width && Mask.mHeight == Height) {
            return true;
        }

        Microsoft::WRL::ComPtr<ID3D11Device> Device{};
        Context->GetDevice(Device.GetAddressOf());

        D3D11_TEXTURE2D_DESC Description{};
        Description.Width = Width;
        Description.Height = Height;
        Description.MipLevels = 1;
        Description.ArraySize = 1;
        Description.Format = Format;
        Description.SampleDesc.Count = 1;
        Description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> Texture{};
        FScreenMask Resized{};

        if (FAILED(Device->CreateTexture2D(&Description, nullptr, Texture.GetAddressOf())) || FAILED(Device->CreateRenderTargetView(Texture.Get(), nullptr, Resized.mTarget.GetAddressOf())) || FAILED(Device->CreateShaderResourceView(Texture.Get(), nullptr, Resized.mResource.GetAddressOf()))) {
            return false;
        }

        Resized.mWidth = Width;
        Resized.mHeight = Height;
        Mask = std::move(Resized);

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
        const Uint32 Width{Target.GetWidth()};
        const Uint32 Height{Target.GetHeight()};
        Constants.mInverseSize = {1.0f / static_cast<float>(Width), 1.0f / static_cast<float>(Height)};
        Constants.mViewMode = static_cast<Uint32>(Mode);

        const bool VisualizeAmbientOcclusion{Mode == Engine::EViewMode::AmbientOcclusion};
        const bool Lit{Mode == Engine::EViewMode::Lit_Phong || Mode == Engine::EViewMode::Lit_Lambert || Mode == Engine::EViewMode::Lit_Gouraud};
        const bool ComputeAmbientOcclusion{Family.mShowFlags.mPrimitives && (VisualizeAmbientOcclusion || (Lit && Family.mShowFlags.mAmbientOcclusion)) && ResizeScreenMask(Context, mAmbientOcclusionMask, (Width + 1u) / 2u, (Height + 1u) / 2u, DXGI_FORMAT_R32G32_UINT)};

        if (ComputeAmbientOcclusion) {
            const FMatrix& Projection{Family.mView.mProjection};
            Constants.mCameraRelativeView = CameraRelativeView;
            Constants.mProjectionDepth = {Projection(2, 2), Projection(3, 2), Projection(2, 3), Projection(3, 3)};
            Constants.mAmbientOcclusionProjection = {Projection(0, 0), Projection(1, 1), 1.0f, 0.0f};
        }

        const bool ProjectDirectional{!VisualizeAmbientOcclusion && Shadows != nullptr && Shadows->GetDirectionalShadowCount() > 0 && ResizeScreenMask(Context, mDirectionalMask, Width, Height, DXGI_FORMAT_R8_UNORM)};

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
        Context->RSSetState(Rasterizer);
        Context->IASetInputLayout(nullptr);
        Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        Context->VSSetShader(mVertexShader.Get(), nullptr, 0);
        Context->PSSetShaderResources(ResourceSlot, static_cast<UINT>(Resources.size()), Resources.data());

        Uint32 DrawCalls{1};
        Core::TStaticArray<ID3D11ShaderResourceView*, 2> ScreenMasks{};

        if (ProjectDirectional) {
            ID3D11RenderTargetView* MaskTarget{mDirectionalMask.mTarget.Get()};
            Context->RSSetViewports(1, &Output.mViewport);
            Context->OMSetRenderTargets(1, &MaskTarget, nullptr);
            Context->PSSetShader(mDirectionalProjectionShader.Get(), nullptr, 0);
            Context->Draw(3, 0);
            ScreenMasks[0] = mDirectionalMask.mResource.Get();
            ++DrawCalls;
        }

        if (ComputeAmbientOcclusion) {
            const D3D11_VIEWPORT OcclusionViewport{0.0f, 0.0f, static_cast<float>(mAmbientOcclusionMask.mWidth), static_cast<float>(mAmbientOcclusionMask.mHeight), 0.0f, 1.0f};
            ID3D11RenderTargetView* OcclusionTarget{mAmbientOcclusionMask.mTarget.Get()};
            Context->RSSetViewports(1, &OcclusionViewport);
            Context->OMSetRenderTargets(1, &OcclusionTarget, nullptr);
            Context->PSSetShader(mAmbientOcclusionShader.Get(), nullptr, 0);
            Context->Draw(3, 0);
            ScreenMasks[1] = mAmbientOcclusionMask.mResource.Get();
            ++DrawCalls;
        }

        constexpr UINT ScreenMaskSlot{19};
        Context->OMSetRenderTargets(1, &Output.mColor, nullptr);
        Context->RSSetViewports(1, &Output.mViewport);
        Context->PSSetShaderResources(ScreenMaskSlot, static_cast<UINT>(ScreenMasks.size()), ScreenMasks.data());
        Context->PSSetShader(mPixelShader.Get(), nullptr, 0);
        Context->Draw(3, 0);

        ScreenMasks.fill(nullptr);
        Context->PSSetShaderResources(ScreenMaskSlot, static_cast<UINT>(ScreenMasks.size()), ScreenMasks.data());
        Resources.fill(nullptr);
        Context->PSSetShaderResources(ResourceSlot, static_cast<UINT>(Resources.size()), Resources.data());

        return DrawCalls;
    }

}
