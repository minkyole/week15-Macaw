/**
 * @file Engine.h
 * @brief 현재 월드 컨텍스트와 렌더러 연결을 관리합니다.
 * @ingroup Engine
 */

#pragma once

#include "Core/Literals/QuantityTypes.h"

#include "CoreUObject/TObjectRef.h"

#include "Core/ReflectionMacros.h"
#include "CoreUObject/UObject.h"
#include "Engine/EWorldType.h"
#include "Engine/FWorldHandle.h"
#include "Engine/Subsystem/FSubsystemCollection.h"
#include "PhysicsRuntime/FClothingSystemRuntimeModuleNv.h"
#include "PhysicsRuntime/FPhysicsRuntime.h"
#include "Engine.generated.h"

namespace CoreUObject {
    class FObjectDuplicationContext;
}

namespace RenderCore {
    class IRendererModule;
}

namespace Engine {

    class AActor;

    class UWorld;
    class FProject;
    class FWorldContext;
    class UEngineSubsystem;

    /**
     * @brief 현재 월드 컨텍스트와 렌더러 연결 및 월드 교체를 관리합니다.
     * @ingroup Engine
     * @note GENERATED_BODY()가 실제 클래스 메타데이터의 비소유 주소를 반환하는 GetClass()를 선언합니다.
     */
    UCLASS(NoFactory)
    class UEngine : public CoreUObject::UObject {
        GENERATED_BODY()

    public:

        /**
         * @brief UEngine의 초기 상태와 전달받은 의존성을 구성합니다.
         */
        UEngine();

        /**
         * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
         */
        ~UEngine() override;

    public:

        /**
         * @brief 렌더러 없이 초기 편집 월드와 리플렉션 기반을 준비합니다.
         * @return 초기 월드 준비에 성공하면 true이며 이미 초기화되었거나 콜백 처리 중이면 false입니다.
         */
        bool Initialize();

        /**
         * @brief 렌더러를 연결하고 초기 월드 컨텍스트와 장면을 준비합니다.
         * @param[in,out] Renderer 뷰포트 및 엔진이 참조할 렌더러입니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        virtual bool Initialize(RenderCore::IRendererModule* Renderer);

        /**
         * @brief 종속 객체를 역순으로 정리하고 여러 번 호출해도 안전한 종료 상태로 만듭니다.
         */
        virtual void Shutdown();

        /**
         * @brief 등록된 월드의 핸들 스냅샷을 순회하여 실행을 갱신합니다.
         * @param[in] DeltaTime 진행할 초 단위 시간이며 유한한 0 이상의 값이어야 합니다.
         * @param[in] TickEditorWorlds 편집 및 편집 미리보기 월드의 Tick 전달을 허용할지 지정합니다.
         * @note 월드 상태와 객체별 설정으로 Tick을 제어하며 콜백에서 요청한 엔진 종료는 순회를 마친 뒤 처리합니다.
         */
        void Tick(Core::FTime DeltaTime, bool TickEditorWorlds = true);

        /**
         * @brief 지정한 용도의 월드 컨텍스트를 생성하여 엔진이 소유합니다.
         * @param[in] Type 새 월드의 편집 또는 실행 용도입니다.
         * @return 등록된 월드 핸들이며 생성할 수 없으면 무효 핸들입니다.
         */
        Engine::FWorldHandle CreateWorld(Engine::EWorldType Type);

        /**
         * @brief 외부에서 준비한 월드 컨텍스트의 소유권을 엔진에 등록합니다.
         * @param[in] Context 같은 엔진에 아직 등록되지 않은 새 컨텍스트입니다.
         * @return 등록한 월드 핸들이며 콜백 처리 중이거나 장면 할당에 실패하면 무효 핸들입니다.
         * @note 현재 월드 선택은 변경하지 않습니다.
         */
        Engine::FWorldHandle RegisterWorld(std::unique_ptr<Engine::FWorldContext> Context);

        /**
         * @brief 핸들을 검증하고 해당 월드의 실행과 소유 리소스를 종료합니다.
         * @param[in] Handle 제거할 월드의 슬롯과 세대입니다.
         * @return 월드를 제거하면 true입니다.
         * @note 갱신 또는 월드 콜백 처리 중에는 제거를 거부합니다. 현재 월드를 제거하면 현재 월드 선택도 해제합니다.
         */
        bool DestroyWorld(Engine::FWorldHandle Handle);

        /**
         * @brief 원본과 독립된 정지 상태의 월드를 복제하여 엔진에 등록합니다.
         * @param[in] Source 이 엔진이 소유한 원본 월드 핸들입니다.
         * @param[in] Type 복제 월드의 용도입니다.
         * @param[out] Error 실패 원인이며 성공하면 비워집니다.
         * @param[out] Duplication 선택적인 비소유 대응표이며 실패하면 비워집니다.
         * @return 새 월드 핸들이며 복제나 장면 할당이 실패하면 무효 핸들입니다.
         * @note 현재 월드 선택은 바꾸지 않습니다. 대응표는 원본과 복제본이 살아 있는 동안만 사용할 수 있습니다.
         */
        Engine::FWorldHandle DuplicateWorld(Engine::FWorldHandle Source, Engine::EWorldType Type, Core::FString& Error, CoreUObject::FObjectDuplicationContext* Duplication = nullptr);

        /**
         * @brief 슬롯과 세대를 검증하여 엔진 소유 월드를 조회합니다.
         * @param[in] Handle 조회할 월드 핸들입니다.
         * @return 살아 있는 월드의 비소유 주소이며 오래되었거나 다른 엔진의 핸들이면 nullptr입니다.
         */
        Engine::UWorld* GetWorld(Engine::FWorldHandle Handle) const;

        /**
         * @brief 현재 등록된 모든 월드의 핸들 스냅샷을 반환합니다.
         * @return 비어 있는 슬롯을 제외한 월드 핸들 목록입니다.
         */
        Core::TArray<Engine::FWorldHandle> GetWorldHandles() const;

        /**
         * @brief 월드 경계를 검증한 뒤 해당 월드에 액터 삭제를 요청합니다.
         * @param[in] Handle 삭제할 액터의 전역 객체 핸들입니다.
         * @return 액터 삭제 요청을 수락하면 true입니다.
         * @note 월드 콜백 중 실제 해제는 가장 바깥 전달 범위가 끝날 때까지 지연됩니다.
         */
        bool DestroyActor(CoreUObject::TObjectRef<Engine::AActor> Handle);

        /**
         * @brief 기존 편집 경로에서 사용하는 현재 월드 선택을 반환합니다.
         * @return 현재 월드 핸들이며 선택되지 않았다면 무효 핸들입니다.
         */
        Engine::FWorldHandle GetWorldHandle() const;

        /**
         * @brief 이 엔진이 소유한 월드를 현재 월드로 선택합니다.
         * @param[in] Handle 선택할 살아 있는 월드 핸들입니다.
         * @return 유효한 월드를 선택하면 true입니다.
         */
        bool SetCurrentWorld(Engine::FWorldHandle Handle);

        /**
         * @brief 현재 소속되거나 관리하는 월드의 비소유 주소를 반환합니다.
         * @return 조회한 값의 비소유 주소이며, 해당 값이 없으면 nullptr입니다.
         */
        Engine::UWorld* GetWorld() const;

        /**
         * @brief 현재 월드를 소유한 컨텍스트를 반환합니다.
         * @return 조회한 값의 비소유 주소이며, 해당 값이 없으면 nullptr입니다.
         */
        Engine::FWorldContext* GetWorldContext() const;

        /**
         * @brief 명시적인 핸들에 해당하는 월드 컨텍스트를 조회합니다.
         * @param[in] Handle 같은 엔진이 소유한 월드 핸들입니다.
         * @return 검증한 컨텍스트의 비소유 주소이며 만료되거나 다른 엔진의 핸들이면 nullptr입니다.
         */
        Engine::FWorldContext* GetWorldContext(Engine::FWorldHandle Handle) const;

        /**
         * @brief 연결된 렌더러의 비소유 주소를 반환합니다.
         * @return 조회한 값의 비소유 주소이며, 해당 값이 없으면 nullptr입니다.
         */
        RenderCore::IRendererModule* GetRenderer() const;

        /**
         * @brief 엔진이 소유한 PhysX 런타임을 반환합니다.
         * @return 엔진 수명 동안 유효한 런타임의 참조입니다.
         */
        PhysicsRuntime::FPhysicsRuntime& GetPhysicsRuntime();

        /**
         * @brief 엔진이 소유한 천 시스템 모듈을 반환합니다.
         * @return 엔진 수명 동안 유효한 천 시스템 모듈의 참조입니다.
         */
        PhysicsRuntime::FClothingSystemRuntimeModuleNv& GetClothingSystem();

        /**
         * @brief 새 월드 컨텍스트를 검증하고 장면을 연결한 뒤 현재 월드를 교체합니다.
         * @param[in] Context 새 현재 월드로 등록할 월드 컨텍스트입니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        bool ReplaceWorld(std::unique_ptr<Engine::FWorldContext> Context);

        /**
         * @brief 예약된 장면을 로드하고 안전한 시점에 기존 월드를 교체합니다.
         * @param Source 장면 전환 요청을 가진 원본 월드 핸들입니다.
         * @param Replacement 교체 후 월드 핸들을 받을 출력 값입니다.
         * @param Error 실패 원인을 기록할 출력 문자열입니다.
         * @return 전환 처리에 성공하면 true이며 새 핸들은 Replacement에 기록합니다.
         */
        bool ProcessSceneTransition(Engine::FWorldHandle Source, Engine::FWorldHandle& Replacement, Core::FString& Error, bool RequireActiveCamera = true);

        /**
         * @brief 백그라운드에서 다 읽어 둔 월드를 현재 월드 자리에 장착하고 시작합니다.
         * @details 게임 인스턴스와 세션 값은 그대로 유지합니다(시네마틱 씬에서 게임 맵으로 넘어갈 때 사용).
         * @param LoadedContext FSceneLoadJob::TakeContext로 받은 월드 컨텍스트입니다.
         * @param ScenePath 장착할 장면의 프로젝트 상대 경로입니다.
         * @param Error 실패 원인을 기록할 출력 문자열입니다.
         * @return 새 월드가 시작되면 true입니다.
         */
        bool AdoptPreloadedScene(std::unique_ptr<Engine::FWorldContext> LoadedContext, const Core::FString& ScenePath, Core::FString& Error);

        /**
         * @brief 월드 교체 시 증가하는 컨텍스트 세대를 반환합니다.
         * @return 월드 교체 시 증가하는 컨텍스트 세대입니다.
         */
        Uint64 GetWorldGeneration() const;

        /**
         * @brief 월드의 프레임 말 렌더 갱신을 모두 반영합니다.
         */
        void SynchronizeWorld();

        /**
         * @brief 엔진 갱신 또는 소유 월드의 콜백 처리가 진행 중인지 검사합니다.
         * @return 안전한 월드 제거 경계가 아니면 true입니다.
         */
        bool IsDispatching() const;

        /**
         * @brief 현재 월드에서 사용할 프로젝트와 에셋 관리자를 연결합니다.
         * @param[in] Project 엔진에 연결할 프로젝트의 비소유 주소입니다.
         */
        void SetProject(Engine::FProject* Project);

        /**
         * @brief 현재 연결된 프로젝트의 비소유 주소를 반환합니다.
         * @return 대상의 비소유 주소이며, 없거나 유효하지 않으면 nullptr입니다.
         */
        Engine::FProject* GetProject() const;

        /**
         * @brief 이 엔진이 소유하는 지정 타입의 서브시스템을 조회합니다.
         * @tparam T 조회할 구체 엔진 서브시스템 타입입니다.
         * @return 엔진이 소유하는 인스턴스의 비소유 주소입니다. 생성되지 않았으면 nullptr입니다.
         */
        template <typename T>
            requires std::derived_from<T, Engine::UEngineSubsystem>
        T* GetEngineSubsystem() const;

    private:

        /**
         * @brief 슬롯 범위와 세대가 일치하는 소유 컨텍스트를 찾습니다.
         * @param[in] Handle 검증할 월드 핸들입니다.
         * @return 컨텍스트의 비소유 주소이며 검증에 실패하면 nullptr입니다.
         */
        Engine::FWorldContext* FindContext(Engine::FWorldHandle Handle) const;

		// 컨텍스트 내부 월드를 지정한 장면으로 교체하고 이전 월드를 완전히 정리
		bool TransitionContextToScene(Engine::FWorldContext& Context, const Core::FString& ScenePath, const Core::FString& PlayerStartTag, bool RequireActiveCamera, bool RestorePaused, Core::FString& Error);

		// 점진적 로딩이 완료된 월드를 컨텍스트에 장착하고 실행 시작
		bool CompleteLoadedSceneContext(Engine::FWorldContext& Context, std::unique_ptr<Engine::FWorldContext> LoadedContext, const Core::FString& ScenePath, const Core::FString& PlayerStartTag, bool RequireActiveCamera, bool RestorePaused, Core::FString& Error);

		// 전환 실패 시 직전 씬을 다시 로드해 복구를 시도
		bool TryRestorePreviousScene(Engine::FWorldContext& Context, Engine::EWorldType WorldType, const Core::FString& PreviousScenePath);

        /**
         * @brief 필요한 렌더 장면을 준비하고 컨텍스트를 빈 슬롯에 인수합니다.
         * @param[in] Context 엔진이 단독 소유권을 넘겨받을 컨텍스트입니다.
         * @return 새 세대를 발급한 월드 핸들이며 검증이나 장면 준비 실패 시 무효 핸들입니다.
         */
        Engine::FWorldHandle AdoptWorld(std::unique_ptr<Engine::FWorldContext> Context);

    private:

        Engine::FSubsystemCollection mEngineSubsystems{}; ///< 엔진 범위 서비스 인스턴스와 초기화 상태를 보관합니다.

        /**
         * @brief 월드별 물리 장면이 공유하는 PhysX SDK 객체입니다.
         * @note 월드 컨텍스트를 모두 정리한 뒤 종료합니다.
         */
        PhysicsRuntime::FPhysicsRuntime mPhysicsRuntime{};

        /**
         * @brief 모든 천 시뮬레이션이 공유하는 NvCloth 팩토리입니다.
         * @note 월드 컨텍스트를 모두 정리한 뒤 종료합니다.
         */
        PhysicsRuntime::FClothingSystemRuntimeModuleNv mClothingSystem{};

        /**
         * @brief 월드를 각각 소유하는 컨텍스트 슬롯입니다.
         * @details 복수 컨텍스트를 슬롯별로 소유하며 현재 편집 대상은 mCurrentWorld 핸들로 선택합니다.
         */
        Core::TArray<std::unique_ptr<Engine::FWorldContext>> mWorldContexts{};

        /**
         * @brief 기존 편집 경로가 참조하는 현재 월드의 비소유 핸들입니다.
         */
        Engine::FWorldHandle mCurrentWorld{};

        /**
         * @brief 연결된 렌더러의 비소유 주소입니다.
         */
        RenderCore::IRendererModule* mRenderer{};

        /**
         * @brief 월드 교체 시 증가하는 컨텍스트 세대입니다.
         */
        Uint64 mWorldGeneration{};

		// 프레임당 한 번씩 증가하는 엔진 틱 카운터
		Uint64 mFrameStepCounter{};

        /**
         * @brief 초기화가 완료되어 월드를 생성할 수 있는지 나타냅니다.
         */
        bool mInitialized{};

        /**
         * @brief 월드와 에셋 접근에 사용할 프로젝트의 비소유 주소입니다.
         */
        Engine::FProject* mProject{};

        /**
         * @brief 갱신이나 복제 및 정리 도중 엔진 변경의 재진입을 막습니다.
         */
        bool mUpdating{};

        /**
         * @brief 안전한 갱신 경계에서 처리할 엔진 종료 요청입니다.
         */
        bool mShutdownRequested{};
    };

    template <typename T>
        requires std::derived_from<T, Engine::UEngineSubsystem>
    T* UEngine::GetEngineSubsystem() const {
        return mEngineSubsystems.Get<T>();
    }

}
