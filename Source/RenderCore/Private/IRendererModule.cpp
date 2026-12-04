/**
 * @file IRendererModule.cpp
 * @brief 엔진과 에디터가 사용하는 렌더러의 수명 및 프레임 제출 인터페이스입니다.
 * @ingroup RenderCore
 */

#include "RenderCore/IRendererModule.h"

namespace RenderCore {

    /**
     * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
     */
    RenderCore::IRendererModule::~IRendererModule() = default;

    bool RenderCore::IRendererModule::UsesForwardShading() const {
        return false;
    }

    /**
     * @brief 현재 그림자 아틀라스의 검사 정보를 반환합니다.
     */
    RenderCore::FShadowAtlasView RenderCore::IRendererModule::GetShadowAtlasView() const {
        return {};
    }

    /**
     * @brief 콘솔에서 조절하는 그림자 렌더링 옵션을 반환합니다.
     */
    RenderCore::FShadowSettings RenderCore::IRendererModule::GetShadowSettings() const {
        return {};
    }

    /**
     * @brief 콘솔에서 조절하는 그림자 렌더링 옵션을 변경합니다.
     */
    void RenderCore::IRendererModule::SetShadowSettings(const RenderCore::FShadowSettings&) {
    }

    /**
     * @brief 불투명 패스 앞에 깊이 프리패스를 그리는지 반환합니다.
     */
    bool RenderCore::IRendererModule::IsDepthPrepassEnabled() const {
        return false;
    }

    /**
     * @brief 불투명 패스 앞에 깊이 프리패스를 그릴지 정합니다.
     */
    void RenderCore::IRendererModule::SetDepthPrepassEnabled(bool) {
    }

    /**
     * @brief 스켈레탈 메시를 GPU 스킨 캐시로 미리 변형하는지 반환합니다.
     */
    bool RenderCore::IRendererModule::IsSkinCacheEnabled() const {
        return false;
    }

    /**
     * @brief 스켈레탈 메시를 GPU 스킨 캐시로 미리 변형할지 정합니다.
     */
    void RenderCore::IRendererModule::SetSkinCacheEnabled(bool) {
    }

    /**
     * @brief 거리에 따라 단순화한 메시 LOD를 고르는지 반환합니다.
     */
    bool RenderCore::IRendererModule::IsMeshLodEnabled() const {
        return false;
    }

    /**
     * @brief 거리에 따라 단순화한 메시 LOD를 고를지 정합니다.
     */
    void RenderCore::IRendererModule::SetMeshLodEnabled(bool) {
    }

    /**
     * @brief 앞 프레임 불투명 깊이로 만든 HZB로 가려진 프리미티브를 빼는지 반환합니다.
     */
    bool RenderCore::IRendererModule::IsHzbOcclusionEnabled() const {
        return false;
    }

    /**
     * @brief 앞 프레임 불투명 깊이로 만든 HZB로 가려진 프리미티브를 뺄지 정합니다.
     */
    void RenderCore::IRendererModule::SetHzbOcclusionEnabled(bool) {
    }

    /**
     * @brief 폰트 메트릭으로 텍스트의 로컬 평면 경계를 계산합니다.
     */
    bool RenderCore::IRendererModule::GetTextBounds(const Core::FString&, FVector2&, FVector2&) const {
        return false;
    }

}
