/**
 * @file FShadowResources.h
 * @brief 광원별 그림자 맵의 아틀라스 할당·행렬과 셰이더·미리보기 자원을 관리합니다.
 * @ingroup Renderer
 */

#pragma once

#include "Core/Types.h"
#include "Core/ReflectionMacros.h"

#include "FPassTarget.h"
#include "FMeshPassParameters.h"
#include "FShadowDepthPass.h"
#include "FShadowTileCache.h"
#include "FShadowAtlasAllocator.h"
#include "Engine/FLightSceneProxy.h"
#include "Engine/FSceneViewFamily.h"
#include "Asset/UTexture2D.h"
#include "Core/Math/FBox.h"
#include "Core/GuidHash.h"
#include "RenderCore/FRenderStats.h"
#include "RenderCore/FShadowAtlasView.h"
#include "RenderCore/FShadowSettings.h"
#include "RenderCore/TConstantBuffer.h"
#include "RenderCore/TStructuredBuffer.h"

#include <optional>
#include <span>

namespace Renderer {

    class FScene;
    class FViewVisibility;
    struct FLandscapeViewLods;

    /**
     * @brief 그림자 샘플링에 필요한 광원 행렬과 아틀라스·캐스케이드 정보입니다.
     * @ingroup Renderer
     */
    struct FGpuShadow {
    public:

        /**
         * @brief 월드 좌표를 그림자 클립 공간으로 변환하는 행렬입니다.
         */
        FMatrix mViewProjection{};

        /**
         * @brief 보호 여백을 제외한 아틀라스 UV 시작점과 크기를 저장합니다.
         */
        FVector4 mAtlasRectangle{};

        /**
         * @brief 그림자 필터 결과의 경계 선명도입니다.
         */
        float mSharpen{};

        /**
         * @brief 그림자 아틀라스 한 변 크기의 역수입니다.
         */
        float mInverseAtlasSize{};

        /**
         * @brief 수신면 PCF 깊이 비교의 전이 폭입니다.
         */
        float mReceiverTransition{};
        float mReceiverBias{};

        /**
         * @brief 캐스케이드의 시작 거리, 겹치는 투영 끝, 혼합 시작과 최외곽 페이드 시작 거리를 저장합니다.
         */
        FVector4 mCascade{};

        /**
         * @brief PCSS 계산에 쓰는 광원 크기·타일 UV 배율·근평면·원평면 또는 깊이 범위를 저장합니다.
         * @details 근평면이 0이면 방향광이며 광원 크기는 각반지름의 탄젠트, UV 배율은 월드 길이당 타일 UV, 마지막 값은 깊이 범위입니다.
         *          근평면이 0보다 크면 원근 투영이며 광원 크기는 반지름, UV 배율은 단위 거리의 월드 길이당 타일 UV, 마지막 값은 원평면입니다.
         */
        FVector4 mSoftness{};
    };

    /**
     * @brief 광원별 그림자 맵의 아틀라스 할당·행렬과 셰이더·미리보기 자원을 관리합니다.
     * @details 깊이 패스 그리기는 렌더러가 담당하며, 이 클래스는 타일별 타깃과 행렬만 제공합니다.
     * @ingroup Renderer
     */
    class FShadowResources {
    private:

        /**
         * @brief 그림자 타일 블록과 깊이·경사 바이어스 프리셋을 묶는 렌더 요청입니다.
         * @ingroup Renderer
         */
        struct FTileDepth {

            /**
             * @brief 그림자 아틀라스에서 할당한 타일 블록입니다.
             */
            Renderer::FShadowAtlasBlock mBlock{};

            /**
             * @brief 타일을 그릴 때 사용할 깊이 바이어스 단계입니다.
             */
            Engine::EShadowBiasPreset mBiasPreset{Engine::DefaultShadowBiasPreset};

            /**
             * @brief 타일을 그릴 때 사용할 경사 바이어스 단계입니다.
             */
            Engine::EShadowBiasPreset mSlopeBiasPreset{Engine::DefaultShadowBiasPreset};

            std::optional<FDirectionalShadowCull> mDirectionalCull{};
            Core::TStaticArray<FVector4, 2> mDepthConstants{};

            /**
             * @brief 점·스포트 광원의 위치와 감쇠 반지름입니다. 캐스터 해시를 만들 때 먼저 이 구로 후보를 거릅니다.
             */
            FVector mLightPosition{};
            float mLightRadius{};

            /**
             * @brief 이 타일 절두체 안 캐스터들의 해시이며 타일 스탬프에 들어갑니다. 방향광 캐스케이드는 캐시하지 않으므로 0입니다.
             */
            Uint64 mCasterSignature{};

            /**
             * @brief 이 캐스케이드를 정적 캐스터 깊이(캐시)와 움직이는 캐스터(매 프레임)로 나눠 그리는지 여부입니다.
             */
            bool mSplitCasters{};
            bool mDynamicCastersOnly{};

            /**
             * @brief 쉬는 차례라서 정적 캐스터 깊이를 예전 행렬 그대로 다시 쓰는지 여부입니다. 이때 움직이는 캐스터도 예전 행렬로 그립니다.
             */
            bool mReuseStatic{};
        };

        /**
         * @brief 방향광 캐스케이드마다 정적 캐스터만 그려 둔 깊이 텍스처와, 그 깊이를 만든 입력입니다.
         * @details 언리얼의 캐시 그림자처럼(ShadowRendering.h의 SDCM_MovablePrimitivesOnly) 정적 캐스터 깊이는 쉬는 차례에 다시 쓰고, 움직이는 캐스터는 매 프레임 그 위에 그립니다.
         *          텍스처 크기는 아틀라스 블록(보호 여백 포함)과 같아서 블록에 텍셀 하나씩 그대로 복사합니다.
         */
        struct FCascadeCache {
            bool mValid{};
            Core::FGuid mLightId{};
            FMatrix mViewProjection{};
            Core::TStaticArray<FVector4, 2> mDepthConstants{};
            Core::FRevision mStaticCasters{};
            Uint64 mDepthShaderRevision{};
            std::unique_ptr<Asset::UTexture2D> mDepth{};
        };

        /**
         * @brief 타일별로 마지막에 계산한 캐스터 해시와, 그때의 장면 캐스터 개정·뷰 투영입니다.
         * @details 장면 개정과 뷰 투영이 그대로면 아무 캐스터도 바뀌지 않았으므로 장면을 다시 훑지 않고 해시를 재사용합니다.
         */
        struct FCasterSignature {
            Core::FRevision mSceneCasters{};
            Core::FRevision mPrimitiveLayout{};
            FMatrix mViewProjection{};
            Uint64 mSignature{};
            bool mDynamicCastersOnly{};
            Uint64 mLastFrame{};
            Uint64 mLodConfiguration{};
            bool mPrepared{};
            Core::TArray<Index_t> mCandidates{};
            Core::TArray<Renderer::FShadowDepthPass::FCasterLod> mLods{};
        };

        /**
         * @brief 점·스포트 광원 하나의 구와 겹치는 그림자 깊이 캐스터 후보입니다.
         * @details 정적 캐스터 후보는 장면의 정적 캐스터 배치나 광원 구가 바뀔 때만 다시 모으고, 움직이는 캐스터는 매 프레임 장면의 움직이는 캐스터 목록에서만 다시 고릅니다.
         *          그래서 캐릭터 포즈가 바뀌어도 광원마다 장면 전체를 다시 훑지 않습니다.
         */
        struct FLightCasters {
            Core::FRevision mStaticLayout{}; ///< mStatic을 모을 때의 FScene::GetStaticCasterLayoutRevision 값입니다.
            FVector mCenter{};
            float mRadius{};
            Core::TArray<Index_t> mStatic{}; ///< 구와 겹치는 정적 캐스터의 장면 배열 위치입니다.
            Core::FRevision mLandscapeLayout{}; ///< mLandscape를 모을 때의 FScene::GetLandscapeLayoutRevision 값입니다.
            Core::TArray<Index_t> mLandscape{}; ///< 구와 겹치는 지형 캐스터의 장면 배열 위치이며, 타일의 지형 LOD 서명을 만들 때 씁니다.
            Core::TArray<Index_t> mAll{}; ///< 이번 프레임의 정적·움직이는 후보를 합쳐 오름차순으로 정렬한 위치입니다.
            Uint64 mLastFrame{}; ///< 마지막으로 쓴 mFrameNumber이며 오래 쓰지 않은 광원을 지울 때 봅니다.
            Uint32 mDynamicResolution{};
        };

        struct FStaticCasterCell {
        private:
            friend class FShadowResources;

            FBox mBounds{};
            Core::TArray<Index_t> mIndices{};
        };

    public:

        /**
         * @brief 현재 뷰에 필요한 광원별 그림자 타일과 행렬을 구성하고 샘플링 정보를 업로드합니다.
         * @details 깊이는 그리지 않으며, 렌더러가 GetMaps와 GetTarget으로 타일마다 깊이 패스를 그린 뒤 Finish를 호출합니다.
         * @param[in] Device GPU 자원 생성에 사용할 Direct3D 장치의 비소유 주소입니다.
         * @param[in] Context 명령을 기록할 Direct3D 11 장치 컨텍스트의 비소유 주소입니다.
         * @param[in] Scene 광원과 그림자 생성 프리미티브를 조회할 렌더 장면입니다.
         * @param[in] Family 장면·카메라·출력 타깃·표시 플래그를 묶은 현재 뷰 요청입니다.
         * @param[in] Visibility 이 뷰에서 미리 판정한 절두체 결과이며, 없으면 수신자를 직접 판정합니다.
         * @param[in] Settings 캐스케이드 수·캐시·광원 생략·필터를 결정하는 옵션입니다.
         * @param[in,out] Stats 그림자 패스의 할당 결과를 누적할 렌더 통계입니다.
         * @return 필요한 자원 생성과 업로드에 성공하면 true입니다.
         */
        bool Prepare(ID3D11Device* Device, ID3D11DeviceContext* Context, const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, const Renderer::FViewVisibility* Visibility, const RenderCore::FShadowSettings& Settings, RenderCore::FRenderStats& Stats, bool MeshLodEnabled);

        /**
         * @brief 깊이 패스가 끝난 아틀라스로 장면 패스의 그림자 샘플링을 활성화합니다.
         * @param[in] Context 명령을 기록할 Direct3D 11 장치 컨텍스트의 비소유 주소입니다.
         * @param[in] Family 캐스케이드 선택에 쓸 카메라를 가진 현재 뷰 요청입니다.
         */
        void Finish(ID3D11DeviceContext* Context, const Engine::FSceneViewFamily& Family);

        /**
         * @brief Prepare가 구성한 그림자 맵 목록을 반환합니다.
         * @return 그림자 맵별 광원 행렬과 아틀라스 영역의 비소유 구간입니다.
         */
        std::span<const Renderer::FGpuShadow> GetMaps() const;

        /**
         * @brief 그림자 맵 하나의 깊이를 기록할 아틀라스 타일 타깃을 반환합니다.
         * @param[in] Index GetMaps 기준 그림자 맵 인덱스입니다.
         * @return 아틀라스 깊이 뷰와 보호 여백을 제외한 타일 뷰포트·시저입니다.
         */
        Renderer::FPassTarget GetTarget(Index_t Index) const;

        /**
         * @brief 그림자 맵 하나의 타일을 지울 아틀라스 영역을 반환합니다.
         * @details 블록이 다른 맵에 재할당됐을 때 PCF가 이전 깊이를 읽지 않도록 보호 여백까지 포함합니다.
         * @param[in] Index GetMaps 기준 그림자 맵 인덱스입니다.
         * @return 아틀라스 깊이 뷰와 보호 여백을 포함한 블록 전체의 뷰포트·시저입니다.
         */
        Renderer::FPassTarget GetClearTarget(Index_t Index) const;

        /**
         * @brief 타일 캐시의 프레임을 진행하고 오래 쓰지 않은 항목을 제거합니다.
         */
        void BeginFrame();

        /**
         * @brief 그림자 맵 하나의 깊이 내용을 결정하는 현재 입력 스탬프를 만듭니다.
         * @param[in] Index GetMaps 기준 그림자 맵 인덱스입니다.
         * @param[in] DepthShaderRevision 깊이를 그릴 깊이 전용 정점 셰이더의 리비전입니다.
         * @return 블록, 광원 행렬, 캐스터와 셰이더의 리비전, 바이어스 프리셋을 묶은 스탬프입니다.
         */
        Renderer::FShadowTileStamp MakeTileStamp(Index_t Index, Uint64 DepthShaderRevision, Uint64 LandscapeLods) const;

        /**
         * @brief 점·스포트 광원 타일의 절두체에 든 그림자 캐스터 지형 컴포넌트의 그림자 리비전을 섞은 서명을 반환합니다.
         * @details 장면 어딘가의 지형 LOD가 바뀌어도, 이 타일이 그리는 지형의 LOD가 그대로면 서명이 같아 캐시를 유지합니다.
         * @param[in] Index GetMaps 기준 그림자 맵 인덱스입니다.
         * @param[in] Scene 지형 프록시 경계를 조회할 렌더 장면입니다.
         * @param[in] LandscapeLods 이번 뷰의 지형 LOD와 컴포넌트별 그림자 리비전입니다.
         * @return 지형 LOD 서명이며, 방향광 캐스케이드나 후보를 모으지 않은 타일은 0입니다.
         */
        Uint64 GetTileLandscapeSignature(Index_t Index, const Renderer::FScene& Scene, const Renderer::FLandscapeViewLods& LandscapeLods) const;

        /**
         * @brief 아틀라스 타일이 이미 같은 입력으로 그려져 있는지 검사합니다.
         * @param[in] Index GetMaps 기준 그림자 맵 인덱스입니다.
         * @param[in] Stamp MakeTileStamp로 만든 현재 입력 스탬프입니다.
         * @return 캐시가 켜져 있고 다시 그릴 필요가 없으면 true입니다.
         */
        bool IsTileCurrent(Index_t Index, const Renderer::FShadowTileStamp& Stamp);

        /**
         * @brief 타일을 다시 그리는 데 성공했음을 기록하고, 같은 아틀라스 영역을 덮어쓰인 다른 항목을 무효화합니다.
         * @param[in] Index GetMaps 기준 그림자 맵 인덱스입니다.
         * @param[in] Stamp 타일을 그릴 때 사용한 입력 스탬프입니다.
         */
        void CommitTile(Index_t Index, const Renderer::FShadowTileStamp& Stamp);

        /**
         * @brief 그림자 아틀라스와 샘플링 정보의 셰이더 바인딩을 설정합니다.
         * @param[in] Context 명령을 기록할 Direct3D 11 장치 컨텍스트의 비소유 주소입니다.
         */
        void Bind(ID3D11DeviceContext* Context) const;

        /**
         * @brief 그림자 아틀라스와 샘플링 정보의 셰이더 바인딩을 해제합니다.
         * @param[in] Context 명령을 기록할 Direct3D 11 장치 컨텍스트의 비소유 주소입니다.
         */
        void Unbind(ID3D11DeviceContext* Context) const;

        /**
         * @brief 원본 광원별 그림자 맵 구간을 반환합니다.
         * @return 각 원소가 1 기반 시작 인덱스와 개수인 배열의 참조이며 시작값 0은 그림자 없음입니다.
         */
        const Core::TArray<Core::TStaticArray<Uint32, 2>>& GetLightRanges() const;

        /**
         * @brief 현재 그림자 아틀라스의 미리보기와 타일 정보를 반환합니다.
         * @return GPU 뷰의 비소유 주소와 타일 정보 사본입니다.
         */
        RenderCore::FShadowAtlasView GetView();

        /**
         * @brief 요청된 그림자 아틀라스 미리보기를 현재 깊이 자원에서 갱신합니다.
         * @param[in] Context GPU 명령을 제출할 D3D11 장치 컨텍스트입니다.
         */
        void UpdatePreview(ID3D11DeviceContext* Context);

        const FDirectionalShadowCull* GetDirectionalShadowCull(Index_t Index) const;
        bool UsesDynamicCastersOnly(Index_t Index) const;
        void BindDepth(ID3D11DeviceContext* Context, Index_t Index) const;

        /**
         * @brief 점·스포트 광원 타일이 그릴 수 있는 캐스터 후보(광원 구와 겹치는 그림자 깊이 캐스터)의 장면 배열 위치를 오름차순으로 반환합니다.
         * @details 깊이 패스가 장면 전체 대신 이 목록만 돌게 하려고 씁니다. 방향광 캐스케이드나 후보를 모으지 않은 타일은 nullptr입니다.
         */
        const Core::TArray<Index_t>* GetTileCasters(Index_t Index) const;

        /**
         * @brief 이 그림자 맵이 정적 캐스터 깊이 캐시와 움직이는 캐스터로 나눠 그리는 캐스케이드인지 반환합니다.
         */
        bool UsesStaticCache(Index_t Index) const;

        /**
         * @brief 정적 캐스터 깊이를 이번 프레임에 다시 그려야 하는지 반환합니다.
         * @param[in] DepthShaderRevision 깊이 셰이더 리비전이며 바뀌면 예전 깊이를 쓰지 않습니다.
         */
        bool NeedsStaticRedraw(Index_t Index, Uint64 DepthShaderRevision) const;

        /**
         * @brief 정적 캐스터 깊이 텍스처를 필요하면 만들고, 그 안의 타일 영역 타깃을 반환합니다.
         * @return 텍스처를 만들지 못하면 깊이 뷰가 nullptr인 타깃입니다.
         */
        Renderer::FPassTarget GetStaticTarget(ID3D11Device* Device, Index_t Index);

        /**
         * @brief 정적 캐스터 깊이를 다시 그렸음을 기록합니다.
         */
        void CommitStaticCascade(Index_t Index, Uint64 DepthShaderRevision);

        /**
         * @brief 아틀라스 블록에 복사할 정적 캐스터 깊이의 셰이더 리소스 뷰입니다.
         */
        ID3D11ShaderResourceView* GetStaticDepth(Index_t Index) const;
        void UnbindDepth(ID3D11DeviceContext* Context) const;
        Uint32 GetDirectionalShadowStart() const;
        Uint32 GetDirectionalShadowCount() const;
        const FVector& GetDirectionalShadowDirection() const;

        bool HasTileDepth(Index_t Index) const;
        std::span<const Renderer::FShadowDepthPass::FCasterLod> GetTileCasterLods(Index_t Index) const;

    private:

        /**
         * @brief 그림자 아틀라스·미리보기·셰이더·버퍼·깊이 상태를 필요할 때 생성합니다.
         * @param[in] Device GPU 자원 생성에 사용할 Direct3D 장치의 비소유 주소입니다.
         * @return 모든 필수 GPU 자원을 사용할 수 있으면 true입니다.
         */
        bool CreateResources(ID3D11Device* Device);

        /**
         * @brief 광원 우선순위에 따라 그림자 타일과 캐스케이드·큐브 면 행렬을 구성합니다.
         * @param[in] Scene 광원과 그림자 생성 프리미티브를 조회할 렌더 장면입니다.
         * @param[in] Family 장면·카메라·출력 타깃·표시 플래그를 묶은 현재 뷰 요청입니다.
         * @param[in] Visibility 이 뷰에서 미리 판정한 절두체 결과이며, 없으면 수신자를 직접 판정합니다.
         * @param[in,out] Stats 그림자 패스의 드로·할당 결과를 누적할 렌더 통계입니다.
         */
        void Build(const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, const Renderer::FViewVisibility* Visibility, RenderCore::FRenderStats& Stats);

        /**
         * @brief 광원의 그림자 맵이 현재 뷰의 화면에 영향을 줄 수 있는지 검사합니다.
         * @param[in] Light 검사할 광원입니다.
         * @param[in] Receivers 카메라에 보이고 그림자를 받는 프리미티브의 월드 경계 상자 목록입니다.
         * @param[in] Casters 그림자를 만드는 프리미티브의 월드 경계 상자 목록입니다.
         * @return 유효한 수신 물체와 생성 물체가 모두 광원 범위에 있으면 true입니다.
         */
        /**
         * @brief 점·스포트 광원 타일마다 절두체 안 캐스터들의 해시를 계산합니다.
         * @details 광원마다 캐스터 후보(FLightCasters)를 먼저 갱신하고, 장면 캐스터 개정과 뷰 투영이 지난번과 같은 광원은 이전 해시를 재사용합니다.
         *          해시는 장면 전체가 아니라 후보만 훑습니다.
         */
        void UpdateCasterSignatures(const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, bool MeshLodEnabled);
        bool UpdateTileCasters(Index_t Index, const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, std::span<const Index_t> Candidates, bool MeshLodEnabled);

        void BuildStaticCasterCells(const Renderer::FScene& Scene, Core::FRevision Layout);
        void CollectStaticCasters(const Renderer::FScene& Scene, Core::FRevision Layout, const FVector& Center, float Radius, Core::TArray<Index_t>& Candidates);

        static bool AffectsView(const Engine::FLightSceneProxy& Light, std::span<const FBox> Receivers, std::span<const FBox> StaticCasters, std::span<const FBox> MovableCasters);

        /**
         * @brief 구성한 그림자 맵의 샘플링 정보를 GPU 구조화 버퍼에 업로드합니다.
         * @param[in] Device GPU 자원 생성에 사용할 Direct3D 장치의 비소유 주소입니다.
         * @param[in] Context 명령을 기록할 Direct3D 11 장치 컨텍스트의 비소유 주소입니다.
         * @return 필요한 버퍼 생성과 업로드에 성공하면 true입니다.
         */
        bool Upload(ID3D11Device* Device, ID3D11DeviceContext* Context);

        /**
         * @brief 그림자 맵 하나를 타일 캐시에서 구분하는 키를 만듭니다.
         * @param[in] Index GetMaps 기준 그림자 맵 인덱스입니다.
         * @return 장면 고유 번호·광원 GUID·면 번호를 묶은 키입니다.
         */
        Renderer::FShadowTileKey MakeTileKey(Index_t Index) const;

        /**
         * @brief 깊이 아틀라스를 색상 미리보기 텍스처로 변환합니다.
         * @param[in] Context 명령을 기록할 Direct3D 11 장치 컨텍스트의 비소유 주소입니다.
         */
        void RenderPreview(ID3D11DeviceContext* Context);

    private:

        /**
         * @brief 그림자 깊이를 저장하는 아틀라스 텍스처의 소유 객체입니다.
         */
        std::unique_ptr<Asset::UTexture2D> mAtlas{};

        /**
         * @brief 깊이 아틀라스를 색상으로 표시하는 미리보기 텍스처의 소유 객체입니다.
         */
        std::unique_ptr<Asset::UTexture2D> mPreview{};

        /**
         * @brief 그림자 맵 타일의 아틀라스 공간 할당기입니다.
         */
        Renderer::FShadowAtlasAllocator mAllocator{8192};
        Uint32 mAtlasSize{8192};
        bool mAtlasNeedsCapacity{};

        /**
         * @brief 광원 면이 지난번에 쓴 아틀라스 자리입니다.
         * @details 할당기를 매 프레임 비우고 광원 순서대로 다시 배치하면, 한 광원이 빠지거나 크기가 바뀔 때 뒤 광원의 자리가 모두 밀려
         *          타일 캐시가 한꺼번에 깨집니다. 쓴 자리를 잠시 지켜 두고 같은 크기면 그 자리를 다시 줍니다.
         */
        struct FStickyBlock {
        public:
            Renderer::FShadowAtlasBlock mBlock{};
            Uint64 mLastFrame{};
            bool mReserved{};
        };

        Core::TMap<Renderer::FShadowTileKey, FStickyBlock, Renderer::FShadowTileKeyHash> mStickyBlocks{};

        /**
         * @brief 지켜 둔 자리 때문에 이번 빌드에서 자리가 모자랐는지 나타냅니다.
         */
        bool mStickyOverflow{};

        /**
         * @brief 현재 뷰에서 렌더링할 GPU 그림자 맵 정보입니다.
         */
        Core::TArray<Renderer::FGpuShadow> mMaps{};

        /**
         * @brief mMaps와 같은 순서로 저장한 아틀라스 블록과 깊이 기록 설정입니다.
         */
        Core::TArray<FTileDepth> mTileDepths{};

        /**
         * @brief Prepare가 그림자 맵을 구성한 장면의 고유 번호입니다.
         */
        Core::FRevision mSceneIdentity{};

        /**
         * @brief Prepare가 그림자 맵을 구성할 때의 장면 캐스터 리비전입니다.
         */
        Core::FRevision mCasterRevision{};

        /**
         * @brief 아틀라스 타일마다 마지막으로 그린 입력을 기억해 같은 입력이면 다시 그리지 않게 하는 캐시입니다.
         */
        Renderer::FShadowTileCache mTileCache{"Shadow tile", Core::FFrameAgeEviction{600}};

        /**
         * @brief 타일별로 마지막에 계산한 캐스터 해시입니다.
         */
        Core::TMap<Renderer::FShadowTileKey, FCasterSignature, Renderer::FShadowTileKeyHash> mCasterSignatures{};
        Core::TArray<Renderer::FShadowDepthPass::FCasterLod> mNextCasterLods{};

        /**
         * @brief 점·스포트 광원별 캐스터 후보입니다.
         */
        Core::TMap<Core::FGuid, FLightCasters, Core::FGuidHash> mLightCasters{};

        Core::TArray<FStaticCasterCell> mStaticCasterCells{};
        Core::FRevision mStaticCellLayout{};

        /**
         * @brief 움직이지 않는 그림자 캐스터의 경계이며, 지역광이 화면에 영향을 주는지 판정할 때 씁니다.
         * @details 매 프레임 장면 전체를 훑지 않도록 mStaticCasterBoundsLayout이 바뀔 때만 다시 모읍니다.
         */
        Core::TArray<FBox> mStaticCasterBounds{};

        /**
         * @brief mStaticCasterBounds를 모을 때의 FScene::GetStaticCasterLayoutRevision 값입니다.
         */
        Core::FRevision mStaticCasterBoundsLayout{};

        /**
         * @brief 방향광 캐스케이드 번호별로 마지막에 그린 상태입니다.
         */
        Core::TArray<FCascadeCache> mCascadeCache{};

        /**
         * @brief 이번 Build에서 읽은 장면의 정적 캐스터 개정입니다.
         */
        Core::FRevision mStaticCasterRevision{};

        /**
         * @brief 이번 Build에서 0번 외 캐스케이드를 정적·움직이는 캐스터로 나눠 그리는지 여부입니다.
         */
        bool mSplitStaticCasters{};

        /**
         * @brief BeginFrame마다 1씩 늘어 캐스케이드 갱신 차례를 정하는 프레임 번호입니다.
         */
        Uint64 mFrameNumber{};

        /**
         * @brief 미리보기에 표시할 광원별 아틀라스 타일 목록입니다.
         */
        Core::TArray<RenderCore::FShadowAtlasTile> mTiles{};

        /**
         * @brief 원본 광원마다 그림자 맵의 1 기반 시작 인덱스와 개수를 저장합니다.
         */
        Core::TArray<Core::TStaticArray<Uint32, 2>> mLightRanges{};

        /**
         * @brief 미리보기 전체 화면 삼각형의 정점 셰이더입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11VertexShader> mPreviewVertexShader{};

        /**
         * @brief 깊이 값을 미리보기 명도로 변환하는 픽셀 셰이더입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11PixelShader> mPreviewPixelShader{};

        /**
         * @brief 모든 그림자 맵의 샘플링 정보를 담는 구조화 버퍼입니다.
         */
        RenderCore::TStructuredBuffer<Renderer::FGpuShadow> mShadowBuffer{};

        /**
         * @brief 그림자 캐스케이드 선택에 필요한 카메라와 필터 옵션의 상수 버퍼입니다.
         */
        RenderCore::TConstantBuffer<Core::TStaticArray<FVector4, 3>> mViewBuffer{};

        RenderCore::TConstantBuffer<Core::TStaticArray<FVector4, 2>> mDepthBuffer{};
        Uint32 mDirectionalShadowStart{};
        Uint32 mDirectionalShadowCount{};
        FVector mDirectionalShadowDirection{};

        /**
         * @brief 현재 뷰에 적용 중인 그림자 렌더링 옵션입니다.
         */
        RenderCore::FShadowSettings mSettings{};

        /**
         * @brief 그림자 깊이를 비교 샘플링하는 샘플러입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11SamplerState> mSampler{};

        /**
         * @brief 깊이 검사를 끈 미리보기 패스의 상태입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> mPreviewDepthState{};

        /**
         * @brief 현재 뷰에서 유효한 그림자 맵을 셰이더에 제공할 수 있는지 나타냅니다.
         */
        bool mEnabled{};

        /**
         * @brief 현재 프레임의 그림자 미리보기 요청 상태입니다.
         */
        bool mPreviewRequested{};

        /**
         * @brief 그림자 미리보기 재생성 필요 여부입니다.
         */
        bool mPreviewDirty{true};
    };

}
