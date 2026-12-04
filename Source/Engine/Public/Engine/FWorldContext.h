/**
 * @file FWorldContext.h
 * @brief 하나의 월드와 엔진 식별자를 연결하는 수명 경계입니다.
 * @ingroup Engine
 */

#pragma once

#include "Core/ReflectionMacros.h"
#include "Core/Types.h"
#include "Engine/ELevelTransitionMode.h"
#include "Engine/ENetMode.h"
#include "Engine/EWorldType.h"
#include "Engine/FWorldHandle.h"
#include "Engine/FEditorCameraState.h"

namespace Engine {

	class FSceneLoadJob;
    class UGameInstance;
    class UWorld;
    class UEngine;

	// 레벨 전환 상태 머신의 현재 단계
	enum class ELevelTransitionPhase : Uint8 {
		Idle = 0,
		PendingLoadingScreen = 1,
		LoadingSceneAsync = 2
	};

	// 레벨 전환 요청에 필요한 전환 방식과 목적지 및 로딩창 설정
	struct FLevelTransitionRequest {
		Engine::ELevelTransitionMode mMode{Engine::ELevelTransitionMode::Direct};
		Core::FString mTargetScenePath{};
		Core::FString mTargetPlayerStartTag{};
		Core::FString mLoadingTitle{};
		Core::FString mLoadingSubtitle{};
		Core::FString mLoadingWidgetAssetPath{};
	};

	// 월드 컨텍스트가 전환 동안 유지하는 세션 진행 상태
	struct FLevelTransitionState {
		Engine::ELevelTransitionPhase mPhase{Engine::ELevelTransitionPhase::Idle};
		Core::FString mCurrentScenePath{};
		Core::FString mLastScenePath{};
		Engine::FLevelTransitionRequest mPendingRequest{};
		Uint32 mTransitionFramesRendered{};
		Uint64 mLastStepTick{};
		Core::FString mLoadingTitle{};
		Core::FString mLoadingSubtitle{};
		Core::FString mLoadingWidgetAssetPath{};
		bool mRestorePaused{};
	};

    /**
     * @brief 하나의 월드와 엔진 식별자를 연결하는 수명 경계입니다.
     * @ingroup Engine
     */
    class FWorldContext {
    public:
        /**
         * @brief FWorldContext의 초기 상태와 전달받은 의존성을 구성합니다.
         */
        /**
         * @brief 지정한 용도의 월드와 영속 레벨을 생성합니다.
         * @param[in] Type 소유 월드의 편집 또는 실행 용도입니다.
         */
        explicit FWorldContext(Engine::EWorldType Type = Engine::EWorldType::Editor);

        /**
         * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
         */
        ~FWorldContext();

    public:
        /**
         * @brief 현재 소속되거나 관리하는 월드의 비소유 주소를 반환합니다.
         * @return 조회한 값의 비소유 주소이며, 해당 값이 없으면 nullptr입니다.
         */
        Engine::UWorld* GetWorld() const;

		// 월드가 분리된 상태에서도 유지되는 컨텍스트의 월드 용도를 반환
		Engine::EWorldType GetWorldType() const;
		bool SetNetMode(Engine::ENetMode NetMode);

        /**
         * @brief 엔진에 등록된 컨텍스트의 월드 핸들을 반환합니다.
         * @return 엔진 등록 전에는 무효인 비소유 핸들입니다.
         */
        Engine::FWorldHandle GetHandle() const;

        /**
         * @brief 장면의 편집 카메라 상태를 반환합니다.
         * @return 수정 가능한 원근 카메라 상태입니다.
         */
        Engine::FEditorCameraState& GetEditorCamera();

        /**
         * @brief 장면의 편집 카메라 상태를 반환합니다.
         * @return 읽기 전용 원근 카메라 상태입니다.
         */
        const Engine::FEditorCameraState& GetEditorCamera() const;

		// 컨텍스트가 유지 중인 레벨 전환 상태 조회
		Engine::FLevelTransitionState& GetTransitionState();
		const Engine::FLevelTransitionState& GetTransitionState() const;

		// 전환 상태를 대기 상태로 초기화
		void ResetTransitionState();

		// 점진적 맵 로딩 작업 조회 및 제어
		Engine::FSceneLoadJob* GetSceneLoadJob() const;
		void SetSceneLoadJob(std::unique_ptr<Engine::FSceneLoadJob> Job);
		void CancelSceneLoadJob();
		bool IsLoadingScene() const;

		// 세션 동안 유지되는 게임 인스턴스 조회 및 생명주기 제어
		Engine::UGameInstance* GetGameInstance() const;
		Engine::UGameInstance* InitializeGameInstance();
		void ShutdownGameInstance();

    private:
        /**
         * @brief 엔진이 월드 컨텍스트의 수명과 내부 갱신을 관리하도록 허용합니다.
         */
        friend class UEngine;

        /**
         * @brief 엔진이 발급한 식별자를 컨텍스트와 월드에 함께 반영합니다.
         * @param[in] Handle 엔진 슬롯과 발급 세대를 결합한 핸들입니다.
         */
        void SetHandle(Engine::FWorldHandle Handle);

		// 컨텍스트 핸들을 유지한 채 내부 월드 소유권 교체
		std::unique_ptr<Engine::UWorld> SwapWorld(std::unique_ptr<Engine::UWorld> NextWorld);

		// 선해제 전환을 위해 현재 월드 소유권을 분리하고 새 월드를 장착
		std::unique_ptr<Engine::UWorld> DetachWorld();
		void AttachWorld(std::unique_ptr<Engine::UWorld> NextWorld);

    private:
        /**
         * @brief 컨텍스트가 소유한 월드입니다.
         */
        std::unique_ptr<Engine::UWorld> mWorld{};

		// 월드 분리 중에도 유지되는 컨텍스트 용도
		Engine::EWorldType mWorldType{Engine::EWorldType::Editor};
		Engine::ENetMode mNetMode{Engine::ENetMode::Standalone};

		// 컨텍스트 수명 동안 레벨 전환을 가로질러 유지되는 게임 인스턴스
		std::unique_ptr<Engine::UGameInstance> mGameInstance{};

        /**
         * @brief 컨텍스트와 소유 월드가 함께 사용하는 엔진 발급 식별자입니다.
         */
        Engine::FWorldHandle mHandle{};

        /**
         * @brief 장면 파일에 저장하는 원근 편집 카메라입니다.
         */
        Engine::FEditorCameraState mEditorCamera{};

		// 전환 전후로 유지되는 세션 전환 상태
		Engine::FLevelTransitionState mTransitionState{};

		// 프레임 분할 맵 로딩 작업 소유 포인터
		std::unique_ptr<Engine::FSceneLoadJob> mSceneLoadJob{};
    };

}
