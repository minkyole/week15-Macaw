/**
 * @file IRendererModule.h
 * @brief 엔진과 에디터가 사용하는 렌더러의 수명 및 프레임 제출 인터페이스입니다.
 * @ingroup RenderCore
 */

#pragma once

#include "RenderCore/FShadowAtlasView.h"
#include "RenderCore/FShadowSettings.h"

#include "Core/ReflectionMacros.h"
#include "RenderCore/FRenderStats.h"
#include "RenderCore/Shader/FShaderDescription.h"

namespace Asset {
    struct FMeshData;
    class UTexture2D;
}

namespace Engine {
    class FSceneInterface;
    class FRenderTarget;
    struct FSceneViewFamily;
	struct FWidgetDrawList;

    enum class EPrimitiveType : Uint8;
}

struct FVector2;
struct FVector4;

namespace RenderCore {

    /**
     * @brief 엔진과 에디터가 사용하는 렌더러의 수명 및 프레임 제출 인터페이스입니다.
     * @ingroup RenderCore
     */
    class IRendererModule {
    public:

        /**
         * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
         */
        virtual ~IRendererModule();

    public:

        /**
         * @brief Direct3D 11 장치, 스왑 체인과 렌더 파이프라인을 준비합니다.
         * @param[in] WindowHandle 렌더링할 네이티브 Win32 창 핸들입니다.
         * @param[in] Width 창 클라이언트 영역의 가로 픽셀 수입니다.
         * @param[in] Height 창 클라이언트 영역의 세로 픽셀 수입니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        virtual bool Initialize(void* WindowHandle, Uint32 Width, Uint32 Height) = 0;

        virtual bool UsesForwardShading() const;

        /**
         * @brief 종속 객체를 역순으로 정리하고 여러 번 호출해도 안전한 종료 상태로 만듭니다.
         */
        virtual void Shutdown() = 0;

        /**
         * @brief 렌더러 장치를 참조하는 새로운 렌더 장면을 생성합니다.
         * @return 생성한 객체의 단독 소유권이며, 실패하면 nullptr입니다.
         */
        virtual std::unique_ptr<Engine::FSceneInterface> AllocateScene() = 0;

        /**
         * @brief CPU 메시를 종류별 GPU 정점·인덱스 버퍼에 업로드합니다.
         * @param[in] Type 기본 프리미티브 종류입니다.
         * @param[in] Mesh 업로드할 CPU 메시입니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        virtual bool UploadMesh(Engine::EPrimitiveType Type, const Asset::FMeshData& Mesh) = 0;

        /**
         * @brief 지정한 픽셀 크기의 오프스크린 렌더 타깃을 생성합니다.
         * @param[in] Width 렌더 타깃의 가로 픽셀 수입니다.
         * @param[in] Height 렌더 타깃의 세로 픽셀 수입니다.
         * @return 생성한 객체의 단독 소유권이며, 실패하면 nullptr입니다.
         */
        virtual std::unique_ptr<Engine::FRenderTarget> CreateRenderTarget(Uint32 Width, Uint32 Height) = 0;

        /**
         * @brief 렌더 타깃의 최종 컬러만 별도 GPU 텍스처로 복사합니다.
         * @param Target 복사하거나 그릴 렌더 타깃입니다.
         * @param Error 실패 원인을 기록할 출력 문자열입니다.
         * @return 호출자가 소유하는 캡처 텍스처이며 실패하면 nullptr이고 Error에 원인을 기록합니다.
         */
        virtual std::unique_ptr<Asset::UTexture2D> CaptureRenderTarget(const Engine::FRenderTarget& Target, Core::FString& Error) = 0;

        /**
         * @brief 원본 텍스처를 지정한 픽셀 영역에 맞춰 별도 RGBA8 GPU 이미지로 촬영합니다.
         * @param Texture 복사·표시할 텍스처입니다.
         * @param Width 출력 또는 UI 영역의 너비(픽셀)입니다.
         * @param Height 출력 또는 UI 영역의 높이(픽셀)입니다.
         * @param Region 출력 이미지의 X, Y, 너비, 높이(픽셀)입니다.
         * @param Error 실패 원인을 기록할 출력 문자열입니다.
         * @return 호출자가 소유하는 출력 텍스처이며 실패하면 nullptr이고 Error에 원인을 기록합니다.
         */
        virtual std::unique_ptr<Asset::UTexture2D> CaptureTexture(const Asset::UTexture2D& Texture, Uint32 Width, Uint32 Height, const FVector4& Region, Core::FString& Error, bool CheckerboardBackground = false) = 0;

        /**
         * @brief 기존 오프스크린 렌더 타깃을 새 픽셀 크기로 변경합니다.
         * @param[in,out] Target 크기를 바꿀 렌더 타깃입니다.
         * @param[in] Width 렌더 타깃의 가로 픽셀 수입니다.
         * @param[in] Height 렌더 타깃의 세로 픽셀 수입니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        virtual bool ResizeRenderTarget(Engine::FRenderTarget* Target, Uint32 Width, Uint32 Height) = 0;

        /**
         * @brief 백 버퍼 크기를 동기화하고 프레임 렌더링 통계를 초기화합니다.
         * @param[in] Width 창 클라이언트 영역의 가로 픽셀 수입니다.
         * @param[in] Height 창 클라이언트 영역의 세로 픽셀 수입니다.
         */
        virtual void BeginFrame(Uint32 Width, Uint32 Height) = 0;

        /**
         * @brief 지정한 장면 뷰를 타깃에 렌더링하고 에디터 보조 선분을 그립니다.
         * @param[in] Family 장면, 출력 타깃과 카메라를 묶은 렌더 요청입니다.
         */
        virtual void BeginRenderingViewFamily(const Engine::FSceneViewFamily& Family) = 0;

		// 씬 없이 뷰포트 렌더 타깃을 기본 배경색으로 초기화
		virtual void ClearViewportRenderTarget(Engine::FRenderTarget* Target) = 0;

		// 씬이나 카메라 없이 지정한 렌더 타깃에 뷰포트 UI를 출력
		virtual void RenderViewportUI(Engine::FRenderTarget* Target, const Engine::FWidgetDrawList& DrawList, const FVector2& ViewportSize) = 0;

        /**
         * @brief UI 렌더링에 사용할 백 버퍼와 뷰포트를 설정합니다.
         */
        virtual void BeginUiRender() = 0;

        /**
         * @brief 스왑 체인의 백 버퍼를 화면에 표시합니다.
         */
        virtual void Present() = 0;

        /**
         * @brief 비동기 프레젠테이션의 화면 찢김 허용 설정을 변경합니다.
         * @param[in] Allow 화면 찢김을 허용하려면 true입니다.
         * @return 요청을 수락하면 true이며 지원하지 않는 허용 요청은 false입니다.
         */
        virtual bool SetAllowTearing(bool Allow) = 0;

        /**
         * @brief 화면 찢김을 허용하도록 설정했는지 반환합니다.
         * @return 사용자 설정에서 화면 찢김을 허용하면 true입니다.
         */
        virtual bool IsTearingAllowed() const = 0;

        /**
         * @brief 현재 DXGI 환경이 화면 찢김 허용을 지원하는지 반환합니다.
         * @return DXGI의 프레젠테이션 기능 검사에 성공하면 true입니다.
         */
        virtual bool IsTearingSupported() const = 0;

        /**
         * @brief Direct3D 11 장치의 비소유 주소를 반환합니다.
         * @return 조회한 값의 비소유 주소이며, 해당 값이 없으면 nullptr입니다.
         */
        virtual void* GetNativeDevice() const = 0;

        /**
         * @brief Direct3D 11 즉시 컨텍스트의 비소유 주소를 반환합니다.
         * @return 조회한 값의 비소유 주소이며, 해당 값이 없으면 nullptr입니다.
         */
        virtual void* GetNativeContext() const = 0;

        /**
         * @brief 프레임 렌더링 통계를 반환합니다.
         * @return 프레임 렌더링 통계입니다.
         */
        virtual RenderCore::FRenderStats GetStats() const = 0;

        /**
         * @brief 현재 그림자 아틀라스의 검사 정보를 반환합니다.
         * @return 미리보기·깊이 뷰의 비소유 주소와 타일 정보 사본입니다.
         */
        virtual RenderCore::FShadowAtlasView GetShadowAtlasView() const;

        /**
         * @brief 콘솔에서 조절하는 그림자 렌더링 옵션을 반환합니다.
         * @return 현재 그림자 렌더링 옵션의 사본입니다.
         */
        virtual RenderCore::FShadowSettings GetShadowSettings() const;

        /**
         * @brief 콘솔에서 조절하는 그림자 렌더링 옵션을 변경합니다.
         * @param[in] Settings 다음 뷰부터 적용할 그림자 렌더링 옵션입니다.
         */
        virtual void SetShadowSettings(const RenderCore::FShadowSettings& Settings);

        /**
         * @brief 불투명 패스 앞에 깊이 프리패스를 그리는지 반환합니다.
         * @return 깊이 프리패스를 쓰면 true입니다.
         */
        virtual bool IsDepthPrepassEnabled() const;

        /**
         * @brief 불투명 패스 앞에 깊이 프리패스를 그릴지 정합니다.
         * @param[in] Enabled 다음 뷰부터 적용할 사용 여부입니다.
         */
        virtual void SetDepthPrepassEnabled(bool Enabled);

        /**
         * @brief 스켈레탈 메시를 GPU 스킨 캐시로 미리 변형하는지 반환합니다.
         * @return 스킨 캐시를 쓰면 true입니다.
         */
        virtual bool IsSkinCacheEnabled() const;

        /**
         * @brief 스켈레탈 메시를 GPU 스킨 캐시로 미리 변형할지 정합니다.
         * @param[in] Enabled 다음 뷰부터 적용할 사용 여부입니다.
         */
        virtual void SetSkinCacheEnabled(bool Enabled);

        /**
         * @brief 거리에 따라 단순화한 메시 LOD를 고르는지 반환합니다.
         * @return 메시 LOD를 쓰면 true입니다.
         */
        virtual bool IsMeshLodEnabled() const;

        /**
         * @brief 거리에 따라 단순화한 메시 LOD를 고를지 정합니다.
         * @param[in] Enabled 다음 뷰부터 적용할 사용 여부입니다.
         */
        virtual void SetMeshLodEnabled(bool Enabled);

        /**
         * @brief 앞 프레임 불투명 깊이로 만든 HZB로 가려진 프리미티브를 빼는지 반환합니다.
         * @return HZB 가림 컬링을 쓰면 true입니다.
         */
        virtual bool IsHzbOcclusionEnabled() const;

        /**
         * @brief 앞 프레임 불투명 깊이로 만든 HZB로 가려진 프리미티브를 뺄지 정합니다.
         * @param[in] Enabled 다음 뷰부터 적용할 사용 여부입니다.
         */
        virtual void SetHzbOcclusionEnabled(bool Enabled);

        /**
         * @brief 변경된 셰이더를 다시 컴파일하고 필요한 GPU 셰이더를 갱신합니다.
         * @return 요청한 처리를 완료하면 true, 실패하면 false입니다.
         */
        virtual bool ReloadChangedShaders() = 0;
        virtual bool ReloadAllShaders() = 0;
        virtual Core::TArray<RenderCore::FShaderDescription> GetShaderValidationTargets(const std::filesystem::path& Path) const = 0;

        /**
         * @brief 폰트 메트릭으로 텍스트의 로컬 평면 경계를 계산합니다.
         * @param[in] Text UTF-8 문자열입니다.
         * @param[out] Minimum 계산한 최소 경계 좌표입니다.
         * @param[out] Maximum 계산한 최대 경계 좌표입니다.
         * @return 조건을 만족하면 true입니다.
         */
        virtual bool GetTextBounds(const Core::FString& Text, FVector2& Minimum, FVector2& Maximum) const;
    };

}
