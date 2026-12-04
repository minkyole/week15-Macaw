/**
 * @file GBuffer.h
 * @brief 표면 속성 첨부와 스텐실 분류 비트를 정의합니다.
 * @ingroup Renderer
 */

#pragma once

#include "Asset/ETextureFormat.h"
#include "Core/Types.h"

/**
 * @brief GBuffer 첨부 인덱스와 표면 분류 스텐실 비트입니다.
 */
namespace Renderer::GBuffer {

    /**
     * @brief GBuffer의 컬러 첨부 텍스처 개수입니다.
     */
    inline constexpr std::size_t AttachmentCount{6};

    /**
     * @brief 월드 공간 노멀을 저장하는 GBuffer 첨부 인덱스입니다.
     */
    inline constexpr Index_t NormalAttachment{1};

    /**
     * @brief 첨부 하나의 저장 형식입니다.
     */
    struct FAttachmentFormat {
        Asset::ETextureFormat mFormat{}; ///< 픽셀 형식입니다.

        bool mSRGB{}; ///< 8비트 색을 sRGB 곡선으로 저장하면 true이며, 어두운 색의 단계가 촘촘해집니다.
    };

    /**
     * @brief 첨부마다 값 범위에 맞춘 형식이며, 모두 RGBA16Float인 48바이트 대신 픽셀당 32바이트를 씁니다.
     * @details 기본색(0~1, 알파 포함)은 sRGB 8비트, 노멀·광택과 반사율·플래그는 부호와 큰 값이 필요해 16비트 float,
     *          방출·환경광·반사 색은 음수와 알파가 없어 11·11·10비트 float입니다.
     */
    inline constexpr Core::TStaticArray<FAttachmentFormat, AttachmentCount> AttachmentFormats{{
        {Asset::ETextureFormat::RGBA8, true},
        {Asset::ETextureFormat::RGBA16Float, false},
        {Asset::ETextureFormat::RGBA16Float, false},
        {Asset::ETextureFormat::R11G11B10Float, false},
        {Asset::ETextureFormat::R11G11B10Float, false},
        {Asset::ETextureFormat::R11G11B10Float, false},
    }};

    /**
     * @brief 데칼을 받을 표면을 식별하는 스텐실 비트입니다.
     */
    inline constexpr Uint32 ReceivesDecals{1};

    /**
     * @brief GBuffer에 표면 정보를 기록한 픽셀의 스텐실 비트입니다.
     */
    inline constexpr Uint32 Surface{2};

    /**
     * @brief 조명 합성을 생략하는 표면을 식별하는 스텐실 비트입니다.
     */
    inline constexpr Uint32 Prelit{4};

}
