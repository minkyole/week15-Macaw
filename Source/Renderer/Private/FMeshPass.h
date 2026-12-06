/**
 * @file FMeshPass.h
 * @brief 장면 프리미티브를 선별해 정렬된 메시 드로 목록을 만드는 메시 패스의 기반 클래스입니다.
 * @ingroup Renderer
 */

#pragma once

#include "Core/ReflectionMacros.h"
#include "Core/Math/FMatrix.h"
#include "EMeshPass.h"
#include "FMeshDrawCommand.h"
#include "FMeshPassParameters.h"
#include "Core/Types.h"

#include <memory>

#include <d3d11.h>

namespace Asset {
    class UMaterial;
    class UStaticMesh;
}

namespace Engine {
    struct FParticleMeshBatch;
    struct FSceneViewFamily;
}

namespace Renderer {

    struct FDirectionalShadowCull;

    class FRenderer;
    class FScene;
    struct FLandscapeViewLods;
    struct FScenePrimitive;

    /**
     * @brief 장면 프리미티브를 선별해 정렬된 메시 드로 목록을 만드는 메시 패스의 기반 클래스입니다.
     * @details 프러스텀 컬링·메시 준비·정렬은 이 클래스가 공통으로 수행하고, 대상 프리미티브와 파이프라인·머티리얼 선택은 파생 패스가 정합니다. 타깃 바인딩과 드로 제출은 렌더러가 담당합니다.
     */
    class FMeshPass {
    public:
        /**
         * @brief 경계 상자의 8개 꼭짓점이 모두 같은 클립 평면 밖에 있지 않은지 검사합니다.
         * @param[in] ViewProjection 월드 좌표를 클립 공간으로 변환하는 행렬입니다.
         * @param[in] Bounds 검사할 월드 경계 상자입니다.
         * @return 절두체와 겹칠 수 있으면 true입니다.
         */
        static bool IsVisible(const FMatrix& ViewProjection, const FBox& Bounds);

        /**
         * @brief 경계 중심의 뷰 깊이(클립 w)를 계산합니다.
         * @param[in] ViewProjection 월드 좌표를 클립 공간으로 변환하는 행렬입니다.
         * @param[in] Bounds 깊이를 잴 월드 경계 상자입니다.
         * @return 카메라 앞쪽 거리이며, 가까울수록 작습니다.
         */
        static float GetViewDepth(const FMatrix& ViewProjection, const FBox& Bounds);
        static float GetTextureScreenSize(const Engine::FSceneViewFamily& Family, const FBox& Bounds);

        /**
         * @brief 파이프라인 조회와 메시 자원 생성에 사용할 렌더러 의존성을 보관합니다.
         * @param[in] Renderer 파이프라인과 기본 머티리얼을 조회할 렌더러입니다.
         * @param[in] Device 메시·머티리얼 GPU 자원 생성에 사용할 Direct3D 장치의 비소유 주소입니다.
         * @param[in] Context 머티리얼 상수 업로드에 사용할 Direct3D 11 장치 컨텍스트의 비소유 주소입니다.
         * @param[in] Meshes 기본 프리미티브 종류별 공유 메시의 소유 배열입니다.
         */
        FMeshPass(Renderer::FRenderer& Renderer, ID3D11Device* Device, ID3D11DeviceContext* Context, const Core::TStaticArray<std::unique_ptr<Asset::UStaticMesh>, 3>& Meshes);

        /**
         * @brief 객체 수명을 끝냅니다.
         */
        virtual ~FMeshPass();

        /**
         * @brief 렌더러가 소유하는 고유 패스이므로 복사를 금지합니다.
         */
        FMeshPass(const Renderer::FMeshPass&) = delete;

        /**
         * @brief 렌더러가 소유하는 고유 패스이므로 대입을 금지합니다.
         * @return 갱신된 자기 자신(*this)의 참조입니다.
         */
        Renderer::FMeshPass& operator=(const Renderer::FMeshPass&) = delete;

    public:
        /**
         * @brief 입력 레이아웃과 패스 전후 바인딩 정책을 결정할 패스 종류를 반환합니다.
         * @return 이 패스의 종류입니다.
         */
        virtual Renderer::EMeshPass GetType() const = 0;

        /**
         * @brief 패스 정책으로 프리미티브를 선별하고 파이프라인·머티리얼·메시 순으로 정렬된 드로 목록을 만듭니다.
         * @param[in] Scene 그릴 프리미티브를 가진 렌더 장면입니다.
         * @param[in] Family 표시 모드와 표시 플래그를 가진 현재 뷰 요청입니다.
         * @param[in] ViewProjection 프러스텀 컬링에 사용할 월드→클립 행렬입니다.
         * @param[out] Commands 정렬된 드로 목록을 받습니다.
         * @param[out] Primitives 드로 목록에 포함된 프리미티브 수를 받습니다.
         * @param[in] CasterMobility 그림자 깊이 패스에서 정적·움직이는 캐스터 중 그릴 쪽입니다.
         * @param[in] Candidates nullptr가 아니면 장면 전체 대신 이 장면 배열 위치(오름차순)만 검사합니다.
         * @return 패스에 필요한 기본 파이프라인을 준비하면 true입니다.
         */
        bool BuildCommands(const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, const FMatrix& ViewProjection, const FLandscapeViewLods* LandscapeLods, const FDirectionalShadowCull* DirectionalShadowCull, Core::TArray<Renderer::FMeshDrawCommand>& Commands, Uint32& Primitives, Renderer::EShadowCasterMobility CasterMobility = Renderer::EShadowCasterMobility::All, const Core::TArray<Index_t>* Candidates = nullptr, bool CandidatesCulled = false);

    protected:
        /**
         * @brief 드로 목록을 만들기 전에 패스가 공통으로 사용할 파이프라인과 머티리얼을 준비합니다.
         * @param[in] Family 표시 모드를 가진 현재 뷰 요청입니다.
         * @return 기본 파이프라인을 준비하면 true이며, false이면 이번 패스를 그리지 않습니다.
         */
        virtual bool BeginCommands(const Engine::FSceneViewFamily& Family) = 0;

        /**
         * @brief 프리미티브가 이 패스의 대상인지 검사합니다.
         * @details 텍스트·스프라이트 제외와 프러스텀 컬링은 기반 클래스가 따로 수행합니다.
         * @param[in] Primitive 검사할 렌더 프리미티브입니다.
         * @param[in] Family 표시 플래그를 가진 현재 뷰 요청입니다.
         * @return 이 패스에서 그려야 하면 true입니다.
         */
        virtual bool Includes(const Renderer::FScenePrimitive& Primitive, const Engine::FSceneViewFamily& Family) const = 0;

        /**
         * @brief 준비된 메시의 SubMesh마다 이 패스의 드로 명령을 추가합니다.
         * @param[in] Primitive 월드 행렬과 머티리얼 슬롯을 가진 렌더 프리미티브입니다.
         * @param[in] Mesh GPU 자원이 준비된 정적 메시입니다.
         * @param[in] Family 표시 모드를 가진 현재 뷰 요청입니다.
         * @param[in,out] Commands 드로 명령을 추가할 목록입니다.
         */
        virtual void AddCommands(const Renderer::FScenePrimitive& Primitive, Asset::UStaticMesh& Mesh, const Engine::FSceneViewFamily& Family, Core::TArray<Renderer::FMeshDrawCommand>& Commands, const Engine::FParticleMeshBatch* ParticleBatch) = 0;

        static Asset::UMaterial* ResolveMaterial(const Renderer::FScenePrimitive& Primitive, Index_t MaterialIndex, Asset::UMaterial* Default, const Engine::FParticleMeshBatch* ParticleBatch);

        /**
         * @brief SubMesh가 이번 프레임에 천 결과로 그려야 하는 천 섹션인지 검사합니다.
         * @param[in] Primitive 천 입자 버퍼를 가진 렌더 프리미티브입니다.
         * @param[in] SubMeshIndex 검사할 SubMesh 번호입니다.
         * @return 천 섹션이고 메시의 천 정점 버퍼와 입자 버퍼가 준비되어 있으면 그 천 에셋 번호, 아니면 InvalidIndex입니다.
         */
        static Index_t GetClothAssetIndex(const Renderer::FScenePrimitive& Primitive, Index_t SubMeshIndex);

        /**
         * @brief 단순화 오차가 카메라 화면에서 1픽셀 이하인 가장 거친 LOD를 고릅니다.
         * @details 언리얼은 LOD 오차(MaxDeviation)가 허용 픽셀 오차가 되는 거리로 화면 크기 기준을 정합니다(StaticMesh.cpp:3064, SceneManagement.cpp:966).
         *          그림자 패스도 카메라 기준으로 고르므로 표면과 그림자가 같은 LOD를 씁니다.
         * @param[in] Primitive 그릴 프리미티브입니다.
         * @param[in] Mesh 그릴 메시입니다.
         * @param[in] Family 카메라 뷰가 있는 뷰 패밀리입니다.
         * @return 사용할 LOD 번호입니다.
         */
        Index_t SelectLod(const Renderer::FScenePrimitive& Primitive, const Asset::UStaticMesh& Mesh, const Engine::FSceneViewFamily& Family) const;

    private:
        void AddParticleCommands(const Renderer::FScenePrimitive& Primitive, const Engine::FSceneViewFamily& Family, const FMatrix& ViewProjection, Core::TArray<Renderer::FMeshDrawCommand>& Commands, Uint32& Primitives);

    protected:
        /**
         * @brief 파이프라인과 기본 머티리얼을 조회할 렌더러의 비소유 주소입니다.
         */
        Renderer::FRenderer* mRenderer{};

        /**
         * @brief 메시·머티리얼 GPU 자원 생성에 사용할 Direct3D 장치의 비소유 주소입니다.
         */
        ID3D11Device* mDevice{};

        /**
         * @brief 머티리얼 상수 업로드에 사용할 Direct3D 11 장치 컨텍스트의 비소유 주소입니다.
         */
        ID3D11DeviceContext* mContext{};

        /**
         * @brief 기본 프리미티브 종류별 공유 메시 배열의 비소유 주소입니다.
         */
        const Core::TStaticArray<std::unique_ptr<Asset::UStaticMesh>, 3>* mMeshes{};
    };

}
