#include "FHzbOcclusion.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace Renderer {

    namespace {
        constexpr Uint32 HzbBlockSize{8};
        constexpr Uint32 CullDispatchWidth{256};
        constexpr Uint32 InstanceSlot{4};

        Uint32 DivideRoundUp(Uint32 Value, Uint32 Divisor) {
            return (Value + Divisor - 1) / Divisor;
        }
    }

    void Renderer::FHzbPyramid::Invalidate() {
        mBuilt = false;
    }

    bool Renderer::FHzbPyramid::IsBuilt() const {
        return mBuilt;
    }

    bool Renderer::FHzbOcclusion::CreateShaders(ID3D11Device* Device, std::span<const Uint8> BuildCode, std::span<const Uint8> ReduceCode, std::span<const Uint8> CullCode) {
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> BuildShader{};
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> ReduceShader{};
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> CullShader{};
        Core::FString Error{};

        if (FAILED(Device->CreateComputeShader(BuildCode.data(), BuildCode.size(), nullptr, BuildShader.GetAddressOf())) || FAILED(Device->CreateComputeShader(ReduceCode.data(), ReduceCode.size(), nullptr, ReduceShader.GetAddressOf())) || FAILED(Device->CreateComputeShader(CullCode.data(), CullCode.size(), nullptr, CullShader.GetAddressOf())) || !mBuildConstants.Create(Device, Error) || !mCullConstants.Create(Device, Error)) {
            return false;
        }

        mBuildShader = std::move(BuildShader);
        mReduceShader = std::move(ReduceShader);
        mCullShader = std::move(CullShader);

        return true;
    }

    bool Renderer::FHzbOcclusion::IsReady() const {
        return mCullShader != nullptr;
    }

    bool Renderer::FHzbOcclusion::Build(ID3D11Device* Device, ID3D11DeviceContext* Context, Renderer::FHzbPyramid& Pyramid, ID3D11ShaderResourceView* Depth, Uint32 Width, Uint32 Height, const FMatrix& ViewProjection) {
        Pyramid.Invalidate();

        if (!IsReady() || Depth == nullptr || Width == 0 || Height == 0 || !CreatePyramid(Device, Pyramid, Width, Height)) {
            return false;
        }

        Context->OMSetRenderTargets(0, nullptr, nullptr);

        Core::TStaticArray<Uint32, 2> InputSize{Width, Height};
        Core::TStaticArray<Uint32, 2> OutputSize{DivideRoundUp(Width, HzbBlockSize), DivideRoundUp(Height, HzbBlockSize)};
        ID3D11ShaderResourceView* Input{Depth};
        ID3D11ShaderResourceView* EmptyInput{};
        ID3D11UnorderedAccessView* EmptyOutput{};

        mBuildConstants.Bind(Context, RenderCore::EShaderStage::Compute, 0);

        for (Index_t Level{}; Level < Pyramid.mMips.size(); ++Level) {
            const FHzbPyramid::FMip& Mip{Pyramid.mMips[Level]};
            const bool BaseLevel{Level == 0};
            const Uint32 TexelsPerGroup{BaseLevel ? 1u : HzbBlockSize};

            mBuildConstants.Update(Context, {InputSize, OutputSize});
            Context->CSSetShader(BaseLevel ? mBuildShader.Get() : mReduceShader.Get(), nullptr, 0);
            Context->CSSetShaderResources(0, 1, &Input);
            Context->CSSetUnorderedAccessViews(0, 1, Mip.mOutput.GetAddressOf(), nullptr);
            Context->Dispatch(DivideRoundUp(OutputSize[0], TexelsPerGroup), DivideRoundUp(OutputSize[1], TexelsPerGroup), 1);
            Context->CSSetShaderResources(0, 1, &EmptyInput);
            Context->CSSetUnorderedAccessViews(0, 1, &EmptyOutput, nullptr);

            Input = Mip.mInput.Get();
            InputSize = OutputSize;
            OutputSize = {DivideRoundUp(InputSize[0], 2), DivideRoundUp(InputSize[1], 2)};
        }

        mBuildConstants.Unbind(Context, RenderCore::EShaderStage::Compute, 0);
        Context->CSSetShader(nullptr, nullptr, 0);
        Pyramid.mViewProjection = ViewProjection;
        Pyramid.mBuilt = true;

        return true;
    }

    ID3D11Buffer* Renderer::FHzbOcclusion::Cull(ID3D11Device* Device, ID3D11DeviceContext* Context, const Renderer::FHzbPyramid& Pyramid, std::span<const FDraw> Draws, std::span<const FInstance> Instances, bool HasInstancing) {
        constexpr Uint32 MaxDrawCount{CullDispatchWidth * D3D11_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION};

        if (!Pyramid.IsBuilt() || Draws.empty() || Draws.size() > MaxDrawCount) {
            return nullptr;
        }

        const Uint32 DrawCount{static_cast<Uint32>(Draws.size())};
        Core::FString Error{};

        if (!ReserveArguments(Device, DrawCount) || !mVisibleInstances.Reserve(Device, std::bit_ceil(HasInstancing ? Instances.size() : std::size_t{1}), Error) || !mDraws.Upload(Context, Draws, Error) || !mInstances.Upload(Context, Instances, Error)) {
            return nullptr;
        }

        const Core::TStaticArray<ID3D11UnorderedAccessView*, 2> Outputs{mArgumentOutput.Get(), mVisibleInstances.GetUnorderedAccessView()};
        ID3D11ShaderResourceView* Hzb{Pyramid.mInput.Get()};

        mCullConstants.Update(Context, {Pyramid.mViewProjection, {Pyramid.mWidth, Pyramid.mHeight}, static_cast<Uint32>(Pyramid.mMips.size()), DrawCount});
        mCullConstants.Bind(Context, RenderCore::EShaderStage::Compute, 0);
        Context->CSSetShader(mCullShader.Get(), nullptr, 0);
        Context->CSSetShaderResources(0, 1, &Hzb);
        mDraws.Bind(Context, RenderCore::EShaderStage::Compute, 1);
        mInstances.Bind(Context, RenderCore::EShaderStage::Compute, 2);
        Context->CSSetUnorderedAccessViews(0, static_cast<UINT>(Outputs.size()), Outputs.data(), nullptr);
        Context->Dispatch(std::min(DrawCount, CullDispatchWidth), DivideRoundUp(DrawCount, CullDispatchWidth), 1);

        const Core::TStaticArray<ID3D11ShaderResourceView*, 3> EmptyInputs{};
        const Core::TStaticArray<ID3D11UnorderedAccessView*, 2> EmptyOutputs{};
        Context->CSSetUnorderedAccessViews(0, static_cast<UINT>(EmptyOutputs.size()), EmptyOutputs.data(), nullptr);
        Context->CSSetShaderResources(0, static_cast<UINT>(EmptyInputs.size()), EmptyInputs.data());
        mCullConstants.Unbind(Context, RenderCore::EShaderStage::Compute, 0);
        Context->CSSetShader(nullptr, nullptr, 0);

        if (HasInstancing) {
            mVisibleInstances.Bind(Context, InstanceSlot);
        }

        return mArguments.Get();
    }

    bool Renderer::FHzbOcclusion::CreatePyramid(ID3D11Device* Device, Renderer::FHzbPyramid& Pyramid, Uint32 Width, Uint32 Height) const {
        if (Pyramid.mWidth == Width && Pyramid.mHeight == Height && Pyramid.mInput != nullptr) {
            return true;
        }

        D3D11_TEXTURE2D_DESC Description{};
        Description.Width = std::bit_ceil(DivideRoundUp(Width, HzbBlockSize));
        Description.Height = std::bit_ceil(DivideRoundUp(Height, HzbBlockSize));
        Description.MipLevels = std::bit_width(std::max(Description.Width, Description.Height));
        Description.ArraySize = 1;
        Description.Format = DXGI_FORMAT_R32_FLOAT;
        Description.SampleDesc.Count = 1;
        Description.Usage = D3D11_USAGE_DEFAULT;
        Description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;

        Renderer::FHzbPyramid Resources{};
        Microsoft::WRL::ComPtr<ID3D11Texture2D> Texture{};

        if (FAILED(Device->CreateTexture2D(&Description, nullptr, Texture.GetAddressOf())) || FAILED(Device->CreateShaderResourceView(Texture.Get(), nullptr, Resources.mInput.GetAddressOf()))) {
            return false;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC InputDescription{};
        InputDescription.Format = Description.Format;
        InputDescription.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        InputDescription.Texture2D.MipLevels = 1;

        D3D11_UNORDERED_ACCESS_VIEW_DESC OutputDescription{};
        OutputDescription.Format = Description.Format;
        OutputDescription.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;

        Resources.mMips.resize(Description.MipLevels);

        for (Uint32 Level{}; Level < Description.MipLevels; ++Level) {
            FHzbPyramid::FMip& Mip{Resources.mMips[Level]};
            InputDescription.Texture2D.MostDetailedMip = Level;
            OutputDescription.Texture2D.MipSlice = Level;

            if (FAILED(Device->CreateShaderResourceView(Texture.Get(), &InputDescription, Mip.mInput.GetAddressOf())) || FAILED(Device->CreateUnorderedAccessView(Texture.Get(), &OutputDescription, Mip.mOutput.GetAddressOf()))) {
                return false;
            }
        }

        Resources.mWidth = Width;
        Resources.mHeight = Height;
        Pyramid = std::move(Resources);

        return true;
    }

    bool Renderer::FHzbOcclusion::ReserveArguments(ID3D11Device* Device, Uint32 DrawCount) {
        if (DrawCount <= mDrawCapacity) {
            return true;
        }

        constexpr Uint32 ArgumentBytes{sizeof(D3D11_DRAW_INDEXED_INSTANCED_INDIRECT_ARGS)};
        static_assert(ArgumentBytes == 20);

        const Uint32 Capacity{std::bit_ceil(DrawCount)};
        D3D11_BUFFER_DESC BufferDescription{};
        BufferDescription.ByteWidth = Capacity * ArgumentBytes;
        BufferDescription.Usage = D3D11_USAGE_DEFAULT;
        BufferDescription.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        BufferDescription.MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;

        D3D11_UNORDERED_ACCESS_VIEW_DESC ViewDescription{};
        ViewDescription.Format = DXGI_FORMAT_R32_TYPELESS;
        ViewDescription.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        ViewDescription.Buffer.NumElements = BufferDescription.ByteWidth / sizeof(Uint32);
        ViewDescription.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;

        Microsoft::WRL::ComPtr<ID3D11Buffer> Buffer{};
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> Output{};

        if (FAILED(Device->CreateBuffer(&BufferDescription, nullptr, Buffer.GetAddressOf())) || FAILED(Device->CreateUnorderedAccessView(Buffer.Get(), &ViewDescription, Output.GetAddressOf()))) {
            return false;
        }

        mArguments = std::move(Buffer);
        mArgumentOutput = std::move(Output);
        mDrawCapacity = Capacity;

        return true;
    }

}
