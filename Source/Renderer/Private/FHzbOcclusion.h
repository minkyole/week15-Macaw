#pragma once

#include "Core/Math/FMatrix.h"
#include "Core/Math/FVector4.h"
#include "Core/Types.h"
#include "FObjectConstants.h"
#include "RenderCore/TConstantBuffer.h"
#include "RenderCore/TShaderVertexBuffer.h"
#include "RenderCore/TStructuredBuffer.h"

#include <d3d11.h>
#include <cstddef>
#include <span>
#include <wrl/client.h>

namespace Renderer {

    class FHzbPyramid {
    private:
        struct FMip {
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mInput{};
            Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> mOutput{};
        };

    public:
        void Invalidate();
        bool IsBuilt() const;

    private:
        friend class FHzbOcclusion;

    private:
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mInput{};
        Core::TArray<FMip> mMips{};
        FMatrix mViewProjection{};
        Uint32 mWidth{};
        Uint32 mHeight{};
        bool mBuilt{};
    };

    class FHzbOcclusion {
    public:
        struct FDraw {
            Uint32 mFirst{};
            Uint32 mCount{};
            Uint32 mFirstIndex{};
            Uint32 mIndexCount{};
            Uint32 mInstanced{};
        };

        struct FInstance {
            FVector4 mMinimum{};
            FVector4 mMaximum{};
            Renderer::FMeshInstanceData mData{};
        };

    private:
        struct FBuildConstants {
            Core::TStaticArray<Uint32, 2> mInputSize{};
            Core::TStaticArray<Uint32, 2> mOutputSize{};
        };

        struct FCullConstants {
            FMatrix mViewProjection{};
            Core::TStaticArray<Uint32, 2> mDepthSize{};
            Uint32 mMipCount{};
            Uint32 mDrawCount{};
        };

        static_assert(sizeof(FDraw) == 20 && offsetof(FInstance, mData) == 32 && sizeof(FInstance) == 208 && sizeof(Renderer::FMeshInstanceData) == 176);

    public:
        bool CreateShaders(ID3D11Device* Device, std::span<const Uint8> BuildCode, std::span<const Uint8> ReduceCode, std::span<const Uint8> CullCode);
        bool IsReady() const;

        bool Build(ID3D11Device* Device, ID3D11DeviceContext* Context, Renderer::FHzbPyramid& Pyramid, ID3D11ShaderResourceView* Depth, Uint32 Width, Uint32 Height, const FMatrix& ViewProjection);
        ID3D11Buffer* Cull(ID3D11Device* Device, ID3D11DeviceContext* Context, const Renderer::FHzbPyramid& Pyramid, std::span<const FDraw> Draws, std::span<const FInstance> Instances, bool HasInstancing);

    private:
        bool CreatePyramid(ID3D11Device* Device, Renderer::FHzbPyramid& Pyramid, Uint32 Width, Uint32 Height) const;
        bool ReserveArguments(ID3D11Device* Device, Uint32 DrawCount);

    private:
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> mBuildShader{};
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> mReduceShader{};
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> mCullShader{};
        RenderCore::TConstantBuffer<FBuildConstants> mBuildConstants{};
        RenderCore::TConstantBuffer<FCullConstants> mCullConstants{};
        RenderCore::TStructuredBuffer<FDraw> mDraws{};
        RenderCore::TStructuredBuffer<FInstance> mInstances{};
        RenderCore::TRWVertexBuffer<Renderer::FMeshInstanceData> mVisibleInstances{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> mArguments{};
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> mArgumentOutput{};
        Uint32 mDrawCapacity{};
    };

}
