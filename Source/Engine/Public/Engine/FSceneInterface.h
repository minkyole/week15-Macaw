/**
 * @file FSceneInterface.h
 * @brief 엔진이 렌더 장면의 프리미티브를 추가, 갱신, 제거하는 추상 인터페이스입니다.
 * @ingroup Engine
 */

#pragma once

#include "Core/ReflectionMacros.h"
#include "Core/Guid.h"
#include "Core/FRevision.h"
#include <memory>
#include <span>

struct FMatrix;
struct FBox;

namespace Engine {

    struct FPrimitiveSceneProxy;
    struct FLightSceneProxy;
    struct FHeightFogSceneProxy;
    struct FSkyAtmosphereSceneProxy;
    struct FSkyDomeSceneProxy;
    struct FDecalSceneProxy;
    struct FStaticLightmap;

    /**
     * @brief 엔진이 렌더 장면의 프리미티브를 추가, 갱신, 제거하는 추상 인터페이스입니다.
     * @ingroup Engine
     */
    class FSceneInterface {
    public:

        /**
         * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
         */
        virtual ~FSceneInterface();

    public:

        /**
         * @brief 광원 프록시의 GUID로 렌더 장면에 광원을 추가하거나 교체합니다.
         * @param[in] Proxy 장면에 복사할 광원 상태입니다.
         */
        virtual void AddLight(const Engine::FLightSceneProxy& Proxy);

        /**
         * @brief 지정한 GUID의 광원을 렌더 장면에서 제거합니다.
         * @param[in] Id 제거할 광원의 GUID입니다.
         */
        virtual void RemoveLight(const Core::FGuid& Id);

        virtual void SetStaticLightmap(const std::shared_ptr<const Engine::FStaticLightmap>& Lightmap);

        /**
         * @brief 컴포넌트 GUID를 키로 높이 안개 프록시를 렌더 장면에 추가하거나 교체합니다.
         * @param[in] Proxy 장면에 복사할 높이 안개 프록시입니다.
         */
        virtual void AddHeightFog(const Engine::FHeightFogSceneProxy& Proxy);

        /**
         * @brief 지정한 GUID의 높이 안개 프록시를 렌더 장면에서 제거합니다.
         * @param[in] Id 제거할 안개 컴포넌트의 GUID입니다.
         */
        virtual void RemoveHeightFog(const Core::FGuid& Id);

        virtual void AddSkyAtmosphere(const Engine::FSkyAtmosphereSceneProxy& Proxy);
        virtual void RemoveSkyAtmosphere(const Core::FGuid& Id);

        virtual void AddSkyDome(const Engine::FSkyDomeSceneProxy& Proxy);
        virtual void RemoveSkyDome(const Core::FGuid& Id);

        /**
         * @brief GUID가 같은 데칼 프록시를 갱신하거나 새로 등록합니다.
         * @param Proxy 등록·갱신할 데칼 렌더 프록시입니다.
         */
        virtual void AddDecal(const Engine::FDecalSceneProxy& Proxy);

        /**
         * @brief GUID로 장면의 데칼 프록시를 제거합니다.
         * @param Id 조회 또는 변경할 항목 ID입니다.
         */
        virtual void RemoveDecal(const Core::FGuid& Id);

        /**
         * @brief 프록시의 GUID로 렌더 장면에 프리미티브를 추가하거나 교체합니다.
         * @param[in] Proxy 장면이 소유할 렌더 프록시입니다.
         */
        virtual void AddPrimitive(std::unique_ptr<Engine::FPrimitiveSceneProxy> Proxy) = 0;

        /**
         * @brief 지정한 프리미티브의 월드 행렬과 경계 상자를 갱신합니다.
         * @param[in] Id 장면 프리미티브의 식별자입니다.
         * @param[in] World 프리미티브의 새 월드 변환 행렬입니다.
         * @param[in] Bounds 프리미티브의 새 월드 경계 상자입니다.
         */
        virtual void UpdatePrimitiveTransform(const Core::FGuid& Id, const FMatrix& World, const FBox& Bounds) = 0;

        /**
         * @brief 이미 등록된 스키닝 프리미티브의 포즈만 프록시를 다시 만들지 않고 갱신합니다.
         * @param[in] Id 장면 프리미티브의 식별자입니다.
         * @param[in] SkinMatrices 본 인덱스 순서의 스키닝 행렬입니다.
         * @param[in] PoseRevision 포즈 개정이며 같으면 GPU 업로드를 건너뜁니다.
         * @param[in] Bounds 새 포즈를 감싸는 월드 경계 상자입니다.
         * @return 반영했으면 true이며, 등록된 프록시가 스키닝 프록시가 아니거나 행렬이 맞지 않으면 false입니다.
         */
        virtual bool UpdateSkinnedPose(const Core::FGuid& Id, std::span<const FMatrix> SkinMatrices, Core::FRevision PoseRevision, const FBox& Bounds) = 0;

        /**
         * @brief 식별자에 해당하는 프리미티브와 관련 GPU 리소스를 제거합니다.
         * @param[in] Id 장면 프리미티브의 식별자입니다.
         */
        virtual void RemovePrimitive(const Core::FGuid& Id) = 0;

        /**
         * @brief 현재 장면에 등록된 프리미티브 개수를 반환합니다.
         * @return 현재 장면에 등록된 프리미티브 개수입니다.
         */
        virtual std::size_t GetPrimitiveCount() const = 0;
    };

}
