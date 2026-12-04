/**
 * @file FHzbOcclusion.cpp
 * @brief 불투명 깊이로 만든 계층 깊이(HZB)를 CPU로 읽어 와 가려진 프리미티브를 드로 목록에서 빼는 가림 컬링입니다.
 * @ingroup Renderer
 */

#include "FHzbOcclusion.h"

#include "Core/Math/FBox.h"
#include "Core/Math/FVector.h"
#include "Core/Math/FVector4.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Renderer {

    namespace {
        /**
         * @brief HZB 0단계 텍셀 하나가 덮는 픽셀 변의 길이이며 HzbBuild.hlsl과 같아야 합니다.
         */
        constexpr Uint32 HzbBlockSize{8};

        /**
         * @brief 상자가 덮는 텍셀이 한 축에 이 수 이하가 되는 단계에서 비교합니다. 언리얼 HZBOcclusion.usf의 GetScreenRect(..., 4)와 같은 크기입니다.
         */
        constexpr Uint32 MaxTestTexels{4};

        /**
         * @brief 깊이 버퍼는 24비트(한 단계 약 6e-8)로 반올림해 저장하므로, 경계 상자 앞면과 같은 깊이의 면을 가림체로 오판하지 않게 이만큼 더 멀어야 가려진 것으로 봅니다.
         */
        constexpr float DepthTolerance{1.0e-6f};
    }

    /**
     * @brief 경계 상자 전체가 HZB에 기록된 가림체보다 뒤에 있는지 검사합니다.
     */
    bool Renderer::FHzbOcclusionView::IsOccluded(const FBox& Bounds) const {
        if (mLevels.empty() || Bounds.mMinimum.x > Bounds.mMaximum.x || Bounds.mMinimum.y > Bounds.mMaximum.y || Bounds.mMinimum.z > Bounds.mMaximum.z) {
            return false;
        }

        float MinX{1.0f}, MaxX{-1.0f}, MinY{1.0f}, MaxY{-1.0f}, NearestDepth{1.0f};

        for (Index_t Index{}; Index < 8; ++Index) {
            const FVector Point{(Index & 1) ? Bounds.mMaximum.x : Bounds.mMinimum.x, (Index & 2) ? Bounds.mMaximum.y : Bounds.mMinimum.y, (Index & 4) ? Bounds.mMaximum.z : Bounds.mMinimum.z};
            const FVector4 Clip{FVector4{Point, 1.0f} * mViewProjection};

            // 가까운 평면을 넘는 상자는 화면 사각형이 정의되지 않으므로 보이는 것으로 둡니다.
            if (Clip.w <= 1.0e-6f || Clip.z < 0.0f) {
                return false;
            }

            const float InverseW{1.0f / Clip.w};
            MinX = std::min(MinX, Clip.x * InverseW);
            MaxX = std::max(MaxX, Clip.x * InverseW);
            MinY = std::min(MinY, Clip.y * InverseW);
            MaxY = std::max(MaxY, Clip.y * InverseW);
            NearestDepth = std::min(NearestDepth, Clip.z * InverseW);
        }

        // 화면 밖이나 먼 평면 뒤는 절두체 컬링이 판단합니다.
        if (MaxX < -1.0f || MinX > 1.0f || MaxY < -1.0f || MinY > 1.0f || NearestDepth >= 1.0f) {
            return false;
        }

        // 클립 공간 y는 위가 +1이고 픽셀 y는 아래로 늘어나므로 뒤집어 픽셀 사각형을 구한 뒤 0단계 텍셀로 바꿉니다.
        const float Width{static_cast<float>(mWidth)};
        const float Height{static_cast<float>(mHeight)};
        const auto ToTexel{[](float Pixel, float Size) {
            return static_cast<Uint32>(std::clamp(Pixel, 0.0f, Size - 1.0f)) / HzbBlockSize;
        }};

        Uint32 Left{ToTexel((MinX * 0.5f + 0.5f) * Width, Width)};
        Uint32 Right{ToTexel((MaxX * 0.5f + 0.5f) * Width, Width)};
        Uint32 Top{ToTexel((0.5f - MaxY * 0.5f) * Height, Height)};
        Uint32 Bottom{ToTexel((0.5f - MinY * 0.5f) * Height, Height)};
        Index_t Level{};

        while (Level + 1 < mLevels.size() && (Right - Left + 1 > MaxTestTexels || Bottom - Top + 1 > MaxTestTexels)) {
            Left >>= 1;
            Right >>= 1;
            Top >>= 1;
            Bottom >>= 1;
            ++Level;
        }

        // 사각형 안 텍셀의 가장 먼 깊이보다 상자의 가장 가까운 점이 더 멀면 사각형 전체가 가림체 뒤입니다.
        const Core::TArray<float>& Texels{mLevels[Level]};
        const Uint32 Pitch{mLevelSizes[Level][0]};
        float Furthest{};

        for (Uint32 Y{Top}; Y <= Bottom; ++Y) {
            for (Uint32 X{Left}; X <= Right; ++X) {
                Furthest = std::max(Furthest, Texels[std::size_t{Y} * Pitch + X]);
            }
        }

        return NearestDepth > Furthest + DepthTolerance;
    }

    /**
     * @brief 복사가 끝난 가장 최근 HZB를 읽어 와 가림 판정에 쓸 뷰를 반환합니다.
     */
    const Renderer::FHzbOcclusionView* Renderer::FHzbHistory::Fetch(ID3D11DeviceContext* Context, Uint32 Width, Uint32 Height) {
        if (Width != mDepthWidth || Height != mDepthHeight) {
            Reset();

            return nullptr;
        }

        // 복사 이벤트에 신호가 온 회수 중 가장 최근 것 하나만 매핑합니다. 끝나지 않은 텍스처에 Map을 시도하면 드라이버 호출 비용만 듭니다.
        FReadback* Ready{};

        for (FReadback& Readback : mReadbacks) {
            if (Readback.mPending && (Ready == nullptr || Readback.mSerial > Ready->mSerial) && Context->GetData(Readback.mCopied.Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK) {
                Ready = &Readback;
            }
        }

        D3D11_MAPPED_SUBRESOURCE Mapped{};

        if (Ready != nullptr && Context->Map(Ready->mStaging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &Mapped) == S_OK) {
            FReadback& Readback{*Ready};

            const Uint32 HzbWidth{(Width + HzbBlockSize - 1) / HzbBlockSize};
            const Uint32 HzbHeight{(Height + HzbBlockSize - 1) / HzbBlockSize};
            // 단계 배열은 크기가 같으면 매 프레임 다시 할당하지 않고 덮어씁니다.
            mView.mLevelSizes.assign(1, {HzbWidth, HzbHeight});

            while (mView.mLevelSizes.back()[0] > 1 || mView.mLevelSizes.back()[1] > 1) {
                const Core::TStaticArray<Uint32, 2> Below{mView.mLevelSizes.back()};
                mView.mLevelSizes.push_back({(Below[0] + 1) / 2, (Below[1] + 1) / 2});
            }

            mView.mLevels.resize(mView.mLevelSizes.size());

            for (Index_t Level{}; Level < mView.mLevels.size(); ++Level) {
                mView.mLevels[Level].resize(std::size_t{mView.mLevelSizes[Level][0]} * mView.mLevelSizes[Level][1]);
            }

            for (Uint32 Row{}; Row < HzbHeight; ++Row) {
                std::memcpy(mView.mLevels[0].data() + std::size_t{Row} * HzbWidth, static_cast<const Uint8*>(Mapped.pData) + std::size_t{Row} * Mapped.RowPitch, HzbWidth * sizeof(float));
            }

            Context->Unmap(Readback.mStaging.Get(), 0);

            // 위 단계는 아래 단계 2×2의 최댓값이며, 홀수 크기의 마지막 행·열은 남은 텍셀만 봅니다.
            for (Index_t Level{1}; Level < mView.mLevels.size(); ++Level) {
                const Core::TStaticArray<Uint32, 2> Below{mView.mLevelSizes[Level - 1]};
                const Core::TStaticArray<Uint32, 2> Size{mView.mLevelSizes[Level]};
                Core::TArray<float>& Texels{mView.mLevels[Level]};
                const Core::TArray<float>& Source{mView.mLevels[Level - 1]};

                for (Uint32 Y{}; Y < Size[1]; ++Y) {
                    const float* Row0{Source.data() + std::size_t{Y * 2} * Below[0]};
                    const float* Row1{Source.data() + std::size_t{std::min(Y * 2 + 1, Below[1] - 1)} * Below[0]};
                    float* Output{Texels.data() + std::size_t{Y} * Size[0]};

                    for (Uint32 X{}; X < Size[0]; ++X) {
                        const Uint32 X1{std::min(X * 2 + 1, Below[0] - 1)};
                        Output[X] = std::max(std::max(Row0[X * 2], Row0[X1]), std::max(Row1[X * 2], Row1[X1]));
                    }
                }
            }

            mView.mViewProjection = Readback.mViewProjection;
            mView.mWidth = Width;
            mView.mHeight = Height;
            mViewValid = true;

            for (FReadback& Older : mReadbacks) {
                if (Older.mSerial <= Readback.mSerial) {
                    Older.mPending = false;
                }
            }
        }

        return mViewValid ? &mView : nullptr;
    }

    /**
     * @brief 읽어 온 HZB와 대기 중인 회수를 버립니다.
     */
    void Renderer::FHzbHistory::Reset() {
        for (FReadback& Readback : mReadbacks) {
            Readback.mPending = false;
        }

        mViewValid = false;
    }

    /**
     * @brief HzbBuild.hlsl의 컴퓨트 셰이더를 만듭니다.
     */
    bool Renderer::FHzbOcclusion::CreateShaders(ID3D11Device* Device, std::span<const Uint8> ComputeCode) {
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> Shader{};
        Core::FString Error{};

        if (FAILED(Device->CreateComputeShader(ComputeCode.data(), ComputeCode.size(), nullptr, Shader.GetAddressOf())) || !mConstants.Create(Device, Error)) {
            return false;
        }

        mShader = std::move(Shader);

        return true;
    }

    /**
     * @brief 셰이더가 준비돼 HZB를 만들 수 있는지 반환합니다.
     */
    bool Renderer::FHzbOcclusion::IsReady() const {
        return mShader != nullptr;
    }

    /**
     * @brief 깊이 버퍼를 8×8 블록 최댓값으로 줄이고 회수 링의 빈 칸으로 복사합니다.
     */
    void Renderer::FHzbOcclusion::Build(ID3D11Device* Device, ID3D11DeviceContext* Context, Renderer::FHzbHistory& History, ID3D11ShaderResourceView* Depth, Uint32 Width, Uint32 Height, const FMatrix& ViewProjection) {
        if (mShader == nullptr || Depth == nullptr || Width == 0 || Height == 0) {
            return;
        }

        const Uint32 HzbWidth{(Width + HzbBlockSize - 1) / HzbBlockSize};
        const Uint32 HzbHeight{(Height + HzbBlockSize - 1) / HzbBlockSize};

        if (History.mTexture == nullptr || History.mDepthWidth != Width || History.mDepthHeight != Height) {
            History = {};

            D3D11_TEXTURE2D_DESC Description{};
            Description.Width = HzbWidth;
            Description.Height = HzbHeight;
            Description.MipLevels = 1;
            Description.ArraySize = 1;
            Description.Format = DXGI_FORMAT_R32_FLOAT;
            Description.SampleDesc.Count = 1;
            Description.Usage = D3D11_USAGE_DEFAULT;
            Description.BindFlags = D3D11_BIND_UNORDERED_ACCESS;

            if (FAILED(Device->CreateTexture2D(&Description, nullptr, History.mTexture.GetAddressOf())) || FAILED(Device->CreateUnorderedAccessView(History.mTexture.Get(), nullptr, History.mUnorderedAccessView.GetAddressOf()))) {
                History = {};

                return;
            }

            Description.Usage = D3D11_USAGE_STAGING;
            Description.BindFlags = 0;
            Description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

            const D3D11_QUERY_DESC QueryDescription{D3D11_QUERY_EVENT, 0};

            for (FHzbHistory::FReadback& Readback : History.mReadbacks) {
                if (FAILED(Device->CreateTexture2D(&Description, nullptr, Readback.mStaging.GetAddressOf())) || FAILED(Device->CreateQuery(&QueryDescription, Readback.mCopied.GetAddressOf()))) {
                    History = {};

                    return;
                }
            }

            History.mDepthWidth = Width;
            History.mDepthHeight = Height;
        }

        mConstants.Update(Context, {{Width, Height}, {HzbWidth, HzbHeight}});
        mConstants.Bind(Context, RenderCore::EShaderStage::Compute, 0);
        Context->CSSetShader(mShader.Get(), nullptr, 0);
        Context->CSSetShaderResources(0, 1, &Depth);
        Context->CSSetUnorderedAccessViews(0, 1, History.mUnorderedAccessView.GetAddressOf(), nullptr);
        // 그룹 하나가 HZB 텍셀 하나(8×8 픽셀)를 맡습니다.
        Context->Dispatch(HzbWidth, HzbHeight, 1);

        ID3D11ShaderResourceView* EmptyInput{};
        ID3D11UnorderedAccessView* EmptyOutput{};
        Context->CSSetShaderResources(0, 1, &EmptyInput);
        Context->CSSetUnorderedAccessViews(0, 1, &EmptyOutput, nullptr);
        mConstants.Unbind(Context, RenderCore::EShaderStage::Compute, 0);
        Context->CSSetShader(nullptr, nullptr, 0);

        // 아직 읽지 않은 칸이 없으면 가장 오래된 칸을 덮어씁니다. 그 결과는 더 새 HZB가 대신합니다.
        FHzbHistory::FReadback* Target{};

        for (FHzbHistory::FReadback& Readback : History.mReadbacks) {
            if (Target == nullptr || (!Readback.mPending && Target->mPending) || (Readback.mPending == Target->mPending && Readback.mSerial < Target->mSerial)) {
                Target = &Readback;
            }
        }

        Context->CopyResource(Target->mStaging.Get(), History.mTexture.Get());
        Context->End(Target->mCopied.Get());
        Target->mViewProjection = ViewProjection;
        Target->mSerial = ++History.mSerial;
        Target->mPending = true;
    }

}
