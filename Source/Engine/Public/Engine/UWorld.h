/**
 * @file UWorld.h
 * @brief 영속 레벨, 렌더 장면과 프레임 말 컴포넌트 갱신을 관리합니다.
 * @ingroup Engine
 */

#pragma once

#include "Core/Literals/QuantityTypes.h"

#include "CoreUObject/TObjectRef.h"

#include "Core/ReflectionMacros.h"
#include "CoreUObject/FObjectReference.h"
#include "CoreUObject/UObject.h"
#include "Engine/EWorldType.h"
#include "Engine/ENetMode.h"
#include "Engine/EWorldPlayState.h"
#include "Engine/FWorldContext.h"
#include "Engine/FWorldHandle.h"
#include "Engine/Subsystem/FSubsystemCollection.h"
#include "Engine/Tick/FTickTaskManager.h"
#include "Engine/FWindField.h"
#include "Core/Math/FBox.h"

#include <concepts>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "UWorld.generated.h"

namespace Asset {
    class FAssetManager;
}

namespace PhysicsRuntime {
    class FClothingSystemRuntimeModuleNv;
    class FPhysicsRuntime;
    class FPhysicsScene;
}

struct FRay;
struct FVector;

namespace Core {
    class FInput;
}

namespace Engine {

    class ULevel;
    class AActor;
    class UWorldSubsystem;
    class UEngine;
	class FProject;
    class UGameInstance;
    class FWorldContext;
    class FLuaRuntime;
    class ULuaScriptComponent;
    struct FHitResult;
    class FSceneInterface;
    class AStaticMeshActor;
    class UCameraComponent;
    class UPrimitiveComponent;
    class UCapsuleComponent;
    class UPathFollowingComponent;
    class APlayerCameraManager;
    class AGameMode;
    class APlayerController;
    class AHUD;
	class UWorldSettings;
    struct FStaticLightmap;
    struct FWorldHit;

    enum class EPrimitiveType : Uint8;

    /**
     * @brief 영속 레벨, 렌더 장면과 프레임 말 컴포넌트 갱신을 관리합니다.
     * @ingroup Engine
     * @note GENERATED_BODY()가 실제 클래스 메타데이터의 비소유 주소를 반환하는 GetClass()를 선언합니다.
     */
    UCLASS(NoFactory)
    class UWorld final : public CoreUObject::UObject {
        GENERATED_BODY()

    public:

        /**
         * @brief 중첩 콜백 동안 객체 해제를 지연하는 월드 전달 범위입니다.
         * @note 가장 바깥 범위가 끝나면 지연된 종료와 액터 삭제를 처리합니다.
         */
        class FDispatchScope {
        public:

            /**
             * @brief 월드의 콜백 전달 깊이를 증가시킵니다.
             * @param[in] World 보호할 월드의 비소유 주소이며 nullptr이면 아무 작업도 하지 않습니다.
             */
            explicit FDispatchScope(Engine::UWorld* World);

            /**
             * @brief 전달 깊이를 감소시키고 안전한 경계에서 지연 작업을 처리합니다.
             */
            ~FDispatchScope();

            /**
             * @brief 전달 깊이가 중복 관리되지 않도록 범위 복사를 금지합니다.
             */
            FDispatchScope(const FDispatchScope&) = delete;

            /**
             * @brief 전달 깊이가 중복 관리되지 않도록 범위 복사 대입을 금지합니다.
             */
            FDispatchScope& operator=(const FDispatchScope&) = delete;

        private:

            /**
             * @brief 전달 깊이를 관리하는 월드의 비소유 주소입니다.
             */
            Engine::UWorld* mWorld{};
        };

    private:
        /**
         * @brief 광선 검사 후보 하나입니다. 월드 경계로 먼저 거르고, 통과한 것만 메시 삼각형을 검사합니다.
         */
        struct FRaycastEntry {
            FBox mBounds{};
            Engine::UPrimitiveComponent* mComponent{};
            Engine::AActor* mActor{};
            Uint32 mLeaf{std::numeric_limits<Uint32>::max()};
        };

        struct FRaycastNode {
            FBox mBounds{};
            Uint32 mParent{};
            Uint32 mFirst{};
            Uint32 mCount{};
        };

    public:

        /**
         * @brief UWorld의 초기 상태와 전달받은 의존성을 구성합니다.
         */
        UWorld();

        /**
         * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
         */
        ~UWorld() override;

    public:

        /**
         * @brief 이 월드를 엔진에 등록할 때 발급한 핸들을 반환합니다.
         * @return 엔진 등록 전에는 무효인 월드 핸들입니다.
         */
        Engine::FWorldHandle GetWorldHandle() const;

        /**
         * @brief 월드의 편집 또는 실행 용도를 반환합니다.
         * @return 컨텍스트 생성 시 지정한 월드 종류입니다.
         */
        Engine::EWorldType GetWorldType() const;
        Engine::ENetMode GetNetMode() const;

        /**
         * @brief 현재 게임 실행 생명주기 상태를 반환합니다.
         * @return 시작, 실행, 일시정지 또는 종료 상태입니다.
         */
        Engine::EWorldPlayState GetPlayState() const;

        /**
         * @brief 현재 월드의 다음 장면 전환을 예약합니다.
         * @param ScenePath 열도록 예약할 장면 파일 경로입니다.
         * @return 장면 전환 요청을 접수했으면 true입니다.
         */
        bool OpenScene(const Core::FString& ScenePath);

		// 목적지 씬과 시작 태그로 레벨 전환 예약
		bool RequestLevelTransition(const Core::FString& TargetScenePath, const Core::FString& TargetPlayerStartTag = {});

		// 전환 모드와 로딩창 옵션을 포함한 설정 구조체로 레벨 전환 예약
		bool RequestLevelTransitionWithConfig(const Engine::FLevelTransitionRequest& Request);

		// 현재 월드 컨텍스트가 소유한 게임 인스턴스 조회
		Engine::UGameInstance* GetGameInstance() const;

		// 지정한 액터를 태그에 맞는 PlayerStart 위치와 회전으로 이동
		bool TeleportActorToPlayerStart(Engine::AActor* Actor, const Core::FString& PlayerStartTag = {});

        /**
         * @brief 정지 상태의 Game 또는 PIE 월드에서 게임 생명주기를 시작합니다.
         * @return 시작 전달을 수행하면 true이며 잘못된 상태나 재진입은 false입니다.
         * @note 누적 시간과 Tick 횟수를 초기화합니다. 콜백에서 종료를 요청하면 전달 범위를 마칠 때 종료될 수 있습니다.
         */
        bool BeginPlay();

        /**
         * @brief 시작된 액터와 컴포넌트의 실행을 종료합니다.
         * @note 콜백 전달 중에는 종료를 예약하며 중복 호출해도 종료 콜백을 반복하지 않습니다.
         */
        void EndPlay();

        /**
         * @brief 월드 상태에 따라 일반 게임, 편집 또는 일시정지 Tick을 수행합니다.
         * @param[in] DeltaTime 진행할 초 단위 시간이며 유한한 0 이상의 값이어야 합니다.
         * @return 일반 또는 편집 프레임을 처리했거나 일시정지 Tick을 하나 이상 호출했으면 true입니다.
         * @details 편집과 일시정지 Tick은 게임 시간과 일반 프레임 횟수를 유지합니다.
         */
        bool Tick(Core::FTime DeltaTime);

        /**
         * @brief Playing과 Paused 사이의 상태를 전환합니다.
         * @param[in] Paused true이면 일시정지하고 false이면 재개합니다.
         * @return 실행 또는 일시정지 상태에서 요청을 수락하면 true입니다.
         */
        bool SetPaused(bool Paused);

        /**
         * @brief Paused 상태를 유지하면서 일반 게임 프레임을 한 번 수행합니다.
         * @param[in] DeltaTime 진행할 초 단위 시간이며 유한한 양수여야 합니다.
         * @return 일시정지 상태에서 한 번 갱신하면 true입니다.
         */
        bool Step(Core::FTime DeltaTime);

        /**
         * @brief 마지막 실행 시작 이후 누적 게임 시간을 반환합니다.
         * @return Tick과 Step이 실제 진행한 초 단위 시간입니다.
         */
        Core::FTime GetTime() const;
        float GetTimeSeconds() const;

        /**
         * @brief 마지막 실행 시작 이후 수행한 게임 갱신 횟수를 반환합니다.
         * @return 실제 처리한 Tick과 Step의 총횟수입니다.
         */
        Uint64 GetTickCount() const;

        /**
         * @brief 콜백 전달 또는 지연된 액터 정리를 처리 중인지 검사합니다.
         * @return 월드의 즉시 구조 변경을 제한해야 하는 동안 true입니다.
         */
        bool IsDispatching() const;

        /**
         * @brief 월드 소속을 검증하여 활성 카메라를 선택하거나 해제합니다.
         * @param[in] Camera 활성화할 이 월드 소속 카메라이며 nullptr이면 선택을 해제합니다.
         * @return 요청한 처리를 완료하면 true, 실패하면 false입니다.
         */
        bool SetActiveCamera(Engine::UCameraComponent* Camera);

        /**
         * @brief 월드에 등록된 활성 카메라를 핸들로 검증하여 조회합니다.
         * @return 대상의 비소유 주소이며, 없거나 유효하지 않으면 nullptr입니다.
         */
        Engine::UCameraComponent* GetActiveCamera() const;

        /**
         * @brief 월드 소속을 검증하여 입력 대상 액터를 선택하거나 해제합니다.
         * @param[in,out] Actor 조회하거나 변경할 액터이며 소유권을 이전하지 않습니다.
         * @return 요청한 처리를 완료하면 true, 실패하면 false입니다.
         */
        bool SetInputTarget(Engine::AActor* Actor);

        /**
         * @brief 월드의 뷰포트 입력을 받을 액터를 핸들로 검증하여 조회합니다.
         * @return 대상의 비소유 주소이며, 없거나 유효하지 않으면 nullptr입니다.
         */
        Engine::AActor* GetInputTarget() const;

        /**
         * @brief 뷰포트 입력을 받아 프레임 시간에 따라 액터의 동작을 갱신합니다.
         * @param[in] Input 현재 프레임의 키보드·마우스 입력 상태입니다.
         * @param[in] DeltaTime 이전 갱신 이후의 경과 시간이며 초 단위입니다.
         * @return 요청한 처리를 완료하면 true, 실패하면 false입니다.
         */
        bool Input(const Core::FInput& Input, float DeltaTime);

        /**
         * @brief 실행 중인 월드의 카메라 관리자를 반환합니다.
         * @return 카메라 관리자의 비소유 주소이며, 실행 중이 아니면 nullptr입니다.
         * @note Game·PIE 월드의 BeginPlay에서 만들고 EndPlay에서 해제합니다.
         */
        Engine::APlayerCameraManager* GetPlayerCameraManager() const;

		// 현재 월드의 게임 모드, 플레이어 컨트롤러, HUD 조회
		Engine::AGameMode* GetAuthGameMode() const;
		Engine::APlayerController* GetFirstPlayerController() const;
		bool SetClientPlayerController(Engine::APlayerController* Controller);
		Engine::AHUD* GetHUD() const;
        /** @brief Lua 기반 로컬 씬에서 UI를 표시할 HUD가 없으면 생성합니다. */
        Engine::AHUD* EnsureHUD();

        bool HasLuaNetworkGame() const;
        std::optional<Core::FString> CallLuaNetworkGame(const char* Event, Engine::AActor& Pawn, Uint64 PlayerId, std::string_view Action, const FVector& Direction);
        bool StartLuaNetworkClient(std::span<const std::string_view> Scripts);
        bool TickLuaNetworkClient(const Core::FInput& Input, float DeltaTime, std::string_view Snapshot, std::span<const std::pair<Uint64, Engine::AActor*>> Pawns, Core::TArray<Core::FString>& Actions);

		// 현재 월드의 설정 객체와 유효 중력 가속도 조회
		Engine::UWorldSettings* GetWorldSettings() const;
		float GetGravityZ() const;

        /**
         * @brief 아직 레벨이 없는 월드에 영속 레벨의 소유권을 연결합니다.
         * @param[in] Level 소유권을 넘겨받을 영속 레벨입니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        bool SetPersistentLevel(std::unique_ptr<Engine::ULevel> Level);

        /**
         * @brief 월드가 소유한 영속 레벨을 반환합니다.
         * @return 조회한 값의 비소유 주소이며, 해당 값이 없으면 nullptr입니다.
         */
        Engine::ULevel* GetPersistentLevel() const;

		// 실행 중인 월드에 스트리밍 레벨을 추가하고 액터와 컴포넌트를 활성화
		bool AddStreamingLevel(std::unique_ptr<Engine::ULevel> Level);

		// 월드에 등록된 스트리밍 레벨을 안전하게 비활성화하고 제거
		bool RemoveStreamingLevel(Engine::ULevel* Level);

		// 현재 월드에 등록된 모든 스트리밍 레벨 목록을 반환
		const Core::TArray<std::unique_ptr<Engine::ULevel>>& GetStreamingLevels() const;

		// 영속 레벨과 모든 스트리밍 레벨을 포함한 활성 레벨 목록을 반환
		Core::TArray<Engine::ULevel*> GetActiveLevels() const;

		// 영속 레벨과 모든 스트리밍 레벨에서 GUID와 일치하는 객체를 검색
		CoreUObject::UObject* FindObjectByGuid(const Core::FGuid& Guid) const;

		// 월드 내 모든 활성 레벨의 액터와 컴포넌트를 GUID 맵에 수집
		void CollectWorldGuidMap(CoreUObject::FObjectGuidMap& OutObjects) const;

        /**
         * @brief 객체의 실제 소유 관계가 이 월드에 속하는지 검사합니다.
         * @param[in] Object 소속을 확인할 객체의 비소유 주소입니다.
         * @return 이 월드, 영속 레벨 또는 살아 있는 소유 액터와 컴포넌트이면 true입니다.
         */
        bool ContainsObject(const CoreUObject::UObject* Object) const;

        /**
         * @brief 월드에 렌더 장면을 연결하고 기존 프리미티브를 동기화합니다.
         * @param[in] Scene 연결하거나 렌더링할 장면입니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        bool AttachScene(std::unique_ptr<Engine::FSceneInterface> Scene);

        /**
         * @brief 연결된 렌더 장면을 반환합니다.
         * @return 조회한 값의 비소유 주소이며, 해당 값이 없으면 nullptr입니다.
         */
        Engine::FSceneInterface* GetScene() const;
        const std::shared_ptr<const Engine::FStaticLightmap>& GetStaticLightmap() const;
        void SetStaticLightmap(std::shared_ptr<const Engine::FStaticLightmap> Lightmap);

        /**
         * @brief 월드의 에셋 로드에 사용할 관리자의 비소유 주소를 설정합니다.
         * @param[in] Assets 월드가 사용할 에셋 관리자의 비소유 주소입니다.
         */
        void SetAssets(Asset::FAssetManager* Assets);

        /**
         * @brief 프로젝트의 에셋 관리자를 비소유 주소로 반환합니다.
         * @return 대상의 비소유 주소이며, 없거나 유효하지 않으면 nullptr입니다.
         */
        Asset::FAssetManager* GetAssets() const;

		// 현재 월드가 속한 프로젝트 비소유 참조 설정 및 조회
		void SetProject(Engine::FProject* Project);
		Engine::FProject* GetProject() const;

        /**
         * @brief 물리 장면 생성에 사용할 PhysX 런타임의 비소유 주소를 설정합니다.
         * @param[in] Runtime 월드보다 오래 유지되는 런타임의 비소유 주소이며, nullptr이면 물리를 사용하지 않습니다.
         * @note 런타임을 바꾸면 기존 물리 장면을 먼저 해제합니다.
         */
        void SetPhysicsRuntime(PhysicsRuntime::FPhysicsRuntime* Runtime);

        /**
         * @brief 물리 장면 생성에 사용할 PhysX 런타임을 반환합니다.
         * @return 대상의 비소유 주소이며, 설정되지 않았으면 nullptr입니다.
         */
        PhysicsRuntime::FPhysicsRuntime* GetPhysicsRuntime() const;

        /**
         * @brief 컴포넌트가 천 시뮬레이션을 만들 때 쓸 천 시스템 모듈의 비소유 주소를 설정합니다.
         * @param[in] ClothingSystem 월드보다 오래 유지되는 모듈의 비소유 주소이며, nullptr이면 천을 시뮬레이션하지 않습니다.
         */
        void SetClothingSystem(PhysicsRuntime::FClothingSystemRuntimeModuleNv* ClothingSystem);

        /**
         * @brief 컴포넌트가 천 시뮬레이션을 만들 때 쓸 천 시스템 모듈을 반환합니다.
         * @return 대상의 비소유 주소이며, 설정되지 않았으면 nullptr입니다.
         */
        PhysicsRuntime::FClothingSystemRuntimeModuleNv* GetClothingSystem() const;

        /**
         * @brief 월드가 소유한 물리 장면을 반환합니다.
         * @return 조회한 값의 비소유 주소이며, 장면이 없으면 nullptr입니다.
         */
        PhysicsRuntime::FPhysicsScene* GetPhysicsScene() const;

        /**
         * @brief 월드의 바람장을 반환합니다. 바람 원천 컴포넌트가 등록하고, 천과 머리카락이 위치별 바람을 질의합니다.
         * @return 월드가 소유한 바람장의 참조이며 월드의 수명 동안 유효합니다.
         */
        Engine::FWindField& GetWindField();

        /**
         * @brief 월드의 바람장을 반환합니다.
         * @return 월드가 소유한 바람장의 상수 참조입니다.
         */
        const Engine::FWindField& GetWindField() const;

        /**
         * @brief 설정된 런타임으로 물리 장면을 만들고 이미 등록된 컴포넌트의 물리 상태를 만듭니다.
         * @return 이미 장면이 있거나 생성에 성공하면 true, 런타임이 없거나 생성에 실패하면 false입니다.
         * @note Game·PIE 월드는 BeginPlay에서 호출합니다. BeginPlay를 거치지 않는 미리보기 월드도 직접 호출할 수 있습니다.
         */
        bool CreatePhysicsScene();

        /**
         * @brief 컴포넌트의 물리 상태를 먼저 해제한 뒤 물리 장면을 해제합니다.
         * @note Game·PIE 월드는 EndPlay와 Shutdown에서 호출하며, 장면이 없으면 아무 작업도 하지 않습니다.
         */
        void DestroyPhysicsScene();

        /**
         * @brief 프레임 시간을 고정 스텝으로 나누어 물리 장면을 진행합니다.
         * @param[in] DeltaTime 이번 프레임에 경과한 시간(초)입니다.
         * @note 한 프레임의 스텝 수를 제한하며, 제한을 넘는 시간은 버려 느린 프레임이 누적되지 않게 합니다.
         *       스텝마다 움직인 바디의 자세를 컴포넌트에 반영하고 새 접촉을 충돌 이벤트로 전달합니다.
         */
        void StepPhysics(Core::FTime DeltaTime);

        /**
         * @brief 지정한 액터 클래스의 기본 컴포넌트를 생성하고 영속 레벨에 추가합니다.
         * @param[in] Class 팩터리를 제공하는 AActor 파생 클래스 메타데이터입니다.
         * @return 생성 후 살아 있는 액터의 비소유 주소이며 실패하거나 시작 콜백에서 삭제되면 nullptr입니다.
         * @note 실행 중 추가된 액터는 즉시 시작되며 이미 진행 중인 Tick 스냅샷에는 포함되지 않습니다.
         */
        Engine::AActor* SpawnActor(const CoreUObject::UClass* Class);

		// 지정한 레벨에 액터 클래스 인스턴스를 생성해 추가
		Engine::AActor* SpawnActorInLevel(const CoreUObject::UClass* Class, Engine::ULevel* TargetLevel);

        /**
         * @brief 지정한 기본 메시 종류의 액터를 생성하여 영속 레벨에 추가합니다.
         * @param[in] Type 기본 프리미티브 종류입니다.
         * @return 조회한 값의 비소유 주소이며, 해당 값이 없으면 nullptr입니다.
         */
        Engine::AStaticMeshActor* SpawnPrimitive(Engine::EPrimitiveType Type);

        /**
         * @brief 핸들에 해당하는 액터의 컴포넌트를 등록 해제하고 액터를 제거합니다.
         * @param[in] Handle 제거할 액터의 핸들입니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         */
        bool DestroyActor(CoreUObject::TObjectRef<Engine::AActor> Handle);

        /**
         * @brief 컴포넌트 핸들을 프레임 말 렌더 갱신 큐에 추가합니다.
         * @param[in] Handle 렌더 갱신을 예약할 프리미티브 컴포넌트의 핸들입니다.
         */
        void EnqueueRenderUpdate(CoreUObject::TObjectRef<Engine::UPrimitiveComponent> Handle);

        /**
         * @brief 큐에 쌓인 컴포넌트 핸들을 해석하여 지연된 렌더 갱신을 반영합니다.
         */
        void SendAllEndOfFrameUpdates();

        /**
         * @brief 월드 프리미티브의 메시를 검사하여 광선에 가장 가까운 충돌을 찾습니다.
         * @details 스켈레탈 메시는 현재 애니메이션·랙돌 포즈에 놓인 물리 에셋 바디로(물리 에셋이 없으면 현재 포즈 표면으로) 검사하고, 형상이 없는 캡슐·박스·화살표 같은 셰이프 컴포넌트는 검사하지 않습니다.
         * @param[in] Ray 교차를 검사하거나 역투영 결과를 기록할 광선입니다.
         * @param[in,out] Hit 교차 성공 시 충돌 위치와 거리를 기록합니다.
         * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
         * @note 입력 방향을 내부에서 정규화합니다. 원점이 유한하지 않거나 방향을 정규화할 수 없으면 실패합니다.
         * @param[in] Ignored 광선 충돌에서 제외할 액터이며 nullptr이면 제외하지 않습니다.
         */
        bool Raycast(const FRay& Ray, Engine::FWorldHit& Hit, const Engine::AActor* Ignored = nullptr, float MaxDistance = std::numeric_limits<float>::infinity()) const;

        /**
         * @brief 광선과 처음 만나는 메시를 찾아 값으로 반환합니다.
         * @param[in] Origin 광선 시작점입니다.
         * @param[in] Direction 광선 방향이며 정규화하지 않아도 됩니다.
         * @param[in] Ignored 건너뛸 액터이며 nullptr이면 모두 검사합니다.
         * @return 찾은 결과이며, 맞은 것이 없으면 액터 핸들이 유효하지 않습니다.
         */
        Engine::FWorldHit Raycast(const FVector& Origin, const FVector& Direction, const Engine::AActor* Ignored, float MaxDistance = std::numeric_limits<float>::infinity()) const;

        /**
         * @brief 레벨·액터·컴포넌트 구성이나 프리미티브 메시가 바뀌어 모든 월드의 광선 검사 경계 캐시를 다시 모아야 함을 알립니다.
         * @note 겹침 이벤트 후보 목록도 같은 리비전으로 다시 모으므로, 겹침 이벤트 설정이 바뀔 때도 호출합니다.
         */
        static void MarkRaycastStructureChanged();

        /**
         * @brief 이름으로 살아 있는 액터를 찾습니다.
         * @param[in] Name 아웃라이너에 보이는 액터 이름입니다.
         * @return 찾은 액터의 비소유 주소이며, 없으면 nullptr입니다.
         */
        Engine::AActor* FindActor(const Core::FString& Name) const;

        /**
         * @brief 시작할 때 메시 충돌 데이터를 다 읽을 때까지 Tick을 멈추지 않게 합니다(충돌이 필요 없는 시네마틱 씬용).
         * @details BeginPlay 중에 부르면 이번 시작부터 적용됩니다.
         */
        void SkipStartupCollisionWait();

        /**
         * @brief 이 월드가 소유하는 지정 타입의 서브시스템을 조회합니다.
         * @tparam T 조회할 구체 월드 서브시스템 타입입니다.
         * @return 월드가 소유하는 인스턴스의 비소유 주소입니다. 생성되지 않았으면 nullptr입니다.
         */
        template <typename T>
            requires std::derived_from<T, Engine::UWorldSubsystem>
        T* GetSubsystem() const;

        /**
         * @brief 종속 객체를 역순으로 정리하고 여러 번 호출해도 안전한 종료 상태로 만듭니다.
         */
        void Shutdown();

    private:

        /**
         * @brief 내부 상태를 구성·직렬화하는 UEngine에 접근을 허용합니다.
         */
        friend class UEngine;

        /**
         * @brief 컨텍스트가 소유 월드의 종류와 엔진 식별자를 설정하도록 허용합니다.
         */
        friend class FWorldContext;
        friend class ULuaScriptComponent;

        /** @brief Tick 실행 중 월드 종료 요청을 검사할 수 있게 합니다. */
        friend class FTickTaskManager;

        /**
         * @brief 복제기가 원본과 복제본의 전달 범위를 보호하도록 허용합니다.
         */
        friend class FWorldCloner;

        /**
         * @brief 액터가 월드의 전달 범위와 실행 가능 상태를 검사하도록 허용합니다.
         */
        friend class AActor;

        /**
         * @brief 컴포넌트가 등록과 실행 콜백의 안전한 전달 범위를 사용하도록 허용합니다.
         */
        friend class UActorComponent;

        /**
         * @brief 프리미티브가 렌더 상태 등록과 해제를 전달 범위로 보호하도록 허용합니다.
         */
        friend class UPrimitiveComponent;
        friend class UCapsuleComponent;
        friend class UPathFollowingComponent;

        /**
         * @brief 레벨이 액터 추가와 제거를 월드 생명주기에 연결하도록 허용합니다.
         */
        friend class ULevel;

        void RegisterCapsule(Engine::UCapsuleComponent& Capsule);
        void UnregisterCapsule(Engine::UCapsuleComponent& Capsule);
        std::span<Engine::UCapsuleComponent* const> GetRegisteredCapsules() const;

        void InitializePlayerCameraManager();

        void BuildRaycastNode(Uint32 NodeIndex, Uint32 Parent, Uint32 First, Uint32 Count) const;
        void RefitRaycastLeaf(Uint32 NodeIndex) const;
        void CollectRaycastCandidates(const FRayBoxIntersection& Intersection, float Distance) const;

        /**
         * @brief 전달 깊이를 줄이고 안전한 경계에서 지연 작업을 처리합니다.
         */
        void FinishDispatch();

        /**
         * @brief 영속 레벨의 모든 액터 컴포넌트에 물리 상태 생성 또는 해제를 요청합니다.
         * @param[in] Create 만들면 true, 해제하면 false입니다.
         */
        void UpdateComponentPhysicsStates(bool Create);

        /**
         * @brief 마지막 물리 스텝에서 움직인 바디를 컴포넌트에 반영하고 새 접촉을 충돌 이벤트로 전달합니다.
         * @note 이벤트 처리 중 바디가 다시 만들어질 수 있으므로 PhysX 주소를 먼저 컴포넌트 핸들로 바꾼 뒤 전달합니다.
         */
        void DispatchPhysicsResults();

        /**
         * @brief 겹침 이벤트를 켠 컴포넌트의 바디 겹침을 장면 쿼리로 갱신하고 시작과 끝 이벤트를 전달합니다.
         * @note 두 컴포넌트가 모두 겹침 이벤트를 켜고 서로 다른 액터에 속할 때만 이벤트를 보냅니다.
         */
        void UpdateOverlaps();

		// 시작 시점에 이미 겹친 쌍을 이벤트 없이 초기 상태로 기록
		void SyncInitialOverlaps();

        /**
         * @brief 겹침 이벤트를 켠 프리미티브를 레벨·액터·컴포넌트 순서로 반환하며, 구성 리비전이 바뀌었을 때만 다시 모읍니다.
         * @return 다음 구성 변경 전까지 유효한 후보 목록입니다.
         */
        const Core::TArray<Engine::UPrimitiveComponent*>& GetOverlapCandidates();

		// 전달받은 시작 태그에 해당하는 PlayerStart로 플레이어 배치
		void ApplyIncomingPlayerStart();

        /**
         * @brief 가장 바깥 전달 범위 이후 종료 요청과 액터 삭제 및 월드 종료를 처리합니다.
         */
        void FlushPendingActors();

		// 스트리밍 레벨 하나를 즉시 비활성화하고 소유권을 해제
		bool RemoveStreamingLevelImmediate(Engine::ULevel* Level);

        /**
         * @brief 월드 상태에 맞추어 새 액터의 시작 콜백을 전달합니다.
         * @param[in,out] Actor 영속 레벨에 추가된 액터입니다.
         */
        void NotifyActorAdded(Engine::AActor* Actor);

        /**
         * @brief 월드가 새 액터나 컴포넌트 등록을 수락할 수 있는지 검사합니다.
         * @return 종료 중이 아니고 종료 요청도 없다면 true입니다.
         */
        bool CanAddActor() const;

        /**
         * @brief 월드가 액터 시작 콜백을 전달할 수 있는지 검사합니다.
         * @return 시작, 실행 또는 일시정지 중이며 종료 요청이 없다면 true입니다.
         */
        bool CanBeginActor() const;

        /**
         * @brief 시간과 실행 상태를 검증하고 일반 그룹 또는 일시정지 Tick을 실행합니다.
         * @param[in] DeltaTime 진행할 유한한 0 이상의 초 단위 시간입니다.
         * @param[in] EditorTick 객체별 편집 Tick 설정을 검사하고 게임 시간은 유지할지 지정합니다.
         * @param[in] PauseTick 일시정지 전용 Tick 목록을 실행할지 지정합니다.
         * @return 일반 또는 편집 프레임을 처리했거나 일시정지 Tick을 하나 이상 호출했으면 true입니다.
         */
        bool TickActors(Core::FTime DeltaTime, bool EditorTick, bool PauseTick);
        bool HasPendingStartupCollisionAssets() const;

        /**
         * @brief 컨테이너 변경에 영향받지 않는 액터 핸들 스냅샷을 만듭니다.
         * @return 영속 레벨에 속한 액터의 전역 핸들 목록입니다.
         */
        Core::TArray<CoreUObject::TObjectRef<Engine::AActor>> GetActorRefs() const;

        /**
         * @brief 전역 핸들을 해석하고 이 월드의 액터인지 확인합니다.
         * @param[in] Handle 전역 레지스트리에서 조회할 객체 핸들입니다.
         * @return 소속이 일치하는 액터의 비소유 주소이며 없으면 nullptr입니다.
         */
        Engine::AActor* ResolveActor(CoreUObject::TObjectRef<Engine::AActor> Handle) const;

    private:

        /**
         * @brief 안전한 월드 교체 시점에 열도록 예약한 장면 경로입니다.
         */
        Core::FString mPendingScenePath{};

		// 전환 요청 구조체와 예약 여부 상태
		Engine::FLevelTransitionRequest mPendingTransitionRequest{};
		bool mHasPendingTransitionRequest{};
		Core::FString mIncomingPlayerStartTag{};

        /**
         * @brief 활성 카메라 컴포넌트의 비소유 객체 핸들입니다.
         */
        CoreUObject::TObjectRef<Engine::UCameraComponent> mActiveCamera{};

        /**
         * @brief 실행 중에만 영속 레벨에 존재하는 카메라 관리자 액터의 핸들입니다.
         */
        CoreUObject::TObjectRef<Engine::APlayerCameraManager> mPlayerCameraManager{};

		// 실행 중인 월드의 게임 모드, 플레이어 컨트롤러, HUD 참조
		CoreUObject::TObjectRef<Engine::AGameMode> mGameMode{};
		CoreUObject::TObjectRef<Engine::APlayerController> mPlayerController{};
		CoreUObject::TObjectRef<Engine::AHUD> mHUD{};

        /**
         * @brief 프로젝트 에셋을 조회할 관리자의 비소유 주소입니다.
         */
        Asset::FAssetManager* mAssets{};

		// 현재 월드가 속한 프로젝트의 비소유 포인터
		Engine::FProject* mProject{};

		// 컨텍스트가 소유한 게임 인스턴스의 비소유 포인터
		Engine::UGameInstance* mGameInstance{};

        /**
         * @brief 뷰포트 입력을 전달할 액터의 비소유 객체 핸들입니다.
         */
        CoreUObject::TObjectRef<Engine::AActor> mInputTarget{};

        /**
         * @brief 엔진이 발급한 이 월드의 비소유 식별자입니다.
         */
        Engine::FWorldHandle mWorldHandle{};

        /**
         * @brief 컨텍스트 생성 시 지정하는 월드의 용도입니다.
         */
        Engine::EWorldType mWorldType{Engine::EWorldType::Editor};
        Engine::ENetMode mNetMode{Engine::ENetMode::Standalone};

        /**
         * @brief 월드가 관리하는 현재 게임 실행 상태입니다.
         */
        Engine::EWorldPlayState mPlayState{Engine::EWorldPlayState::Stopped};
        bool mWaitingForStartupCollision{};
        bool mSkipStartupCollisionWait{};

        std::unique_ptr<Engine::FLuaRuntime> mLuaRuntime{};

        Core::TArray<Engine::UCapsuleComponent*> mRegisteredCapsules{};

        /**
         * @brief 월드가 소유한 영속 레벨입니다.
         */
        std::unique_ptr<Engine::ULevel> mPersistentLevel{};

		// 런타임에 동적으로 추가되고 제거되는 스트리밍 레벨 목록
		Core::TArray<std::unique_ptr<Engine::ULevel>> mStreamingLevels{};

		// 콜백 전달 중 제거 요청된 스트리밍 레벨 지연 큐
		Core::TArray<Engine::ULevel*> mPendingRemoveLevels{};
		mutable std::unique_ptr<Engine::UWorldSettings> mWorldSettings{};
        std::shared_ptr<const Engine::FStaticLightmap> mStaticLightmap{};
        Engine::FSubsystemCollection mSubsystems{}; ///< 월드의 생명 주기에 따라 생성하고 종료하는 서비스 컬렉션입니다.

        /** @brief 영속 레벨을 갱신할 때 사용할 일반 및 일시정지 프레임의 실행 큐를 관리합니다. */
        Engine::FTickTaskManager mTickTaskManager{};

        /**
         * @brief 월드가 소유한 렌더 장면입니다.
         */
        std::unique_ptr<Engine::FSceneInterface> mScene{};

        /**
         * @brief 물리 장면 생성에 빌려 쓰는 PhysX 런타임입니다.
         * @note 엔진이 월드 컨텍스트를 모두 정리한 뒤 런타임을 종료하므로 월드 수명 동안 유효합니다.
         */
        PhysicsRuntime::FPhysicsRuntime* mPhysicsRuntime{};

        /**
         * @brief 천 시뮬레이션을 만들 때 빌려 쓰는 천 시스템 모듈입니다.
         * @note 엔진이 월드 컨텍스트를 모두 정리한 뒤 모듈을 종료하므로 월드 수명 동안 유효합니다.
         */
        PhysicsRuntime::FClothingSystemRuntimeModuleNv* mClothingSystem{};

        /**
         * @brief 월드가 소유한 물리 장면입니다.
         */
        std::unique_ptr<PhysicsRuntime::FPhysicsScene> mPhysicsScene{};

        /**
         * @brief 월드의 바람 원천을 모아 위치별 바람 속도를 계산하는 바람장입니다.
         */
        Engine::FWindField mWindField{};

        /**
         * @brief 아직 고정 스텝으로 진행하지 않은 물리 시간(초)입니다.
         */
        Core::FTime mPhysicsTimeAccumulator{};

        /**
         * @brief 프레임 말 갱신을 기다리는 컴포넌트 핸들입니다.
         */
        Core::TArray<CoreUObject::TObjectRef<Engine::UPrimitiveComponent>> mDirtyComponents{};

        static constexpr Uint32 InvalidRaycastNode{std::numeric_limits<Uint32>::max()};
        mutable Core::TArray<FRaycastNode> mRaycastNodes{};
        mutable Core::TArray<Uint32> mRaycastNodeEntries{};
        mutable Core::TArray<Uint32> mRaycastDynamicEntries{};
        mutable Core::TArray<Uint32> mRaycastCandidates{};

        /**
         * @brief 활성 레벨의 프리미티브 컴포넌트를 장면 순회 순서대로 담은 광선 검사 후보입니다.
         */
        mutable Core::TArray<FRaycastEntry> mRaycastEntries{};

        /**
         * @brief 스태틱 메시·지형이 아니어서 검사마다 경계를 다시 계산하는 후보 위치입니다. 스켈레탈 메시는 포즈로 형상이 바뀝니다.
         */
        mutable Core::TArray<Index_t> mRaycastRefreshedEntries{};

        /**
         * @brief 마지막 광선 검사 뒤 변환이 바뀐 프리미티브이며, 다음 검사 전에 경계만 다시 계산합니다.
         */
        mutable Core::TArray<Engine::UPrimitiveComponent*> mRaycastMoved{};

        /**
         * @brief mRaycastEntries를 모을 때의 구성 리비전이며, 0이면 아직 모으지 않았습니다.
         */
        mutable Uint64 mRaycastBuiltRevision{};
        mutable Uint64 mRaycastMeshRevision{};

        /**
         * @brief 활성 레벨에서 겹침 이벤트를 켠 프리미티브이며, 장면 전체를 매 프레임 순회하지 않으려고 캐시합니다.
         */
        Core::TArray<Engine::UPrimitiveComponent*> mOverlapCandidates{};

        /**
         * @brief mOverlapCandidates를 모을 때의 구성 리비전이며, 0이면 아직 모으지 않았습니다.
         */
        Uint64 mOverlapBuiltRevision{};

        /**
         * @brief 지난 갱신에서 겹쳐 있던 컴포넌트 쌍이며, 주소가 작은 컴포넌트가 앞에 옵니다.
         */
        Core::TArray<std::pair<CoreUObject::TObjectRef<Engine::UPrimitiveComponent>, CoreUObject::TObjectRef<Engine::UPrimitiveComponent>>> mOverlaps{};

        /**
         * @brief 가장 바깥 콜백 전달 종료 후 제거할 액터 핸들입니다.
         */
        Core::TArray<CoreUObject::TObjectRef<Engine::AActor>> mPendingActors{};

        /**
         * @brief 기본 액터 이름 생성용 일련번호입니다.
         */
        Uint32 mSpawnSerial{};

        /**
         * @brief 중첩된 콜백 전달 범위의 깊이입니다.
         */
        Uint32 mDispatchDepth{};

        /**
         * @brief 마지막 BeginPlay 이후 실제 처리한 게임 갱신 횟수입니다.
         */
        Uint64 mTickCount{};

        /**
         * @brief 마지막 BeginPlay 이후 실제 진행한 게임 시간입니다.
         */
        Core::FTime mTime{};

        /**
         * @brief 지연된 정리 작업의 재진입을 막는 처리 상태입니다.
         */
        bool mFlushing{};

        /**
         * @brief 콜백 범위 종료 후 처리할 실행 종료 요청입니다.
         */
        bool mEndPlayRequested{};

        /**
         * @brief 콜백과 지연 삭제를 마친 뒤 처리할 월드 종료 요청입니다.
         */
        bool mShutdownRequested{};

        /**
         * @brief 월드 리소스를 정리하며 새 등록을 거부하는 상태입니다.
         */
        bool mShuttingDown{};
    };

    template <typename T>
        requires std::derived_from<T, Engine::UWorldSubsystem>
    T* UWorld::GetSubsystem() const {
        return mSubsystems.Get<T>();
    }

}
