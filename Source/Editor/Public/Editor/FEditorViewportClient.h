/**
 * @file FEditorViewportClient.h
 * @brief 에디터 카메라, 선택, 공통 명령과 기즈모 입력을 처리합니다.
 * @ingroup Editor
 */

#pragma once

#include "Core/ReflectionMacros.h"
#include "Core/FEditorPlayChannel.h"
#include "Core/Literals/AngleFunctions.h"
#include "Engine/FViewportClient.h"
#include "Editor/Gizmo.h"
#include "Editor/EViewportCommand.h"
#include "Editor/EEditorViewportType.h"
#include "Engine/EViewMode.h"
#include "Engine/FEngineShowFlags.h"
#include "Engine/FEditorCameraState.h"
#include "Core/Types.h"

#include <filesystem>

namespace Engine {
    class AActor;
    class UCameraComponent;
    class ULevel;
    class UPrimitiveComponent;
}

struct FBox;
struct FRay;

namespace Editor {

    class FEditorContext;
    class FLandscapeWidget;

    /**
     * @brief 에디터 카메라, 선택, 변환 도구 상태와 공통 명령을 관리하고 기즈모 입력 및 장면 뷰 생성을 담당합니다.
     * @ingroup Editor
     * @note 툴바, 메뉴와 단축키는 동일한 명령 경로를 사용하며 기즈모는 이 클라이언트의 모드와 좌표계를 읽습니다.
     */
    class FEditorViewportClient final : public Engine::FViewportClient {
    private:
        /** @brief 뷰포트 오버레이에 표시할 액터 종류별 아이콘 슬롯입니다. */
        enum class EActorIcon : Uint8 {
            EmptyActor, ///< 별도 형상이 없는 일반 액터의 표시입니다.
            Decal, ///< 데칼 액터의 표시입니다.
            LevelSequence, ///< 레벨 시퀀스 액터의 표시입니다.
            ParticleSystem, ///< 파티클 시스템 액터의 표시입니다.
            Pawn, ///< 폰 액터의 표시입니다.
            SkyAtmosphere, ///< 하늘 대기 액터의 표시입니다.
            Wind, ///< 바람 원천 액터의 표시입니다.
            Count ///< 액터 아이콘 슬롯의 개수입니다.
        };

    public:
        /**
         * @brief FEditorViewportClient의 초기 상태와 전달받은 의존성을 구성합니다.
         * @param[in,out] Context 패널이 조회하고 편집할 에디터 컨텍스트입니다.
         */
        explicit FEditorViewportClient(Editor::FEditorContext* Context);

        /**
         * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
         */
        ~FEditorViewportClient() override;

    public:
        /**
         * @brief 기즈모의 진행 중인 변환을 취소하고 공유할 편집 컨텍스트를 변경합니다.
         * @param[in] Context 새 비소유 컨텍스트이며 nullptr이면 기존 연결을 유지합니다.
         */
        void SetEditorContext(Editor::FEditorContext* Context);
        void SetServerDebugSnapshot(const Core::FEditorPlayChannel::FWorldSnapshot* Snapshot);

        void SetLandscapeWidget(Editor::FLandscapeWidget* Widget);
        void ReleaseLandscapeInput(const Engine::FSceneViewport* Viewport);

        /**
         * @brief 선택한 액터가 화면에 들어오도록 카메라 위치와 중심을 조정합니다.
         * @param[in] Size 뷰포트의 픽셀 크기입니다.
         */
        void FocusActor(const Engine::AActor* Actor, const FVector2& Size);

        /**
         * @brief 실행 가능 여부를 검사한 뒤 뷰포트 명령을 처리합니다.
         * @param[in] Command 툴바, 메뉴 또는 단축키에서 요청한 동작입니다.
         * @return 명령을 처리하면 true이며 차단되거나 지원하지 않는 명령이면 상태를 변경하지 않고 false입니다.
         * @note 편집할 수 없는 월드와 드래그 중에는 도구·설정 명령을 차단합니다. 스케일 진입 시 로컬 좌표계로 바꾸며 그리드
         * 명령은 아직 지원하지 않습니다.
         */
        bool ExecuteCommand(Editor::EViewportCommand Command);

        /**
         * @brief 현재 월드의 편집 가능 여부, 드래그 상태와 변환 모드에서 명령을 실행할 수 있는지 검사합니다.
         * @param[in] Command 실행 가능 여부를 조회할 동작입니다.
         * @return 처리 가능한 명령이면 true입니다. 편집 불가 월드, 드래그 중, 스케일 모드의 월드 좌표계 전환, 선택 전용
         * 모드의 현재 모드 스냅, 미지원 명령이면 false입니다.
         */
        bool CanExecuteCommand(Editor::EViewportCommand Command) const;

        /**
         * @brief 명령에 대응하는 모드, 좌표계 또는 스냅 설정의 선택 상태를 검사합니다.
         * @param[in] Command 선택 상태를 조회할 동작입니다.
         * @return 해당 모드나 좌표계가 선택되었거나 스냅 설정이 켜져 있으면 true입니다. 좌표계 전환은 로컬일 때, 현재 모드
         * 스냅은 활성 변환의 스냅이 켜져 있을 때 true이며 순환 및 미지원 명령은 false입니다.
         * @note 실행 가능 여부와 독립적으로 조회하므로 드래그 중에도 현재 선택을 표시할 수 있습니다.
         */
        bool IsCommandChecked(Editor::EViewportCommand Command) const;

        /**
         * @brief 클라이언트가 관리하는 변환 기즈모 모드를 반환합니다.
         * @return 현재 선택한 이동·회전·스케일 모드이며 선택 전용 모드이면 EGizmoMode::None입니다.
         */
        Editor::EGizmoMode GetGizmoMode() const;

        /**
         * @brief 클라이언트가 관리하는 기즈모 축의 좌표 공간을 반환합니다.
         * @return 기즈모 축의 좌표 공간입니다.
         * @note 스케일 모드에서는 로컬 좌표계를 유지합니다.
         */
        Editor::EGizmoSpace GetGizmoSpace() const;

        /**
         * @brief 현재 프레임의 뷰포트 입력을 처리합니다.
         * @param[in] Input 현재 프레임의 뷰포트 입력 스냅샷입니다.
         * @param[in,out] Viewport 입력 좌표와 크기를 제공하는 뷰포트입니다.
         * @param[in] DeltaTime 이전 프레임 이후 경과한 시간(초)입니다.
         */
        void Input(Engine::FSceneViewport* Viewport, const Engine::FViewportInput& Input, float DeltaTime);

        /**
         * @brief 우클릭 위치의 액터가 선택 가능하면 메뉴 대상으로 삼고 필요할 때 선택을 갱신합니다.
         * @param[in] Viewport 피킹할 씬 뷰포트입니다.
         * @param[in] Position 뷰포트 안의 포인터 위치입니다.
         * @return 메뉴 대상 액터가 이미 선택되어 있거나 새로 선택되었으면 true입니다.
         */
        bool SelectActorForContextMenu(const Engine::FSceneViewport* Viewport, const FVector2& Position);

        /**
         * @brief 카메라 뷰로 장면, 그리드와 기즈모를 뷰포트 렌더 타깃에 그립니다.
         * @param[in,out] Viewport 출력 타깃과 크기를 제공하는 뷰포트입니다.
         */
        void Draw(Engine::FSceneViewport* Viewport) override;

        /**
         * @brief 기즈모 메시와 월드 메시의 CPU 광선 질의로 선택 정보를 구합니다.
         * @param[in] Viewport 입력 좌표와 크기를 제공하는 비소유 뷰포트입니다.
         * @param[in] Position 뷰포트 기준 마우스 픽셀 좌표입니다.
         * @return 기즈모 축을 우선하며 그 외에는 가장 가까운 메시 컴포넌트 또는 빈 프록시를 반환합니다.
         * @note 편집 컨텍스트에 연결된 월드를 조회하며 GPU 렌더링이나 렌더 장면 동기화를 수행하지 않습니다.
         */
        Engine::FHitProxy GetHitProxy(const Engine::FSceneViewport* Viewport, const FVector2& Position) const override;

        /**
         * @brief 현재 카메라와 뷰포트 크기로 뷰·투영 행렬을 계산합니다.
         * @param[in] Size 뷰포트의 픽셀 크기입니다.
         * @return 계산한 장면 뷰입니다.
         */
        Engine::FSceneView CalcSceneView(const FVector2& Size) const;

        /**
         * @brief 드롭한 액터 프리셋을 광선 적중점이나 배치 평면에 생성합니다.
         * @param[in] Preset 생성할 액터 프리셋의 식별자입니다.
         * @param[in] Position 뷰포트 픽셀 좌표입니다.
         * @param[in] Size 뷰포트의 픽셀 크기입니다.
         * @return 성공하면 true, 실패하면 false입니다.
         */
        bool DropActor(const Core::FString& Preset, const FVector2& Position, const FVector2& Size);

        /**
         * @brief 드롭한 메시 에셋을 뷰포트 위치에 배치합니다.
         * @param[in] Path 드롭한 메시 에셋의 경로입니다.
         * @param[in] Position 뷰포트 안의 드롭 위치입니다.
         * @param[in] Size 뷰포트의 가로·세로 픽셀 크기입니다.
         * @return 메시를 로드하고 액터를 배치하면 true입니다.
         */
        bool DropMesh(const std::filesystem::path& Path, const FVector2& Position, const FVector2& Size);

        /**
         * @brief 에디터 카메라를 초기 위치와 회전으로 되돌립니다.
         */
        void ResetCamera();

        /**
         * @brief 유효한 위치와 회전으로 에디터 카메라를 설정합니다.
         * @param[in] Location 오류가 발생한 원래 호출 위치입니다.
         * @param[in] Rotation 적용할 오일러 회전(도 단위)입니다.
         */
        void SetCamera(const FVector& Location, const FRotator& Rotation);

        /**
         * @brief 원근 또는 정사영 뷰 방향을 설정합니다.
         * @param[in] Type 뷰 방향입니다.
         */
        void SetViewType(Editor::EEditorViewportType Type);

        /**
         * @brief 원근 또는 정사영 뷰 방향을 반환합니다.
         * @return 계산하거나 조회한 값입니다.
         */
        Editor::EEditorViewportType GetViewType() const;

        /**
         * @brief 현재 뷰 방향의 표시 이름을 반환합니다.
         * @return 정적 수명을 가진 표시 이름 문자열입니다.
         */
        const char* GetViewTypeName() const;

        /**
         * @brief 활성 뷰포트의 기본 배치 위치를 반환합니다.
         * @return 계산하거나 조회한 값입니다.
         */
        FVector GetPlacementLocation() const;

        /**
         * @brief 에디터 카메라의 월드 위치를 반환합니다.
         * @return 소유 객체가 유지하는 값의 참조입니다.
         */
        const FVector& GetCameraLocation() const;

        /**
         * @brief 편집 카메라의 현재 오일러 회전을 반환합니다.
         * @return 객체가 보유한 데이터의 참조이며 소유 객체의 수명 동안 유효합니다.
         */
        const FRotator& GetCameraRotation() const;

        /**
         * @brief 정사영 전환 중에도 보관한 원근 카메라를 반환합니다.
         * @return 장면 저장에 사용할 원근 카메라입니다.
         */
        Engine::FEditorCameraState GetPerspectiveCamera() const;

        /**
         * @brief 원근 카메라를 복원합니다.
         * @param State 검증하여 복원할 카메라입니다.
         * @return 유효한 상태를 적용하면 true입니다.
         */
        bool SetPerspectiveCamera(const Engine::FEditorCameraState& State);

        /**
         * @brief 뷰포트 변환 편집 기즈모를 반환합니다.
         * @return 소유 객체가 유지하는 값의 참조입니다.
         * @note 모드와 좌표계 변경은 ExecuteCommand()를 사용하며 반환한 기즈모는 클라이언트보다 오래 보관할 수 없습니다.
         */
        Editor::FTransformGizmo& GetGizmo();

        /**
         * @brief 이 뷰포트의 기즈모 스냅과 크기 설정을 읽기 전용으로 조회합니다.
         * @return 클라이언트가 유지하는 설정의 비소유 주소이며 클라이언트 수명 동안 유효합니다.
         * @note 설정 변경은 ExecuteCommand() 또는 SetGizmoSetting()을 사용합니다.
         */
        const Editor::FGizmoSettings* GetGizmoSettings() const;

        /**
         * @brief 기즈모 도구와 설정을 변경할 수 있는지 검사합니다.
         * @return 컨텍스트의 월드를 편집할 수 있고 진행 중인 기즈모 드래그가 없으면 true입니다.
         * @note 선택 대상의 존재 여부와 개별 명령의 모드 제한은 검사하지 않습니다.
         */
        bool CanEditGizmoSettings() const;

        /**
         * @brief 편집 가능 여부와 값의 범위를 검증하여 기즈모 수치 설정을 변경합니다.
         * @param[in] Setting 변경할 수치 항목입니다.
         * @param[in] Value 유한한 설정 값입니다.
         * @return 값을 수락하면 true이며 편집 불가 상태, 알 수 없는 항목, 유효하지 않은 값이면 설정을 유지하고 false입니다.
         * @note 스냅 간격은 양수여야 하며 크기 배율은 0.5부터 2.0까지로 제한합니다.
         */
        bool SetGizmoSetting(Editor::EGizmoSetting Setting, float Value);
        float GetGizmoSettingValue(Editor::EGizmoSetting Setting) const;

        bool SetTranslationSnapStep(Core::FLength Step);
        bool SetRotationSnapStep(Core::FAngle Step);

        /**
         * @brief 장면의 Lit 또는 Wireframe 표시 모드를 반환합니다.
         * @return 계산하거나 조회한 값입니다.
         */
        Engine::EViewMode GetViewMode() const;

        /**
         * @brief 버퍼 시각화에서 Color로 돌아갈 때 사용할 마지막 컬러 표시 모드를 반환합니다.
         * @return Normal·Depth를 제외한 마지막 조명 또는 와이어프레임 모드입니다.
         */
        Engine::EViewMode GetColorViewMode() const;

        /**
         * @brief 장면의 Lit 또는 Wireframe 표시 모드를 설정합니다.
         * @param[in] Mode 적용할 장면 표시 모드입니다.
         */
        void SetViewMode(Engine::EViewMode Mode);
        bool SupportsViewMode(Engine::EViewMode Mode) const;

        /**
         * @brief 뷰포트별 장면·보조 표시 필터를 반환합니다.
         * @return 이 객체가 보관하는 값의 참조입니다.
         */
        const Engine::FEngineShowFlags& GetShowFlags() const;

        /**
         * @brief 진행 중인 기즈모 조작을 취소하고 이 뷰포트의 표시 필터를 교체합니다.
         * @param[in] Flags 적용할 뷰포트 표시 필터입니다.
         */
        void SetShowFlags(const Engine::FEngineShowFlags& Flags);

        /**
         * @brief 축과 AABB 선의 픽셀 두께를 반환합니다.
         * @return 계산하거나 조회한 값입니다.
         */
        float GetLineThickness() const;

        /**
         * @brief 축과 AABB 선의 픽셀 두께를 설정합니다.
         * @param[in] Thickness 픽셀 단위 선 두께입니다.
         * @return 값이 유효해 적용했으면 true, 거부했으면 false입니다.
         */
        bool SetLineThickness(float Thickness);

        /**
         * @brief 그리드 선 사이의 월드 거리를 반환합니다.
         * @return 계산하거나 조회한 값입니다.
         */
        float GetGridSpacing() const;

        /**
         * @brief 그리드 선 사이의 월드 거리를 설정합니다.
         * @param[in] Spacing 그리드의 월드 단위 간격입니다.
         * @return 값이 유효해 적용했으면 true, 거부했으면 false입니다.
         */
        bool SetGridSpacing(float Spacing);

        /**
         * @brief 마우스 이동 1픽셀당 카메라 회전 각도를 반환합니다.
         * @return 계산하거나 조회한 값입니다.
         */
        float GetCameraSensitivity() const;

        /**
         * @brief 마우스 이동 1픽셀당 카메라 회전 각도를 설정합니다.
         * @param[in] Sensitivity 마우스 1픽셀당 회전 각도입니다.
         * @return 값이 유효해 적용했으면 true, 거부했으면 false입니다.
         */
        bool SetCameraSensitivity(float Sensitivity);

        /**
         * @brief 자유 시점 카메라의 기본 이동 속도를 반환합니다.
         * @return 초당 이동할 월드 단위 수이며 빠른 이동 시에는 3배를 적용합니다.
         */
        Core::FSpeed GetCameraSpeed() const;

        /**
         * @brief 자유 시점 카메라의 기본 이동 속도를 설정합니다.
         * @param[in] Speed 0.1에서 128 사이의 유한한 초당 월드 이동 거리입니다.
         * @return 유효한 속도를 적용하면 true, 범위를 벗어나거나 유한하지 않으면 false입니다.
         */
        bool SetCameraSpeed(Core::FSpeed Speed);

        /**
         * @brief 정사영 뷰의 가로 가시 범위를 반환합니다.
         * @return 월드 단위의 정사영 폭입니다.
         */
        float GetOrthographicWidth() const;

        /**
         * @brief 0.01~100000 범위의 유한한 정사영 가로 폭을 적용합니다.
         * @param[in] Width 유한한 0.01~100000 범위의 정사영 가로 폭입니다.
         * @return 폭을 적용하면 true이며 유효하지 않으면 false입니다.
         */
        bool SetOrthographicWidth(float Width);

    private:
        /**
         * @brief 피킹 결과를 입력 액터 또는 적중 컴포넌트의 소유 액터로 해석합니다.
         * @param[in] Hit 피킹이 반환한 객체 참조를 담고 있습니다.
         * @return 적중 액터의 비소유 참조입니다. 해석할 수 없으면 빈 참조입니다.
         */
        CoreUObject::TObjectRef<Engine::AActor> ResolveActorHit(const Engine::FHitProxy& Hit) const;

        /**
         * @brief 실행 검사를 통과한 스냅 전환 명령을 기즈모 설정에 반영합니다.
         * @param[in] Command 전환할 스냅 설정의 명령입니다.
         * @return 설정을 전환하면 true이며 지원하지 않는 명령이거나 현재 모드 스냅에 대응하는 변환 모드가 없으면
         * false입니다.
         * @pre ExecuteCommand()에서 편집 가능 여부와 드래그 상태를 검증해야 합니다.
         */
        bool ToggleGizmoSetting(Editor::EViewportCommand Command);

        /**
         * @brief 기즈모의 이동, 회전 또는 스케일 모드를 선택합니다.
         * @param[in] Mode 적용할 변환 기즈모 모드입니다.
         * @note ExecuteCommand()의 실행 검사 후 호출하며 스케일 모드에서는 로컬 좌표계를 설정합니다.
         */
        void SetGizmoMode(Editor::EGizmoMode Mode);

        /**
         * @brief 기즈모 축의 기준을 월드 또는 로컬 좌표로 바꿉니다.
         * @param[in] Space 축에 적용할 월드 또는 로컬 좌표 공간입니다.
         * @note ExecuteCommand()에서 현재 모드와 드래그 상태를 검증한 뒤 호출합니다.
         */
        void SetGizmoSpace(Editor::EGizmoSpace Space);

        /**
         * @brief 뷰포트 입력으로 카메라 이동, 회전, 팬 또는 오빗을 적용합니다.
         * @param[in] Input 현재 프레임의 뷰포트 입력 스냅샷입니다.
         * @param[in] Size 픽셀 단위의 뷰포트 크기입니다.
         * @param[in] DeltaTime 이전 프레임 이후 경과한 시간(초)입니다.
         * @return 입력을 카메라 조작으로 소비하여 이후 선택·삭제 처리를 생략할 때 true입니다.
         * @note 자유 시점 조작은 피벗까지의 거리를 유지하며 갱신한 카메라의 시선 앞에 피벗을 배치합니다.
         */
        bool NavigateCamera(const Engine::FViewportInput& Input, const FVector2& Size, float DeltaTime);

        /** @brief 원근 뷰에서 미리 보는 시퀀서 카메라 컷을 조회합니다. */
        const Engine::UCameraComponent* GetPreviewCamera() const;

        void UpdateCameraFocus(float DeltaTime);

        /**
         * @brief 편집 월드의 활성 카메라 시야각이 바뀌면 원근 뷰의 시야각을 같은 값으로 맞춥니다.
         * @details 처음 관찰한 카메라나 다른 카메라로 바뀐 경우에는 값만 기록하고 에디터 시야각은 유지합니다.
         */
        void SyncFieldOfViewWithActiveCamera();

        bool TryCreateActorIcon(const Engine::AActor& Actor, Engine::FPrimitiveSceneProxy& Proxy) const;

        /**
         * @brief 텍스트·Billboard의 뷰 정렬을 반영한 월드 AABB를 계산합니다.
         * @param[in] Component 경계를 계산할 컴포넌트의 비소유 주소입니다.
         * @param[in] View 카메라 행렬과 뷰포트 크기입니다.
         * @return 계산하거나 조회한 값입니다.
         */
        FBox CalcComponentBounds(const Engine::UPrimitiveComponent* Component, const Engine::FSceneView& View) const;

        Engine::FHitProxy FindObjectHitProxy(const Engine::ULevel& Level, const Engine::FSceneView& View, const FRay& Ray, float& Closest) const;

        /**
         * @brief 컴포넌트 경계 상자의 여덟 월드 모서리를 계산합니다.
         * @param[in] Component 경계를 계산할 컴포넌트의 비소유 주소입니다.
         * @param[in] View 카메라 행렬과 뷰포트 크기입니다.
         * @return 계산하거나 조회한 값입니다.
         */
        Core::TStaticArray<FVector, 8> CalcComponentCorners(const Engine::UPrimitiveComponent* Component, const Engine::FSceneView& View) const;

    private:
        /**
         * @brief 연결된 공통 편집 컨텍스트입니다.
         */
        Editor::FEditorContext* mContext{};
        const Core::FEditorPlayChannel::FWorldSnapshot* mServerDebugSnapshot{};
        Editor::FLandscapeWidget* mLandscapeWidget{};

        /**
         * @brief 에디터 카메라의 월드 위치입니다.
         */
        FVector mCameraLocation{};

        /**
         * @brief 에디터 카메라의 도 단위 회전입니다.
         */
        FRotator mCameraRotation{};

        /**
         * @brief 카메라 오빗의 월드 중심점입니다.
         */
        FVector mOrbitPivot{};

        FVector mFocusStartLocation{};
        FVector mFocusTargetLocation{};
        FVector mFocusStartPivot{};
        FVector mFocusTargetPivot{};
        float mFocusStartWidth{};
        float mFocusTargetWidth{};
        float mFocusElapsed{};
        bool mFocusActive{};

        /**
         * @brief 카메라 이동 속도입니다.
         */
        Core::FSpeed mCameraSpeed{};

        /**
         * @brief 마우스 이동 1픽셀당 카메라 회전 각도입니다.
         */
        float mCameraSensitivity{};

        /**
         * @brief 장면의 Lit 또는 Wireframe 표시 모드입니다.
         */
        Engine::EViewMode mViewMode{Engine::EViewMode::Lit};

        /**
         * @brief Normal·Depth 시각화에서 Scene Color로 복귀할 때 사용할 마지막 컬러 조명 모드입니다.
         */
        Engine::EViewMode mColorViewMode{Engine::EViewMode::Lit};

        /**
         * @brief 뷰포트별 장면·보조 표시 필터입니다.
         */
        Engine::FEngineShowFlags mShowFlags{};

        /**
         * @brief 축과 AABB 선의 픽셀 두께입니다.
         */
        float mLineThickness{1.5f};

        /**
         * @brief 그리드 선 사이의 월드 거리입니다.
         */
        float mGridSpacing{};

        /**
         * @brief 원근 또는 정사영 뷰 방향입니다.
         */
        Editor::EEditorViewportType mViewType{Editor::EEditorViewportType::Perspective};

        /**
         * @brief 정사영 전환 전 원근 카메라 위치입니다.
         */
        FVector mPerspectiveLocation{};

        /**
         * @brief 정사영 전환 전 원근 카메라 회전입니다.
         */
        FRotator mPerspectiveRotation{};

        /**
         * @brief 정사영 전환 전 원근 카메라 피벗입니다.
         */
        FVector mPerspectivePivot{};

        /**
         * @brief 정사영 가로 가시 범위의 월드 길이입니다.
         */
        float mOrthographicWidth{};

        /**
         * @brief 원근 카메라의 수직 시야각입니다.
         */
        Core::FAngle mFieldOfView{};

        /**
         * @brief 시야각 변경을 감지하려고 마지막으로 관찰한 활성 카메라입니다. 비교에만 쓰며 역참조하지 않습니다.
         */
        const void* mObservedCamera{};

        /**
         * @brief 마지막으로 관찰한 활성 카메라의 실제 시야각입니다.
         */
        Core::FAngle mObservedCameraFieldOfView{};

        /**
         * @brief 원근 투영의 근평면 거리입니다.
         */
        Core::FLength mNearClip{};

        /**
         * @brief 원근 투영의 원평면 거리입니다.
         */
        Core::FLength mFarClip{};

        /**
         * @brief 클라이언트가 소유하며 기즈모와 UI가 함께 조회하는 변환 모드입니다.
         */
        Editor::EGizmoMode mGizmoMode{Editor::EGizmoMode::Translate};

        /**
         * @brief 클라이언트가 소유하는 기즈모 좌표계이며 스케일 모드에서는 로컬입니다.
         */
        Editor::EGizmoSpace mGizmoSpace{Editor::EGizmoSpace::World};

        /**
         * @brief 뷰포트 변환 편집 기즈모입니다.
         */
        Editor::FTransformGizmo mGizmo;

        /**
         * @brief 현재 프레임의 에디터 보조 선분 수집기입니다.
         */
        Engine::FPrimitiveDrawInterface mDrawInterface{};

        mutable Core::TStaticArray<CoreUObject::TObjectRef<Asset::UTexture2D>, static_cast<Index_t>(EActorIcon::Count)> mActorIconTextures{};
    };

}
