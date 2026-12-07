/**
 * @file Renderer.h
 * @brief Direct3D 11 렌더러와 프레임 제출을 제공합니다.
 * @ingroup Renderer
 */

#pragma once

#include "Core/ReflectionMacros.h"
#include "Asset/FMeshData.h"
#include "Engine/FSceneInterface.h"
#include "Engine/FRenderTarget.h"
#include "Engine/FSceneViewFamily.h"
#include "Engine/FDrawVertex.h"
#include "Engine/EPrimitiveType.h"
#include "Engine/EVertexFactoryType.h"
#include "Engine/EEditorMesh.h"
#include "RenderCore/FRenderStats.h"

#include <filesystem>
#include "RenderCore/TConstantBuffer.h"
#include "RenderCore/TInstanceBuffer.h"
#include "RenderCore/TVertexBuffer.h"
#include "RenderCore/IRendererModule.h"
#include "RenderCore/Shader/FShaderManager.h"
#include "Asset/UStaticMesh.h"
#include "Asset/UTexture2D.h"
#include "Asset/UMaterial.h"
#include "Renderer/FLineVertex.h"
#include "Core/Types.h"

#include <d3d11.h>
#include <span>
#include <wrl/client.h>

namespace Asset {
    class FAssetManager;
}

namespace Renderer {

    class FTextRenderer;
    class FSpriteRenderer;
    class FParticleRenderer;
	class FGameUIRenderer;
    class FMaterialPipeline;
    class FShaderInstance;
    class FLightingResources;
    class FGpuSkinCache;
    class FHzbOcclusion;
    class FHzbPyramid;
    class FDXRenderTarget;
    class FViewVisibility;
    class FShadowResources;
    class FPostProcessResources;
    class FSkyResources;
    class FGridResources;
    class FScene;
    class FLandscapeRenderSystem;
    struct FLandscapeViewLods;
    struct FPassTarget;
    struct FMeshPassParameters;
    struct FMeshDrawCommand;
    struct FMeshInstanceData;
    struct FEditorMeshConstants;
    class FMeshPass;
    class FShadowDepthPass;
    class FOpaqueMeshPass;
    class FTranslucencyMeshPass;
    class FDecalPass;
    class FDeferredLightingPass;
    class FGpuProfiler;

    enum class EMeshPass : Uint8;

    /**
     * @brief Direct3D 11 장치, 스왑 체인, 메시와 프레임 렌더링을 관리합니다.
     * @ingroup Renderer
     */
    class FRenderer final : public RenderCore::IRendererModule {
    public:

        /**
         * @brief FRenderer의 초기 상태와 전달받은 의존성을 구성합니다.
         */
        FRenderer();

        /**
         * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
         */
        ~FRenderer() override;

        /**
         * @brief 레지스트리에 등록된 고유 객체이므로 복사·이동 생성을 금지합니다.
         */
        FRenderer(const Renderer::FRenderer&) = delete;

        /**
         * @brief 고유한 객체 수명을 유지하기 위해 대입을 금지합니다.
         * @return 갱신된 자기 자신(*this)의 참조입니다.
         */
        Renderer::FRenderer& operator=(const Renderer::FRenderer&) = delete;

    public:

        /**
         * @brief Direct3D 11 장치, 스왑 체인과 렌더 파이프라인을 준비합니다.
         * @param[in] WindowHandle 렌더링할 네이티브 Win32 창 핸들입니다.
         * @param[in] Width 창 클라이언트 영역의 가로 픽셀 수입니다.
         * @param[in] Height 창 클라이언트 영역의 세로 픽셀 수입니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        bool Initialize(void* WindowHandle, Uint32 Width, Uint32 Height) override;

        /**
         * @brief 장면 파이프라인 없이 창과 스왑체인·장치를 초기화합니다.
         * @param[in] WindowHandle 연결할 네이티브 창 핸들입니다.
         * @param[in] Width 창 클라이언트 영역의 가로 픽셀 수입니다.
         * @param[in] Height 창 클라이언트 영역의 세로 픽셀 수입니다.
         * @return 성공하면 true, 실패하면 false입니다.
         */
        bool InitializeUi(void* WindowHandle, Uint32 Width, Uint32 Height);

        /**
         * @brief 종속 객체를 역순으로 정리하고 여러 번 호출해도 안전한 종료 상태로 만듭니다.
         */
        void Shutdown() override;

        /**
         * @brief 렌더러 장치를 참조하는 새로운 렌더 장면을 생성합니다.
         * @return 생성한 객체의 단독 소유권이며, 실패하면 nullptr입니다.
         */
        std::unique_ptr<Engine::FSceneInterface> AllocateScene() override;

        /**
         * @brief CPU 메시를 종류별 GPU 정점·인덱스 버퍼에 업로드합니다.
         * @param[in] Type 기본 프리미티브 종류입니다.
         * @param[in] Mesh 업로드할 CPU 메시입니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        bool UploadMesh(Engine::EPrimitiveType Type, const Asset::FMeshData& Mesh) override;

        /**
         * @brief 지정한 픽셀 크기의 오프스크린 렌더 타깃을 생성합니다.
         * @param[in] Width 렌더 타깃의 가로 픽셀 수입니다.
         * @param[in] Height 렌더 타깃의 세로 픽셀 수입니다.
         * @return 생성한 객체의 단독 소유권이며, 실패하면 nullptr입니다.
         */
        std::unique_ptr<Engine::FRenderTarget> CreateRenderTarget(Uint32 Width, Uint32 Height) override;

        /**
         * @brief 렌더 타깃의 최종 컬러를 별도 GPU 텍스처로 복사합니다.
         * @param Target 촬영할 장면 렌더 타깃입니다.
         * @param Error 실패 원인을 기록할 출력 문자열입니다.
         * @return 호출자가 소유하는 컬러 텍스처이며 실패하면 nullptr입니다.
         */
        std::unique_ptr<Asset::UTexture2D> CaptureRenderTarget(const Engine::FRenderTarget& Target, Core::FString& Error) override;

        /**
         * @brief 원본 텍스처를 지정한 픽셀 영역에 맞춰 별도 RGBA8 GPU 이미지로 촬영합니다.
         * @param Texture 복사·표시할 텍스처입니다.
         * @param Width 출력 또는 UI 영역의 너비(픽셀)입니다.
         * @param Height 출력 또는 UI 영역의 높이(픽셀)입니다.
         * @param Region 출력 이미지의 X, Y, 너비, 높이(픽셀)입니다.
         * @param Error 실패 원인을 기록할 출력 문자열입니다.
         * @return 호출자가 소유하는 출력 텍스처이며 실패하면 nullptr이고 Error에 원인을 기록합니다.
         */
        std::unique_ptr<Asset::UTexture2D> CaptureTexture(const Asset::UTexture2D& Texture, Uint32 Width, Uint32 Height, const FVector4& Region, Core::FString& Error, bool CheckerboardBackground = false) override;

        /**
         * @brief 기존 오프스크린 렌더 타깃을 새 픽셀 크기로 변경합니다.
         * @param[in,out] Target 크기를 바꿀 렌더 타깃입니다.
         * @param[in] Width 렌더 타깃의 가로 픽셀 수입니다.
         * @param[in] Height 렌더 타깃의 세로 픽셀 수입니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        bool ResizeRenderTarget(Engine::FRenderTarget* Target, Uint32 Width, Uint32 Height) override;

        /**
         * @brief 백 버퍼 크기를 동기화하고 프레임 렌더링 통계를 초기화합니다.
         * @param[in] Width 창 클라이언트 영역의 가로 픽셀 수입니다.
         * @param[in] Height 창 클라이언트 영역의 세로 픽셀 수입니다.
         */
        void BeginFrame(Uint32 Width, Uint32 Height) override;

        /**
         * @brief 지정한 장면 뷰를 타깃에 렌더링하고 에디터 보조 선분을 그립니다.
         * @param[in] Family 장면, 출력 타깃과 카메라를 묶은 렌더 요청입니다.
         */
        void BeginRenderingViewFamily(const Engine::FSceneViewFamily& Family) override;

		// 씬 없이 뷰포트 렌더 타깃을 기본 배경색으로 초기화
		void ClearViewportRenderTarget(Engine::FRenderTarget* Target) override;

		// 씬이나 카메라 없이 지정한 렌더 타깃에 뷰포트 UI를 출력
		void RenderViewportUI(Engine::FRenderTarget* Target, const Engine::FWidgetDrawList& DrawList, const FVector2& ViewportSize) override;
		Core::TArray<float> GetViewportLineCaretOffsets(const Core::FString& Text, float& VisibleLeft) const;

        /**
         * @brief UI 렌더링에 사용할 백 버퍼와 뷰포트를 설정합니다.
         */
        void BeginUiRender() override;

        /**
         * @brief 스왑 체인의 백 버퍼를 화면에 표시합니다.
         */
        void Present() override;

        /**
         * @brief 렌더러의 현재 프레임을 스왑 체인에 표시합니다.
         * @return 프레임 표시에 성공하면 true입니다.
         */
        bool PresentFrame();

        /**
         * @brief 렌더 타깃의 최종 컬러를 스왑 체인 백 버퍼에 복사합니다.
         * @param[in] Target 복사할 렌더러 소유 렌더 타깃입니다.
         * @return 복사했으면 true, 렌더러 타깃이 아니거나 출력이 없거나 크기가 백 버퍼와 다르면 false입니다.
         * @note 복사 전에 픽셀 셰이더 0번 리소스와 출력 렌더 타깃 바인딩을 해제합니다.
         */
        bool CopyToBackBuffer(Engine::FRenderTarget* Target);
        void SetVSyncEnabled(bool Enabled);
        bool SetTextureAnisotropy(Uint32 Anisotropy);

        /**
         * @brief 렌더 타깃의 최종 색을 CPU로 읽어 PNG 파일로 저장합니다(오프스크린 캡처용).
         * @param[in] Target 저장할 렌더러 타깃입니다.
         * @param[in] Path 저장할 PNG 경로입니다.
         * @return 저장했으면 true입니다. 8비트 RGBA/BGRA 출력만 지원합니다.
         */
        bool SaveRenderTargetPng(Engine::FRenderTarget* Target, const std::filesystem::path& Path);

        /**
         * @brief 비동기 프레젠테이션의 화면 찢김 허용 설정을 변경합니다.
         * @param[in] Allow 화면 찢김을 허용하려면 true입니다.
         * @return 요청을 수락하면 true이며 지원하지 않는 허용 요청은 false입니다.
         */
        bool SetAllowTearing(bool Allow) override;

        /**
         * @brief 화면 찢김을 허용하도록 설정했는지 반환합니다.
         * @return 사용자 설정에서 화면 찢김을 허용하면 true입니다.
         */
        bool IsTearingAllowed() const override;

        /**
         * @brief 현재 DXGI 환경이 화면 찢김 허용을 지원하는지 반환합니다.
         * @return DXGI의 프레젠테이션 기능 검사에 성공하면 true입니다.
         */
        bool IsTearingSupported() const override;

        /**
         * @brief Direct3D 11 장치의 비소유 주소를 반환합니다.
         * @return 조회한 값의 비소유 주소이며, 해당 값이 없으면 nullptr입니다.
         */
        void* GetNativeDevice() const override;

        /**
         * @brief Direct3D 11 즉시 컨텍스트의 비소유 주소를 반환합니다.
         * @return 조회한 값의 비소유 주소이며, 해당 값이 없으면 nullptr입니다.
         */
        void* GetNativeContext() const override;

        /**
         * @brief 프레임 렌더링 통계를 반환합니다.
         * @return 프레임 렌더링 통계입니다.
         */
        RenderCore::FRenderStats GetStats() const override;

        /**
         * @brief 현재 그림자 아틀라스의 검사 정보를 반환합니다.
         * @return 미리보기·깊이 뷰의 비소유 주소와 타일 정보 사본입니다.
         */
        RenderCore::FShadowAtlasView GetShadowAtlasView() const override;

        /**
         * @brief 콘솔에서 조절하는 그림자 렌더링 옵션을 반환합니다.
         * @return 현재 그림자 렌더링 옵션의 사본입니다.
         */
        RenderCore::FShadowSettings GetShadowSettings() const override;

        /**
         * @brief 콘솔에서 조절하는 그림자 렌더링 옵션을 변경합니다.
         * @param[in] Settings 다음 뷰부터 적용할 그림자 렌더링 옵션입니다.
         */
        void SetShadowSettings(const RenderCore::FShadowSettings& Settings) override;

        bool IsDepthPrepassEnabled() const override;

        void SetDepthPrepassEnabled(bool Enabled) override;

        bool IsSkinCacheEnabled() const override;

        void SetSkinCacheEnabled(bool Enabled) override;

        bool IsMeshLodEnabled() const override;

        void SetMeshLodEnabled(bool Enabled) override;

        bool IsHzbOcclusionEnabled() const override;

        void SetHzbOcclusionEnabled(bool Enabled) override;

        /**
         * @brief 지금 그리는 카메라 뷰의 절두체 판정 결과를 반환합니다.
         * @return 그림자 준비와 불투명·반투명 패스를 그리는 동안만 유효하며, 없으면 nullptr입니다.
         */
        const Renderer::FViewVisibility* GetActiveVisibility() const;

        /**
         * @brief 변경된 셰이더를 다시 컴파일하고 필요한 GPU 셰이더를 갱신합니다.
         * @return 요청한 처리를 완료하면 true, 실패하면 false입니다.
         */
        bool ReloadChangedShaders() override;
        bool ReloadAllShaders() override;
        Core::TArray<RenderCore::FShaderDescription> GetShaderValidationTargets(const std::filesystem::path& Path) const override;

        /**
         * @brief 폰트 메트릭으로 텍스트의 로컬 평면 경계를 계산합니다.
         * @param[in] Text UTF-8 문자열입니다.
         * @param[out] Minimum 계산한 최소 경계 좌표입니다.
         * @param[out] Maximum 계산한 최대 경계 좌표입니다.
         * @return 조건을 만족하면 true입니다.
         */
        bool GetTextBounds(const Core::FString& Text, FVector2& Minimum, FVector2& Maximum) const override;

        /**
         * @brief 머티리얼별 GPU 파이프라인을 반환합니다.
         * @param[in] Material 조회할 머티리얼 설정입니다.
         * @param[in] Mode 파이프라인에 적용할 조명·와이어프레임·법선 표시 모드입니다.
         * @param[in] FactoryType 정적 메시, 스키닝, 지형 등 표면 셰이더의 정점 처리 경로입니다.
         * @return 대상의 비소유 주소이며, 없거나 유효하지 않으면 nullptr입니다.
         * @param[in] ReceiveShadows 그림자 수신 셰이더 변형의 사용 여부입니다.
         * @param[in] Cloth 스키닝 경로에서 천 시뮬레이션 정점을 적용할 파이프라인 변형을 선택합니다.
         */
        Renderer::FMaterialPipeline* GetMaterialPipeline(const Asset::UMaterial& Material, Engine::EViewMode Mode = Engine::EViewMode::Lit_Phong, Engine::EVertexFactoryType FactoryType = Engine::EVertexFactoryType::Static, bool ReceiveShadows = true, bool Cloth = false, bool LandscapeHoles = false, Core::FString* Error = nullptr);
        bool ValidateMaterialGraph(Asset::UMaterial& Material, Core::FString& Error, Uint32& ErrorExpression);

        /**
         * @brief 그림자 아틀라스 깊이 패스에 사용할 깊이 전용 파이프라인을 반환합니다.
         * @param[in] FactoryType 깊이 셰이더에 적용할 지오메트리별 정점 처리 경로입니다.
         * @param[in] Cloth 스키닝 경로에서 천 시뮬레이션 정점을 적용할 깊이 셰이더 변형을 선택합니다.
         * @return 대상의 비소유 주소이며, 셰이더를 다시 컴파일하는 중이거나 실패하면 nullptr입니다.
         */
        Renderer::FMaterialPipeline* GetDepthPipeline(Engine::EVertexFactoryType FactoryType = Engine::EVertexFactoryType::Static, bool Cloth = false, bool LandscapeHoles = false);

        /**
         * @brief 머티리얼이 없는 메시가 사용할 기본 머티리얼을 반환합니다.
         * @return 대상의 비소유 주소이며, 아직 생성하지 않았으면 nullptr입니다.
         */
        Asset::UMaterial* GetDefaultMaterial() const;

        /**
         * @brief 프로젝트 콘텐츠의 셰이더 경로와 컴파일 캐시 경로를 설정합니다.
         * @param[in] Assets 셰이더 원본 경로를 제공하는 프로젝트 에셋 관리자입니다.
         * @param[in] CacheDirectory 컴파일된 셰이더의 캐시 파일을 보관할 폴더입니다.
         * @param[in] ForwardShading true이면 포워드 셰이딩을 사용합니다.
         */
        void SetProjectPaths(const Asset::FAssetManager& Assets, const std::filesystem::path& CacheDirectory, bool ForwardShading = false);
        bool UsesForwardShading() const override;

    private:
        /**
         * @brief FTranslucencyMeshPass에서 내부 연결 또는 저장 상태에 접근하도록 허용합니다.
         */
        friend class FTranslucencyMeshPass;

        /**
         * @brief 코드·패스·인스턴싱·스키닝 조합의 GPU 셰이더 인스턴스를 조회합니다.
         * @param[in] Description 소스·프로필·진입점·매크로를 지정한 셰이더 설명입니다.
         * @param[in] Pass 변형·입력 레이아웃을 고를 메시 패스입니다.
         * @param[in] Instanced 인스턴스 정점 스트림을 사용하면 true입니다.
         * @param[in] Skinned 본 인덱스·가중치 스트림을 사용하면 true입니다.
         * @param[in] SourceShader 컴파일 결과를 보관할 객체의 비소유 주소이며, nullptr이면 관리자가 소유하는 셰이더를 사용합니다.
         * @return 조합에 대응하는 공유 셰이더 인스턴스입니다.
         */
        std::shared_ptr<Renderer::FShaderInstance> GetShaderInstance(const RenderCore::FShaderDescription& Description, Renderer::EMeshPass Pass, bool Instanced, bool Skinned, RenderCore::UShader* SourceShader = nullptr, Core::FString* Error = nullptr);

        /**
         * @brief 스왑 체인을 조정하고 백 버퍼 렌더 타깃 뷰를 생성합니다.
         * @param[in] Width 창 클라이언트 영역의 가로 픽셀 수입니다.
         * @param[in] Height 창 클라이언트 영역의 세로 픽셀 수입니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        bool CreateBackBuffer(Uint32 Width, Uint32 Height);

        /**
         * @brief 메시·선분·기즈모 셰이더, 입력 레이아웃과 고정 파이프라인 상태를 생성합니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        bool CreatePipeline();

        /**
         * @brief 장면 렌더링에 사용할 셰이더와 입력 레이아웃을 생성합니다.
         * @return 요청한 처리를 완료하면 true, 실패하면 false입니다.
         */
        bool CreateShaders();
        bool ReloadShaders(bool ForceCompile);

        /**
         * @brief 고정 에디터 메시의 로컬 정점과 인덱스를 종류별 불변 GPU 버퍼에 업로드합니다.
         * @return 모든 버퍼를 생성하면 true이며 GPU 자원 생성 실패는 치명적 오류로 처리합니다.
         */
        bool CreateEditorMeshes();

        /**
         * @brief 내장 HLSL 소스를 지정한 진입점과 프로파일로 컴파일합니다.
         * @param[in] Source 컴파일할 HLSL 소스의 주소입니다.
         * @param[in] Entry 셰이더 진입점 이름입니다.
         * @param[in] Target 셰이더 컴파일 프로파일(예: vs_5_0)입니다.
         * @param[out] Code 성공 시 컴파일된 셰이더를 받습니다.
         * @return 성공하면 true, 컴파일에 실패하면 false입니다.
         */
        bool Compile(const std::filesystem::path& Source, const char* Entry, const char* Target, CoreUObject::TObjectRef<RenderCore::UShader>& Code);

        /**
         * @brief 월드 선은 깊이를 기록하고 편집 오버레이 선은 깊이 검사 없이 그립니다.
         * @param[in] Elements 이번 프레임의 에디터 보조 도형입니다.
         * @param[in] DepthTest 깊이 검사를 적용할지 지정합니다.
         */
        void DrawLines(const Engine::FPrimitiveDrawInterface* Elements, bool DepthTest, bool DepthWrite = true);
        void DrawTriangles(const Engine::FPrimitiveDrawInterface* Elements);

        /**
         * @brief 깊이 검사 단계에 해당하는 에디터 메시들을 GPU에 제출합니다.
         * @param[in] Elements 이번 프레임의 에디터 도형 요청 목록입니다.
         * @param[in] DepthTest 현재 제출할 깊이 검사 단계입니다.
         */
        void DrawMeshes(const Engine::FPrimitiveDrawInterface* Elements, bool DepthTest);

        /**
         * @brief 장면 패스의 타일 조명 자원과 그림자 아틀라스를 업로드·바인딩합니다.
         * @param[in] Family 장면·카메라·출력 타깃·표시 플래그를 묶은 현재 뷰 요청입니다.
         * @return 필요한 조명 자원 준비에 성공하면 true입니다.
         */
        bool PrepareLighting(const Engine::FSceneViewFamily& Family);

        /**
         * @brief 조명과 그림자 샘플링에 사용한 셰이더 리소스 바인딩을 해제합니다.
         */
        void FinishLighting();

        /**
         * @brief 패스 타깃의 색상과 깊이·스텐실을 지웁니다.
         * @details 시저가 없으면 뷰 전체를 지웁니다. 시저가 있으면 그 영역의 깊이만 클리어 드로로 1로 지우며, 이때 색상과 스텐실은 유지합니다.
         * @param[in] Target 지울 색상·깊이 뷰와 선택적 시저 영역을 가진 패스 타깃입니다.
         * @param[in] Color 색상 뷰를 지울 RGBA 값이며, nullptr이면 색상은 유지합니다.
         */
        void ClearTarget(const Renderer::FPassTarget& Target, const float* Color);

        /**
         * @brief 깊이 텍스처를 타깃의 시저 영역에 그대로 복사합니다. 원본 크기와 타깃 뷰포트 크기가 같아야 합니다.
         */
        void CopyDepth(const Renderer::FPassTarget& Target, ID3D11ShaderResourceView* Source);
        bool CopyCheckerboardBackground(Asset::UTexture2D& Target);

        /**
         * @brief 그림자 맵마다 캐시된 아틀라스 타일이 현재 상태와 다를 때만 타일을 지우고 깊이를 다시 그립니다.
         * @param[in] Scene 그림자 캐스터와 광원을 가진 렌더 장면입니다.
         * @param[in] Family 현재 뷰 요청입니다.
         */
        void DrawShadowDepths(const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, const FLandscapeViewLods& LandscapeLods);

        /**
         * @brief 메시 패스 인스턴스가 만든 드로 목록을 패스 타깃에 그립니다.
         * @details 무엇을 그릴지는 패스가 정하고, 모든 메시 패스의 타깃 바인딩·상태 설정·드로 제출은 이 함수 한 곳에서 수행합니다.
         * @param[in,out] Pass 프리미티브 선별과 파이프라인·머티리얼 선택을 맡은 메시 패스입니다.
         * @param[in] Scene 그릴 프리미티브와 광원을 가진 렌더 장면입니다.
         * @param[in] Family 표시 모드와 표시 플래그를 가진 현재 뷰 요청입니다.
         * @param[in] Parameters 출력 타깃과 뷰 투영 행렬입니다.
         * @param MarkDecalReceivers 데칼 수신 여부를 스텐실 상태에 반영할지 여부입니다.
         * @return 패스에 필요한 파이프라인과 조명을 준비해 드로 목록을 제출했으면 true입니다.
         */
        bool DrawMeshPass(Renderer::FMeshPass& Pass, const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, const Renderer::FMeshPassParameters& Parameters, bool MarkDecalReceivers = false);

        enum class ELandscapeDebugMode : Uint8 {
            None,
            LodColors,
            WireframeOnTop,
            Brush
        };

        Renderer::FMaterialPipeline* GetDepthPipeline(Engine::EVertexFactoryType FactoryType, bool Cloth, bool LandscapeHoles, ELandscapeDebugMode DebugMode, bool TwoSided);

        /**
         * @brief 셰이더 경로·이름으로 문자열 키를 만들어 파이프라인을 찾고, 없으면 컴파일합니다. GetMaterialPipeline이 프레임 캐시에 없을 때만 부릅니다.
         */
        Renderer::FMaterialPipeline* FindMaterialPipeline(const Asset::UMaterial& Material, Engine::EViewMode Mode, Engine::EVertexFactoryType FactoryType, bool ReceiveShadows, bool Cloth, bool LandscapeHoles, Core::FString* Error);

        /**
         * @brief 깊이 파이프라인을 문자열 키로 찾고, 없으면 컴파일합니다. GetDepthPipeline이 프레임 캐시에 없을 때만 부릅니다.
         */
        Renderer::FMaterialPipeline* FindDepthPipeline(Engine::EVertexFactoryType FactoryType, bool Cloth, bool LandscapeHoles, ELandscapeDebugMode DebugMode, bool TwoSided);

        /**
         * @brief 파이프라인 조회 인자를 그대로 묶은 키입니다. 문자열을 만들지 않고 비교·해시합니다.
         * @details 머티리얼이 nullptr이면 깊이 파이프라인이며, 이때 mMode는 지형 디버그 모드입니다.
         *          셰이더·노멀 맵·블렌드 모드처럼 에디터가 프레임 중간에 바꿀 수 있는 값도 넣어 바뀌면 다른 키가 되게 합니다.
         */
        struct FPipelineLookupKey {
            const void* mMaterial{};
            const void* mShader{};
            const void* mNormalMap{};
            Uint8 mMode{};
            Uint8 mFactoryType{};
            Uint8 mBlendMode{};
            Uint8 mFlags{};

            bool operator==(const FPipelineLookupKey&) const = default;
        };

        struct FPipelineLookupKeyHash {
            std::size_t operator()(const FPipelineLookupKey& Key) const noexcept;
        };
        Renderer::FMaterialPipeline* GetLandscapeDebugPipeline(ELandscapeDebugMode Mode, bool HasHoles, bool TwoSided);
        Uint32 DrawLandscapeDebugPass(const Renderer::FPassTarget& Target, std::span<const Renderer::FMeshDrawCommand> Commands, ELandscapeDebugMode Mode, const Engine::FLandscapeBrushPreview* Brush = nullptr);

        /**
         * @brief 정렬된 드로 목록을 상태 변경을 줄여 제출하고 인스턴스를 묶어 그립니다.
         * @param[in] Rasterizer 메시 파이프라인의 래스터 상태를 덮어쓸 상태입니다.
         * @param[in] Pass 머티리얼 바인딩과 통계 대상을 정할 메시 패스 종류입니다.
         * @param[in] Commands 메시 패스가 만든 정렬된 드로 목록입니다.
         * @param MarkDecalReceivers 명령의 데칼 수신 여부를 스텐실에 기록할지 여부입니다.
         * @return 제출한 드로 호출 수입니다.
         */
        Uint32 SubmitMeshCommands(ID3D11RasterizerState* Rasterizer, Renderer::EMeshPass Pass, std::span<const Renderer::FMeshDrawCommand> Commands, bool MarkDecalReceivers, const Engine::FLandscapeBrushPreview* Brush = nullptr, bool UploadInstances = true, const Renderer::FHzbPyramid* OcclusionPyramid = nullptr);

        Index_t GetMeshCommandBatchEnd(std::span<const Renderer::FMeshDrawCommand> Commands, Index_t First, bool TranslucencyPass, bool MarkDecalReceivers) const;
        bool BuildOcclusionPyramid(Renderer::FDXRenderTarget& Target, const FMatrix& ViewProjection);
        ID3D11Buffer* CullMeshCommands(const Renderer::FHzbPyramid& Pyramid, std::span<const Renderer::FMeshDrawCommand> Commands, bool TranslucencyPass, bool MarkDecalReceivers);

        /**
         * @brief 화면에서 크게 보이는 정적 메시(가림막)만 픽셀 셰이더 없이 깊이를 먼저 기록합니다.
         * @details 베이스 패스와 같은 파이프라인의 정점 셰이더를 쓰므로 위치가 비트 단위로 같고, 베이스 패스는 LESS_EQUAL로 가장 앞 픽셀만 셰이딩합니다.
         *          스킨·천·파티클·지형과 작은 메시는 빼며, 이들은 베이스 패스에서 평소처럼 깊이를 씁니다.
         * @param[in] Rasterizer 베이스 패스와 같은 래스터 상태입니다.
         * @param[in] Commands 불투명 패스가 만든 정렬된 드로 목록이며, 인스턴스 데이터를 이 함수가 올립니다.
         * @return 제출한 드로 호출 수입니다.
         */
        Uint32 SubmitDepthPrepass(ID3D11RasterizerState* Rasterizer, std::span<const Renderer::FMeshDrawCommand> Commands);

        /**
         * @brief 드로 목록의 인스턴스 데이터를 인스턴스 버퍼에 올리고 바인딩합니다. 인스턴스 파이프라인이 없으면 아무것도 하지 않습니다.
         */
        void UploadMeshInstances(std::span<const Renderer::FMeshDrawCommand> Commands);
        ID3D11BlendState* GetTranslucencyBlendState(const Asset::UMaterial* Material) const;

    private:

        /**
         * @brief 프레임 광원 버퍼와 타일 컬링 자원입니다.
         */
        std::unique_ptr<Renderer::FLightingResources> mLightingResources{};

        /**
         * @brief 포즈가 바뀐 스켈레탈 메시를 프레임 시작에 한 번 스키닝하는 컴퓨트 자원입니다.
         */
        std::unique_ptr<Renderer::FGpuSkinCache> mGpuSkinCache{};

        /**
         * @brief 현재 뷰의 HZB와 간접 드로 인자를 만드는 컴퓨트 자원입니다.
         */
        std::unique_ptr<Renderer::FHzbOcclusion> mHzbOcclusion{};

        /**
         * @brief 뷰마다 다시 채우는 절두체 판정 결과입니다.
         */
        std::unique_ptr<Renderer::FViewVisibility> mViewVisibility{};

        /**
         * @brief 지금 그리는 뷰의 판정 결과이며, 메시 패스와 그림자 준비가 읽습니다.
         */
        const Renderer::FViewVisibility* mActiveVisibility{};

        /**
         * @brief 장면 컬러·깊이를 읽는 후처리 셰이더와 GPU 상태의 소유 객체입니다.
         */
        std::unique_ptr<Renderer::FPostProcessResources> mPostProcessResources{};

        /**
         * @brief 기본 하늘 파노라마와 셰이더의 소유 객체입니다.
         */
        std::unique_ptr<Renderer::FSkyResources> mSkyResources{};

        /**
         * @brief 에디터 그리드 셰이더와 GPU 상태의 소유 객체입니다.
         */
        std::unique_ptr<Renderer::FGridResources> mGridResources{};

        /**
         * @brief 그림자 아틀라스와 관련 GPU 자원을 관리하는 소유 객체입니다.
         */
        std::unique_ptr<Renderer::FShadowResources> mShadowResources{};

        /**
         * @brief 콘솔에서 조절하는 그림자 렌더링 옵션입니다.
         */
        RenderCore::FShadowSettings mShadowSettings{};

        /**
         * @brief 불투명 패스 앞에 깊이 프리패스를 그려 G-buffer 오버드로를 없앨지 여부이며, 콘솔 r.DepthPrepass로 바꿉니다.
         */
        bool mDepthPrepass{true};

        /**
         * @brief 스켈레탈 메시를 GPU 스킨 캐시로 미리 변형할지 여부이며, 콘솔 r.SkinCache로 바꿉니다.
         * @details 언리얼 r.SkinCache.CompileShaders(GPUSkinCache.cpp:93)처럼 기본은 끕니다. 캐시는 정점마다 72바이트를 읽고 40바이트를 써야 하므로
         *          같은 정점을 여러 패스가 다시 그릴 때만 이득이며, 캐릭터 24개 장면에서는 디스패치(1.6ms)가 절감(0.2ms)보다 컸습니다.
         */
        bool mSkinCache{false};

        /**
         * @brief 거리에 따라 단순화한 메시 LOD를 고를지 여부이며, 콘솔 r.MeshLOD로 바꿉니다.
         */
        bool mMeshLod{true};

        /**
         * @brief 현재 프레임 깊이의 HZB로 가려진 인스턴스를 GPU에서 뺄지 여부이며, 콘솔 r.HZBOcclusion으로 바꿉니다.
         * @details 언리얼은 기본으로 가림 컬링을 켜고(r.AllowOcclusionQueries), r.HZBOcclusion(SceneVisibility.cpp:123)이 HZB 방식을 고릅니다.
         */
        bool mHzbOcclusionCulling{true};

        /**
         * @brief 그림자 아틀라스 타일마다 그림자 생성 메시의 깊이를 기록하는 메시 패스입니다.
         */
        std::unique_ptr<Renderer::FShadowDepthPass> mShadowDepthPass{};

        /**
         * @brief 보이는 메시를 머티리얼과 조명으로 장면 타깃에 그리는 메시 패스입니다.
         */
        std::unique_ptr<Renderer::FOpaqueMeshPass> mOpaqueMeshPass{};
        std::unique_ptr<FLandscapeRenderSystem> mLandscapeRenderSystem{};

        /**
         * @brief 반투명 메시·스프라이트·텍스트 렌더링 패스의 소유 객체입니다.
         */
        std::unique_ptr<Renderer::FTranslucencyMeshPass> mTranslucencyMeshPass{};

        /**
         * @brief 데칼 투영 패스의 소유 포인터입니다.
         */
        std::unique_ptr<Renderer::FDecalPass> mDecalPass{};

        /**
         * @brief GBuffer 조명 합성 패스의 소유 포인터입니다.
         */
        std::unique_ptr<Renderer::FDeferredLightingPass> mDeferredLightingPass{};
        bool mForwardShading{};

        /**
         * @brief 머티리얼이 없는 메시 드로에 사용할 기본 머티리얼의 소유 객체입니다.
         */
        std::unique_ptr<Asset::UMaterial> mDefaultMaterial{};

        /**
         * @brief 텍스처 없는 머티리얼의 흰색 기본 텍스처입니다.
         */
        std::unique_ptr<Asset::UTexture2D> mDefaultMaterialTexture{};
        Microsoft::WRL::ComPtr<ID3D11Texture2D> mCheckerboardBackground{};

        /**
         * @brief 머티리얼 텍스처용 반복 샘플러입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11SamplerState> mMaterialSampler{};
        Microsoft::WRL::ComPtr<ID3D11SamplerState> mMaterialClampSampler{};

        /**
         * @brief 셰이더와 양면 정책별 파이프라인 캐시입니다.
         */
        Core::TMap<Core::FString, std::unique_ptr<Renderer::FMaterialPipeline>> mMaterialPipelines{};

        /**
         * @brief 이번 프레임에 찾은 파이프라인을 조회 인자로 다시 찾는 캐시입니다.
         * @details 같은 머티리얼·변형을 드로마다 다시 찾을 때 문자열 키를 만들지 않습니다. 머티리얼 내용이 프레임 사이에 바뀔 수 있어 BeginFrame마다 비우고,
         *          mMaterialPipelines에서 항목을 지울 때도 비워 지운 파이프라인 주소가 남지 않게 합니다.
         */
        Core::TMap<FPipelineLookupKey, Renderer::FMaterialPipeline*, FPipelineLookupKeyHash> mPipelineLookup{};

        /**
         * @brief 코드·패스·인스턴싱·스키닝별 GPU 셰이더 캐시입니다.
         */
        Core::TMap<Core::FString, std::shared_ptr<Renderer::FShaderInstance>> mShaderInstances{};

        /**
         * @brief 폰트 아틀라스 텍스트 렌더러입니다.
         */
        std::unique_ptr<Renderer::FTextRenderer> mTextRenderer{};

		// 스크린 공간 게임 UI 위젯 렌더러
		std::unique_ptr<Renderer::FGameUIRenderer> mGameUIRenderer{};

        /**
         * @brief 투명 텍스처 쿼드 렌더러입니다.
         */
        std::unique_ptr<Renderer::FSpriteRenderer> mSpriteRenderer{};

        /**
         * @brief 스프라이트 파티클 렌더러이며 프로젝트에 ParticleSprite.hlsl이 없으면 셰이더 없이 둡니다.
         */
        std::unique_ptr<Renderer::FParticleRenderer> mParticleRenderer{};

        /**
         * @brief 셰이더 컴파일·캐시·재로드 관리자입니다.
         */
        RenderCore::FShaderManager mShaderManager{};

        /**
         * @brief 엔진의 기본 HLSL 소스와 include 파일을 찾는 폴더입니다.
         */
        std::filesystem::path mShaderDirectory{};
        const Asset::FAssetManager* mAssets{};

        /**
         * @brief 다음 렌더링에서 GPU 셰이더를 다시 준비할지 나타냅니다.
         */
        bool mShadersDirty{};

        /**
         * @brief Direct3D 11 장치입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11Device> mDevice{};

        /**
         * @brief Direct3D 11 컨텍스트입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> mContext{};

        /**
         * @brief 화면 표시용 스왑 체인입니다.
         */
        Microsoft::WRL::ComPtr<IDXGISwapChain> mSwapChain{};

        /**
         * @brief 비동기 프레젠테이션에서 화면 찢김을 허용하는 사용자 설정입니다.
         */
        bool mAllowTearing{};
        bool mVSyncEnabled{true};

        /**
         * @brief 현재 DXGI 환경의 화면 찢김 허용 지원 여부입니다.
         */
        bool mTearingSupported{};

        /**
         * @brief 스왑 체인 백 버퍼의 렌더 타깃 뷰입니다.
         */
        std::unique_ptr<Asset::UTexture2D> mBackBuffer{};
        std::unique_ptr<Renderer::FDXRenderTarget> mScaledSceneTarget{};
        bool mScaledSceneUsed{};

        /**
         * @brief 보조 선분 정점 셰이더입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11VertexShader> mLineVertexShader{};

        /**
         * @brief 보조 선분 픽셀 셰이더입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11PixelShader> mLinePixelShader{};

        /**
         * @brief 선분 정점 입력 레이아웃입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11InputLayout> mLineLayout{};

        Microsoft::WRL::ComPtr<ID3D11VertexShader> mTriangleVertexShader{};
        Microsoft::WRL::ComPtr<ID3D11InputLayout> mTriangleLayout{};

        /**
         * @brief 뷰·투영 상수 버퍼입니다.
         */
        RenderCore::TConstantBuffer<FMatrix> mViewBuffer{};

        struct alignas(16) FLandscapeLodConstants {
            Uint32 mBaseQuads{};
            Uint32 mDrawLod{};
            Uint32 mMaxLod{};
            float mInteriorLod{};
            Core::TStaticArray<float, 4> mEdgeLods{};
        };

        static_assert(sizeof(FLandscapeLodConstants) == 32);
        RenderCore::TConstantBuffer<FLandscapeLodConstants> mLandscapeLodBuffer{};
        RenderCore::TConstantBuffer<Core::TStaticArray<FVector4, 2>> mLandscapeBrushBuffer{};

        struct alignas(16) FLandscapeWeightmapConstants {
            Core::TStaticArray<Uint32, 4> mChannelsByMaterialLayer{};
            Core::TStaticArray<float, 2> mInverseWeightmapSize{};
            Uint32 mEnabled{};
            Uint32 mPadding{};
            Core::TStaticArray<float, 4> mLayerTilesPerMeter{};
        };
        static_assert(sizeof(FLandscapeWeightmapConstants) == 48);
        RenderCore::TConstantBuffer<FLandscapeWeightmapConstants> mLandscapeWeightmapBuffer{};

        /**
         * @brief 화면 크기와 역수를 전달하는 선분 상수 버퍼입니다.
         */
        RenderCore::TConstantBuffer<FVector4> mLineViewBuffer{};

        /**
         * @brief 보조 선분용 동적 정점 버퍼입니다.
         */
        RenderCore::TVertexBuffer<Renderer::FLineVertex> mLineBuffer{};

        RenderCore::TVertexBuffer<Engine::FDrawVertex> mTriangleBuffer{};

        /**
         * @brief 메시 인스턴스의 객체 상수를 업로드하는 인스턴스 버퍼입니다.
         */
        RenderCore::TInstanceBuffer<Renderer::FMeshInstanceData> mMeshInstanceBuffer{};

        /**
         * @brief 래스터라이저 상태입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> mRasterizer{};

        /**
         * @brief 장면 전체를 와이어프레임으로 표시할 래스터라이저입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> mWireframeRasterizer{};

        /**
         * @brief 시저 영역만 지우는 깊이 클리어 드로의 양면·시저 래스터라이저입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> mScissorRasterizer{};

        /**
         * @brief 깊이 검사가 켜진 깊이 상태입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> mDepthEnabled{};

        /**
         * @brief GBuffer 기록 시 사용할 깊이·스텐실 상태입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> mGBufferDepth{};

        /**
         * @brief 깊이를 쓰지 않는 깊이 검사 상태입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> mDepthReadOnly{};

        /**
         * @brief 깊이 검사가 꺼진 상태입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> mDepthDisabled{};

        /**
         * @brief 깊이 비교 없이 항상 깊이를 기록하는 클리어 드로용 상태입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> mDepthAlways{};

        /**
         * @brief 프리미티브 종류별 GPU 메시입니다.
         */
        Core::TStaticArray<std::unique_ptr<Asset::UStaticMesh>, 3> mMeshes{};

        /**
         * @brief 업로드할 보조 선분 정점입니다.
         */
        Core::TArray<Renderer::FLineVertex> mLineVertices{};

        /**
         * @brief 가로 픽셀 수입니다.
         */
        Uint32 mWidth{};

        /**
         * @brief 세로 픽셀 수입니다.
         */
        Uint32 mHeight{};

        /**
         * @brief 프레임 렌더링 통계입니다.
         */
        RenderCore::FRenderStats mStats{};

        /**
         * @brief 패스별 GPU 실행 시간을 타임스탬프 쿼리로 재서 "gpu" 통계 그룹에 기록합니다.
         */
        std::unique_ptr<Renderer::FGpuProfiler> mGpuProfiler{};

        /**
         * @brief BeginUiRender에서 열어 PresentFrame에서 닫는 ImGui 구간의 번호입니다.
         */
        Index_t mUiGpuScope{InvalidIndex};

        /**
         * @brief 고정 에디터 메시의 로컬 정점에 월드 행렬과 뷰·투영 행렬을 적용하는 기즈모 정점 셰이더입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11VertexShader> mGizmoVertexShader{};

        /**
         * @brief 조명 계산 없이 요청의 RGBA 색상을 출력하는 기즈모 픽셀 셰이더입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11PixelShader> mGizmoPixelShader{};

        /**
         * @brief 뷰포트를 덮는 삼각형을 최대 깊이에 그려 시저 영역의 깊이를 지우는 정점 셰이더입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11VertexShader> mDepthClearVertexShader{};

        /**
         * @brief 캐시한 정적 캐스터 그림자 깊이를 아틀라스 블록에 텍셀 그대로 옮기는 전체 화면 삼각형 셰이더입니다.
         * @details D3D11은 깊이 리소스의 일부 영역 복사(CopySubresourceRegion)를 허용하지 않아 픽셀 셰이더가 SV_DEPTH로 씁니다.
         */
        Microsoft::WRL::ComPtr<ID3D11VertexShader> mDepthCopyVertexShader{};
        Microsoft::WRL::ComPtr<ID3D11PixelShader> mDepthCopyPixelShader{};

        /**
         * @brief 고정 에디터 메시의 로컬 위치를 읽는 입력 레이아웃입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11InputLayout> mOverlayLayout{};

        /**
         * @brief 에디터 메시 요청의 월드 행렬과 RGBA 색상을 전달하는 80바이트 상수 버퍼입니다.
         */
        RenderCore::TConstantBuffer<Renderer::FEditorMeshConstants> mEditorMeshBuffer{};

        /**
         * @brief 평면 핸들의 투명도를 표시하는 소스 알파 혼합 상태입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11BlendState> mOverlayBlend{};
        Microsoft::WRL::ComPtr<ID3D11BlendState> mAdditiveBlend{};

        /**
         * @brief 렌더러가 초기화 때 생성하고 종료 때 해제하는 enum별 불변 GPU 정점·인덱스 버퍼입니다.
         */
        Core::TStaticArray<std::unique_ptr<Asset::UStaticMesh>, static_cast<std::size_t>(Engine::EEditorMesh::Count)> mEditorMeshes{};
    };

}
