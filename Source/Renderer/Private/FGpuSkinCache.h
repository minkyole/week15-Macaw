/**
 * @file FGpuSkinCache.h
 * @brief 포즈가 바뀐 스켈레탈 메시를 컴퓨트 셰이더로 한 번만 스키닝해 모든 패스가 공유하게 합니다.
 * @ingroup Renderer
 */

#pragma once

#include "Core/Types.h"
#include "RenderCore/TConstantBuffer.h"

#include <d3d11.h>
#include <wrl/client.h>
#include <span>

namespace Renderer {
    class FScene;

    /**
     * @brief GpuSkinCache.hlsl의 SkinCacheConstants와 같은 배치입니다.
     */
    struct FSkinCacheConstants {
        Uint32 mVertexCount{}; ///< 디스패치가 처리할 정점 수입니다.

        Core::TStaticArray<Uint32, 3> mPadding{}; ///< 16바이트 정렬을 맞추는 여백입니다.
    };

    static_assert(sizeof(Renderer::FSkinCacheConstants) == 16);

    /**
     * @brief 언리얼 FGPUSkinCache처럼 스킨 메시 정점을 프레임 시작에 미리 변형하는 렌더러 자원입니다.
     * @details 스키닝을 정점 셰이더에서 하면 표면 패스와 캐스케이드마다 같은 정점을 다시 변형합니다.
     *          여기서는 포즈 리비전이 바뀐 프리미티브만 정점당 한 번 변형하고, 패스는 결과를 정적 정점처럼 읽습니다.
     */
    class FGpuSkinCache {
    public:
        /**
         * @brief 스키닝 컴퓨트 셰이더를 생성합니다.
         * @param[in] Device 셰이더를 만들 장치입니다.
         * @param[in] ComputeCode 컴파일한 cs_5_0 바이트 코드입니다.
         * @return 생성에 성공하면 true입니다.
         */
        bool CreateShaders(ID3D11Device* Device, std::span<const Uint8> ComputeCode);

        /**
         * @brief 장면의 스킨 프리미티브 중 포즈가 바뀐 것만 다시 스키닝하고 캐시 사용 여부를 갱신합니다.
         * @param[in] Device 출력 버퍼를 만들 장치입니다.
         * @param[in] Context 디스패치할 장치 컨텍스트입니다.
         * @param[in] Scene 갱신할 장면입니다.
         * @param[in] Enabled false이면 모든 캐시를 무효로 표시해 정점 셰이더 스키닝으로 돌아갑니다.
         * @return 이번 호출에서 스키닝한 정점 수입니다.
         */
        Uint32 Update(ID3D11Device* Device, ID3D11DeviceContext* Context, const Renderer::FScene& Scene, bool Enabled);

    private:
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> mShader{}; ///< GpuSkinCache.hlsl의 ComputeMain입니다.

        RenderCore::TConstantBuffer<Renderer::FSkinCacheConstants> mConstants{}; ///< 디스패치마다 바꾸는 정점 수입니다.
    };

}
