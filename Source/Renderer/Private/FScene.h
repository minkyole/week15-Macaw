/**
 * @file FScene.h
 * @brief 프리미티브 프록시와 객체 상수 버퍼를 소유하는 Direct3D 11 렌더 장면입니다.
 * @ingroup Renderer
 */

#pragma once

#include "Core/Types.h"
#include "Core/ReflectionMacros.h"
#include "Engine/FSceneInterface.h"
#include "Core/GuidHash.h"
#include "Core/FRevision.h"
#include "FScenePrimitive.h"
#include "Engine/FLightSceneProxy.h"
#include "Engine/FHeightFogSceneProxy.h"
#include "Engine/FSkyAtmosphereSceneProxy.h"
#include "Engine/FSkyDomeSceneProxy.h"
#include "Engine/FDecalSceneProxy.h"

#include <d3d11.h>
#include <wrl/client.h>

namespace Engine {
    class FSkeletalMeshSceneProxy;
}

namespace Renderer {

    /**
     * @brief 프리미티브 프록시와 객체 상수 버퍼를 소유하는 Direct3D 11 렌더 장면입니다.
     * @ingroup Renderer
     */
    class FScene final : public Engine::FSceneInterface {
    public:
        struct FPrimitiveVisibilityData {
        public:
            explicit FPrimitiveVisibilityData(const Engine::FPrimitiveSceneProxy& Proxy);

        public:
            const FBox& GetBounds() const;
            void SetBounds(const FBox& Bounds);

            bool IsMeshPassCandidate() const;
            bool HasParticles() const;
            bool CastsShadow() const;
            bool ReceivesShadow() const;
            bool IsWithinDrawDistance(const FVector& ViewLocation) const;

        private:
            FBox mBounds{};
            float mDrawDistanceSquared{};
            bool mMesh{};
            bool mParticles{};
            bool mCastShadow{};
            bool mReceiveShadow{};
        };

    public:

        /**
         * @brief FScene의 초기 상태와 전달받은 의존성을 구성합니다.
         * @param[in,out] Device 리소스 생성에 사용할 Direct3D 11 장치입니다.
         * @param[in,out] Context GPU 명령을 기록할 Direct3D 11 장치 컨텍스트입니다.
         */
        FScene(ID3D11Device* Device, ID3D11DeviceContext* Context);

        /**
         * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
         */
        ~FScene() override;

    public:

        /**
         * @brief 광원 프록시의 GUID로 렌더 장면에 광원을 추가하거나 교체합니다.
         * @param[in] Proxy 장면에 복사할 광원 상태입니다.
         */
        void AddLight(const Engine::FLightSceneProxy& Proxy) override;

        void SetStaticLightmap(const std::shared_ptr<const Engine::FStaticLightmap>& Lightmap) override;
        const Engine::FStaticLightmap* GetStaticLightmap() const;
        ID3D11ShaderResourceView* GetStaticLightmapView() const;
        ID3D11ShaderResourceView* GetStaticLocalShadowView() const;
        Uint32 GetStaticLocalShadowIndex(const Engine::FLightSceneProxy& Light) const;
        std::size_t GetLightmapResourceBytes() const;

        /**
         * @brief 지정한 GUID의 광원을 렌더 장면에서 제거합니다.
         * @param[in] Id 제거할 광원의 GUID입니다.
         */
        void RemoveLight(const Core::FGuid& Id) override;

        /**
         * @brief 장면에 등록된 광원 목록을 반환합니다.
         * @return 장면이 유지하는 광원 프록시 배열의 참조입니다.
         */
        const Core::TArray<Engine::FLightSceneProxy>& GetLights() const;

        /**
         * @brief 컴포넌트 GUID를 키로 높이 안개 프록시를 렌더 장면에 추가하거나 교체합니다.
         * @param[in] Proxy 장면에 복사할 높이 안개 프록시입니다.
         */
        void AddHeightFog(const Engine::FHeightFogSceneProxy& Proxy) override;

        /**
         * @brief 지정한 GUID의 높이 안개 프록시를 렌더 장면에서 제거합니다.
         * @param[in] Id 제거할 안개 컴포넌트의 GUID입니다.
         */
        void RemoveHeightFog(const Core::FGuid& Id) override;

        /**
         * @brief 현재 렌더 장면에 등록된 높이 안개 프록시 목록을 조회합니다.
         * @return 장면이 소유하는 안개 프록시 목록의 읽기 전용 참조입니다.
         */
        const Core::TArray<Engine::FHeightFogSceneProxy>& GetHeightFogs() const;

        void AddSkyAtmosphere(const Engine::FSkyAtmosphereSceneProxy& Proxy) override;
        void RemoveSkyAtmosphere(const Core::FGuid& Id) override;
        const Engine::FSkyAtmosphereSceneProxy* GetSkyAtmosphere() const;
        const Engine::FLightSceneProxy* GetAtmosphereSunLight() const;

        void AddSkyDome(const Engine::FSkyDomeSceneProxy& Proxy) override;
        void RemoveSkyDome(const Core::FGuid& Id) override;
        const Engine::FSkyDomeSceneProxy* GetSkyDome() const;

        /**
         * @brief GUID가 같은 데칼 프록시를 갱신하거나 새로 등록합니다.
         * @param Proxy 등록·갱신할 데칼 렌더 프록시입니다.
         */
        void AddDecal(const Engine::FDecalSceneProxy& Proxy) override;

        /**
         * @brief GUID로 장면의 데칼 프록시를 제거합니다.
         * @param Id 조회 또는 변경할 항목 ID입니다.
         */
        void RemoveDecal(const Core::FGuid& Id) override;

        /**
         * @brief 장면에 등록된 데칼 프록시 목록을 반환합니다.
         * @return 장면 소유 배열의 읽기 전용 참조입니다.
         */
        const Core::TArray<Engine::FDecalSceneProxy>& GetDecals() const;

        /**
         * @copydoc Engine::FSceneInterface::AddPrimitive
         */
        void AddPrimitive(std::unique_ptr<Engine::FPrimitiveSceneProxy> Proxy) override;

        /**
         * @brief 지정한 프리미티브의 월드 행렬과 경계 상자를 갱신합니다.
         * @param[in] Id 장면 프리미티브의 식별자입니다.
         * @param[in] World 프리미티브의 새 월드 변환 행렬입니다.
         * @param[in] Bounds 프리미티브의 새 월드 경계 상자입니다.
         */
        void UpdatePrimitiveTransform(const Core::FGuid& Id, const FMatrix& World, const FBox& Bounds) override;

        /**
         * @copydoc Engine::FSceneInterface::UpdateSkinnedPose
         */
        bool UpdateSkinnedPose(const Core::FGuid& Id, std::span<const FMatrix> SkinMatrices, Core::FRevision PoseRevision, const FBox& Bounds) override;

        /**
         * @brief 식별자에 해당하는 프리미티브와 관련 GPU 리소스를 제거합니다.
         * @param[in] Id 장면 프리미티브의 식별자입니다.
         */
        void RemovePrimitive(const Core::FGuid& Id) override;

        /**
         * @brief 현재 장면에 등록된 프리미티브 개수를 반환합니다.
         * @return 현재 장면에 등록된 프리미티브 개수입니다.
         */
        std::size_t GetPrimitiveCount() const override;

        /**
         * @brief 장면이 소유한 렌더 프리미티브를 반환합니다.
         * @return 소유 객체가 유지하는 값의 참조입니다.
         */
        const Core::TArray<Renderer::FScenePrimitive>& GetPrimitives() const;

        std::span<const FPrimitiveVisibilityData> GetPrimitiveVisibilityData() const;

        /**
         * @brief 누적 변환 업로드 횟수를 반환하고 카운터를 초기화합니다.
         * @return 초기화하기 전까지 누적된 업로드 횟수입니다.
         */
        Uint32 TakeTransformUpdates() const;

        /**
         * @brief 장면 인스턴스마다 생성 시 한 번 발급하는 고유 번호를 반환합니다.
         * @details 여러 장면이 공유하는 캐시에서 장면을 구분하는 키로 사용하며, 같은 주소에 다시 만든 장면과도 겹치지 않습니다.
         * @return 이 장면의 고유 번호입니다.
         */
        Core::FRevision GetIdentity() const;

        /**
         * @brief 그림자 깊이 결과에 영향을 주는 캐스터 상태의 리비전을 반환합니다.
         * @details 그림자를 드리우는 메시 프리미티브의 추가·제거·변환·프록시 교체를 반영합니다.
         * 캐시에 올라간 메시 에셋은 내용이 바뀌지 않으므로, 메시가 바뀌는 경우는 프록시 교체뿐입니다.
         * 머티리얼 블렌드 변경은 캐스터를 하나씩 훑지 않고 UMaterial::GetLatestBlendModeRevision으로 반영합니다.
         * @return 캐스터 상태가 바뀔 때마다 커지는 리비전입니다.
         */
        Core::FRevision GetCasterRevision() const;

        /**
         * @brief 정적 캐스터(IsMovableCaster가 false인 캐스터)의 배열 위치나 경계가 바뀔 수 있는 변경마다 커지는 리비전입니다.
         * @details 종류별 목록을 다시 모았거나(추가·제거·소속 변경·첫 이동) 정적 캐스터 프록시를 교체했을 때 바뀝니다. 머티리얼 블렌드 변경은 넣지 않습니다.
         *          광원마다 정적 캐스터 후보를 기억해 두고, 이 값이 그대로면 장면을 다시 훑지 않으려고 씁니다.
         */
        Core::FRevision GetStaticCasterLayoutRevision() const;

        /**
         * @brief 지형 프리미티브의 배열 위치나 경계가 바뀔 수 있는 변경마다 커지는 리비전입니다.
         * @details 종류별 목록을 다시 모았거나 지형 프록시를 추가·교체·이동했을 때 바뀝니다.
         *          지형은 모핑 때문에 움직이는 캐스터로 분류되지만 위치는 그대로이므로, 광원마다 지형 후보를 기억해 두고 이 값이 그대로면 다시 훑지 않으려고 씁니다.
         */
        Core::FRevision GetLandscapeLayoutRevision() const;

        /**
         * @brief 그림자 깊이 패스가 그리는 캐스터인지 검사합니다. 파티클은 깊이 패스에서 빠지므로 제외합니다.
         * @param[in] Primitive 검사할 장면 프리미티브입니다.
         * @return 그림자 깊이 패스에 그려지면 true입니다.
         */
        static bool IsShadowDepthCaster(const Renderer::FScenePrimitive& Primitive);

        /**
         * @brief 그림자 캐시에 넣지 않고 매 프레임 그려야 하는 캐스터인지 검사합니다.
         * @details 포즈가 프레임마다 바뀌는 스키닝 메시와, 등록 뒤 한 번이라도 움직인 프리미티브입니다.
         */
        static bool IsMovableCaster(const Renderer::FScenePrimitive& Primitive);

        /**
         * @brief IsMovableCaster가 true인 프리미티브의 장면 배열 위치를 오름차순으로 반환합니다.
         * @details 움직이는 캐스터만 그리는 그림자 패스가 장면 전체를 돌지 않게 하려고 씁니다. 추가·제거, 목록 소속이 바뀐 교체, 첫 이동 뒤 처음 부를 때 다시 모읍니다.
         */
        std::span<const Index_t> GetMovableCasters() const;
        const Core::TArray<Index_t>& GetDynamicDirectionalCasters() const;

        /**
         * @brief GetMovableCasters 중 지형을 뺀 프리미티브의 장면 배열 위치를 오름차순으로 반환합니다.
         * @details 실제로 위치나 포즈가 바뀌는 캐스터만 매 프레임 거르려고 씁니다. 지형은 GetLandscapeLayoutRevision으로 따로 다룹니다.
         */
        std::span<const Index_t> GetMovableNonLandscapeCasters() const;

        /**
         * @brief 지형 정점 방식 프리미티브의 장면 배열 위치를 오름차순으로 반환합니다.
         * @details 지형 LOD 준비와 그림자 패스의 정점 방식 조사가 장면 전체를 돌지 않게 하려고 씁니다.
         */
        std::span<const Index_t> GetLandscapePrimitives() const;

        /**
         * @brief 스키닝 프록시(FindSkinnedProxy가 nullptr가 아닌) 프리미티브의 장면 배열 위치를 오름차순으로 반환합니다.
         * @details 스킨 캐시 출력은 이 목록의 프리미티브에만 있으므로 스킨 캐시 갱신과 정점 방식 조사가 이 목록만 봅니다.
         */
        std::span<const Index_t> GetSkinnedPrimitives() const;

        /**
         * @brief IsShadowCaster가 true인 프리미티브 개수를 반환합니다.
         */
        Uint32 GetShadowCasterCount() const;

        /**
         * @brief 정적 캐스터(IsMovableCaster가 false인 캐스터)의 추가·제거·교체·머티리얼 블렌드 변경을 반영한 리비전입니다.
         * @details 움직이는 캐릭터의 포즈·위치 변화로는 바뀌지 않으므로, 정적 캐스터만 그린 그림자 깊이를 재사용할지 판단하는 데 씁니다.
         *          장면을 훑지 않도록 머티리얼 블렌드 변경은 UMaterial::GetLatestBlendModeRevision으로 반영합니다.
         * @param[out] StaticCasterCount nullptr가 아니면 정적 캐스터 개수를 받습니다.
         */
        Core::FRevision GetStaticCasterRevision(Uint32* StaticCasterCount = nullptr) const;

        /**
         * @brief 프리미티브 하나의 그림자 깊이 상태 개정을 반환합니다.
         * @details 프리미티브 자체의 개정과 머티리얼 블렌드 모드 개정 중 큰 값입니다.
         * @param[in] Primitive 조회할 장면 프리미티브입니다.
         * @return 그림자 깊이에 영향을 주는 상태가 바뀔 때마다 커지는 값입니다.
         */
        static Uint64 GetShadowStateRevision(const Renderer::FScenePrimitive& Primitive);

    private:

        /**
         * @brief 프리미티브의 객체 상수 버퍼를 현재 프록시 값으로 갱신합니다.
         * @param[in,out] Primitive 상수 버퍼를 갱신할 프리미티브입니다.
         */
        void Upload(Renderer::FScenePrimitive& Primitive);
        void UpdateLightmapTransform(Renderer::FScenePrimitive& Primitive);
        bool CreateStaticLocalShadowView(const Engine::FStaticLightmap& Lightmap);

        /**
         * @brief 객체별 본 행렬과 법선 변환을 구조화 버퍼에 반영합니다.
         * @param Primitive 갱신할 프리미티브입니다.
         * @return 스킨이 없거나 업로드했으면 true입니다.
         */
        bool UploadSkinning(Renderer::FScenePrimitive& Primitive, const Engine::FSkeletalMeshSceneProxy* Skinned);

        /**
         * @brief 천 에셋마다 입자 위치와 법선, 천 상수를 GPU에 반영합니다.
         * @details 올리지 못한 천은 목록에서 빼서 그 섹션을 스키닝만으로 그립니다.
         * @param Primitive 갱신할 프리미티브입니다.
         */
        void UploadCloth(Renderer::FScenePrimitive& Primitive, const Engine::FSkeletalMeshSceneProxy* Skinned);

        /**
         * @brief 프록시가 그림자 깊이 패스에 그려지는 캐스터인지 검사합니다.
         * @param[in] Proxy 검사할 프리미티브 프록시입니다.
         * @return 그림자를 드리우는 메시 프리미티브이면 true입니다.
         */
        static bool IsShadowCaster(const Engine::FPrimitiveSceneProxy& Proxy);

        /**
         * @brief 프리미티브가 어느 종류별 목록에 들어가는지 비트로 반환합니다.
         * @details 교체 전후 값이 같으면 목록을 다시 모으지 않습니다. 스켈레탈 메시는 프레임마다 프록시를 교체하므로 이 비교가 없으면 매 프레임 장면 전체를 다시 돕니다.
         */
        static Uint32 GetListFlags(const Renderer::FScenePrimitive& Primitive);

        /**
         * @brief mPrimitiveListsDirty면 종류별 목록과 캐스터 개수를 장면 한 번 순회로 다시 모읍니다.
         */
        void RefreshPrimitiveLists() const;

    private:

        /**
         * @brief 등록된 광원 프록시 목록입니다.
         */
        Core::TArray<Engine::FLightSceneProxy> mLights{};
        std::shared_ptr<const Engine::FStaticLightmap> mStaticLightmap{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mStaticLightmapView{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mStaticLocalShadowView{};
        Core::TMap<Core::FGuid, Uint32, Core::FGuidHash> mStaticLocalShadowIndices{};

        /**
         * @brief 컴포넌트 GUID별로 추가·갱신되는 높이 안개 프록시 목록입니다.
         */
        Core::TArray<Engine::FHeightFogSceneProxy> mHeightFogs{};

        Core::TArray<Engine::FSkyAtmosphereSceneProxy> mSkyAtmospheres{};
        Core::TArray<Engine::FSkyDomeSceneProxy> mSkyDomes{};

        /**
         * @brief 장면에 등록된 데칼 프록시 목록입니다.
         */
        Core::TArray<Engine::FDecalSceneProxy> mDecals{};

        /**
         * @brief 본 팔레트를 GPU에 올리기 전에 위치·법선 행렬을 모아 두는 재사용 배열입니다.
         */
        Core::TArray<Core::TStaticArray<FMatrix, 2>> mSkinUploadScratch{};

        /**
         * @brief 광원 GUID를 조밀한 광원 배열의 인덱스에 연결합니다.
         */
        Core::TMap<Core::FGuid, Index_t, Core::FGuidHash> mLightIndices{};

        /**
         * @brief 장면의 GPU 자원 생성에 사용할 Direct3D 장치의 비소유 주소입니다.
         */
        ID3D11Device* mDevice{};

        /**
         * @brief Direct3D 11 즉시 컨텍스트입니다.
         */
        ID3D11DeviceContext* mContext{};

        /**
         * @brief 장면이 소유한 렌더 프리미티브입니다.
         */
        Core::TArray<Renderer::FScenePrimitive> mPrimitives{};
        Core::TArray<FPrimitiveVisibilityData> mPrimitiveVisibilityData{};

        /**
         * @brief 프리미티브 GUID에서 밀집 배열 인덱스로의 조회 맵입니다.
         */
        Core::TMap<Core::FGuid, Index_t, Core::FGuidHash> mIndices{};

        /**
         * @brief IsMovableCaster가 true인 프리미티브의 장면 배열 위치이며, mPrimitiveListsDirty면 다음 조회 때 다시 모읍니다.
         */
        mutable Core::TArray<Index_t> mMovableCasters{};
        mutable Core::TArray<Index_t> mDynamicDirectionalCasters{};

        /**
         * @brief mMovableCasters 중 지형이 아닌 프리미티브의 장면 배열 위치입니다.
         */
        mutable Core::TArray<Index_t> mMovableNonLandscapeCasters{};

        /**
         * @brief 지형 프리미티브의 장면 배열 위치입니다.
         */
        mutable Core::TArray<Index_t> mLandscapes{};

        /**
         * @brief 스키닝 프록시 프리미티브의 장면 배열 위치입니다.
         */
        mutable Core::TArray<Index_t> mSkinned{};

        /**
         * @brief IsShadowCaster가 true인 프리미티브 개수입니다.
         */
        mutable Uint32 mShadowCasterCount{};

        /**
         * @brief 움직이지 않는 그림자 캐스터 개수입니다.
         */
        mutable Uint32 mStaticCasterCount{};

        /**
         * @brief 종류별 목록을 마지막으로 다시 모은 리비전입니다. 목록의 배열 위치가 바뀌었을 수 있음을 알립니다.
         */
        mutable Core::FRevision mPrimitiveListsRevision{};

        /**
         * @brief 프리미티브 추가·제거, 목록 소속이 바뀐 교체, 첫 이동 뒤 종류별 목록을 다시 모아야 하면 true입니다.
         */
        mutable bool mPrimitiveListsDirty{true};

        /**
         * @brief 소비 전 누적된 객체 상수 버퍼 갱신 수입니다.
         */
        mutable Uint32 mTransformUpdates{};

        /**
         * @brief 장면 생성 시 발급한 고유 번호입니다.
         */
        Core::FRevision mIdentity{Core::FRevision::Next()};

        /**
         * @brief 그림자 캐스터 프리미티브가 추가·제거·변경될 때 새로 받는 리비전입니다.
         */
        Core::FRevision mCasterRevision{Core::FRevision::Next()};

        /**
         * @brief 정적 캐스터가 추가·제거·교체되거나 처음 움직여 동적으로 바뀔 때 새로 받는 리비전입니다.
         */
        Core::FRevision mStaticCasterRevision{Core::FRevision::Next()};

        /**
         * @brief 지형 프리미티브가 추가·제거·교체되거나 움직일 때 새로 받는 리비전입니다.
         */
        Core::FRevision mLandscapeRevision{Core::FRevision::Next()};
    };

}
