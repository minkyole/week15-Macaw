/**
 * @file FHzbOcclusion.h
 * @brief 불투명 깊이로 만든 계층 깊이(HZB)를 CPU로 읽어 와 가려진 프리미티브를 드로 목록에서 빼는 가림 컬링입니다.
 * @ingroup Renderer
 */

#pragma once

#include "Core/Math/FMatrix.h"
#include "Core/Types.h"
#include "RenderCore/TConstantBuffer.h"

#include <d3d11.h>
#include <wrl/client.h>
#include <span>

struct FBox;

namespace Renderer {

    /**
     * @brief HZB 첫 단계를 만드는 컴퓨트 셰이더 상수입니다.
     */
    struct FHzbConstants {
        Core::TStaticArray<Uint32, 2> mDepthSize{}; ///< 원본 깊이 버퍼의 픽셀 크기입니다.

        Core::TStaticArray<Uint32, 2> mHzbSize{}; ///< 8×8 픽셀 블록 단위의 첫 단계 크기입니다.
    };

    static_assert(sizeof(Renderer::FHzbConstants) == 16);

    /**
     * @brief CPU로 읽어 온 한 프레임의 HZB와 그 프레임의 뷰·투영입니다.
     * @details 경계 상자를 HZB를 만든 프레임의 카메라로 투영해 같은 시점의 깊이와 비교하므로 카메라가 움직여도 비교 자체는 어긋나지 않습니다.
     */
    class FHzbOcclusionView {
    public:
        /**
         * @brief 경계 상자 전체가 HZB에 기록된 가림체보다 뒤에 있는지 검사합니다.
         * @param[in] Bounds 월드 공간 경계 상자입니다.
         * @return 확실히 가려졌으면 true이며, 가까운 평면을 넘거나 화면 밖이면 판단하지 않고 false입니다.
         */
        bool IsOccluded(const FBox& Bounds) const;

    private:
        friend class FHzbHistory;

        FMatrix mViewProjection{}; ///< HZB를 만든 프레임의 뷰·투영입니다.

        Uint32 mWidth{}; ///< HZB를 만든 깊이 버퍼의 가로 픽셀 수입니다.

        Uint32 mHeight{}; ///< HZB를 만든 깊이 버퍼의 세로 픽셀 수입니다.

        Core::TArray<Core::TArray<float>> mLevels{}; ///< 단계마다 아래 단계 2×2의 가장 먼 깊이이며, 0단계 텍셀 하나가 8×8 픽셀입니다.

        Core::TArray<Core::TStaticArray<Uint32, 2>> mLevelSizes{}; ///< 단계마다 텍셀 수입니다.
    };

    /**
     * @brief 렌더 타깃 하나에 딸린 HZB 텍스처와 CPU 회수 링입니다.
     * @details GPU가 복사를 끝낸 회수 텍스처만 기다리지 않고 읽으므로 결과는 보통 1~2프레임 늦습니다. 언리얼 FHZBOcclusionTester도 앞 프레임 결과를 씁니다.
     */
    class FHzbHistory {
    public:
        /**
         * @brief 복사가 끝난 가장 최근 HZB를 읽어 와 가림 판정에 쓸 뷰를 반환합니다.
         * @param[in] Context 회수 텍스처를 매핑할 컨텍스트입니다.
         * @param[in] Width 현재 깊이 버퍼의 가로 픽셀 수입니다.
         * @param[in] Height 현재 깊이 버퍼의 세로 픽셀 수입니다.
         * @return 쓸 수 있는 HZB가 없으면 nullptr입니다.
         */
        const Renderer::FHzbOcclusionView* Fetch(ID3D11DeviceContext* Context, Uint32 Width, Uint32 Height);

        /**
         * @brief 읽어 온 HZB와 대기 중인 회수를 버립니다. 가림 컬링을 끈 프레임처럼 깊이가 이어지지 않을 때 부릅니다.
         */
        void Reset();

    private:
        friend class FHzbOcclusion;

        struct FReadback {
            Microsoft::WRL::ComPtr<ID3D11Texture2D> mStaging{}; ///< CPU가 읽는 복사본입니다.

            Microsoft::WRL::ComPtr<ID3D11Query> mCopied{}; ///< 복사 뒤에 넣은 이벤트이며, 신호가 오면 기다리지 않고 매핑할 수 있습니다.

            FMatrix mViewProjection{}; ///< 복사한 HZB를 만든 프레임의 뷰·투영입니다.

            Uint64 mSerial{}; ///< 만든 순서이며 클수록 최근입니다.

            bool mPending{}; ///< 복사했지만 아직 읽지 않았으면 true입니다.
        };

        Microsoft::WRL::ComPtr<ID3D11Texture2D> mTexture{}; ///< 컴퓨트 셰이더가 쓰는 0단계 텍스처입니다.

        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> mUnorderedAccessView{}; ///< mTexture의 쓰기 뷰입니다.

        Core::TStaticArray<FReadback, 3> mReadbacks{}; ///< GPU를 기다리지 않도록 프레임마다 돌려 쓰는 회수 텍스처입니다.

        Uint64 mSerial{}; ///< 마지막으로 만든 HZB의 순서입니다.

        Uint32 mDepthWidth{}; ///< 텍스처를 만든 깊이 버퍼의 가로 픽셀 수입니다.

        Uint32 mDepthHeight{}; ///< 텍스처를 만든 깊이 버퍼의 세로 픽셀 수입니다.

        Renderer::FHzbOcclusionView mView{}; ///< 마지막으로 읽어 온 HZB입니다.

        bool mViewValid{}; ///< mView를 쓸 수 있으면 true입니다.
    };

    /**
     * @brief 조명 패스 뒤 불투명 깊이로 HZB 첫 단계를 만들고 회수 텍스처로 복사합니다.
     */
    class FHzbOcclusion {
    public:
        /**
         * @brief HzbBuild.hlsl의 컴퓨트 셰이더를 만듭니다.
         * @param[in] Device 셰이더를 만들 장치입니다.
         * @param[in] ComputeCode 컴파일된 바이트 코드입니다.
         * @return 성공하면 true입니다.
         */
        bool CreateShaders(ID3D11Device* Device, std::span<const Uint8> ComputeCode);

        /**
         * @brief 셰이더가 준비돼 HZB를 만들 수 있는지 반환합니다.
         */
        bool IsReady() const;

        /**
         * @brief 깊이 버퍼를 8×8 블록 최댓값으로 줄이고 회수 링의 빈 칸으로 복사합니다.
         * @param[in] Device 텍스처를 만들 장치입니다.
         * @param[in] Context 디스패치할 컨텍스트이며, 호출 전에 깊이 버퍼를 출력에서 떼어야 합니다.
         * @param[in,out] History 결과를 담을 렌더 타깃의 기록입니다.
         * @param[in] Depth 깊이 버퍼의 셰이더 리소스 뷰입니다.
         * @param[in] Width 깊이 버퍼의 가로 픽셀 수입니다.
         * @param[in] Height 깊이 버퍼의 세로 픽셀 수입니다.
         * @param[in] ViewProjection 깊이를 그린 뷰·투영입니다.
         */
        void Build(ID3D11Device* Device, ID3D11DeviceContext* Context, Renderer::FHzbHistory& History, ID3D11ShaderResourceView* Depth, Uint32 Width, Uint32 Height, const FMatrix& ViewProjection);

    private:
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> mShader{}; ///< HzbBuild.hlsl의 ComputeMain입니다.

        RenderCore::TConstantBuffer<Renderer::FHzbConstants> mConstants{}; ///< 깊이와 HZB 크기입니다.
    };

}
