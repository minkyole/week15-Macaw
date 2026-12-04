#pragma once

#include "Core/Math/FVector2.h"
#include "Core/ReflectionMacros.h"
#include "Core/Types.h"
#include "CoreUObject/TObjectRef.h"
#include "Engine/AActor.h"

#include <memory>

#include "AHUD.generated.h"

namespace Engine {

	class APlayerController;
	class UUserWidget;
	struct FWidgetDrawList;

	// 월드 단위 인게임 HUD 위젯을 소유하고 그리기 커맨드를 수집하는 액터
	UCLASS()
	class AHUD : public Engine::AActor {
		GENERATED_BODY()

	public:
		AHUD();
		~AHUD() override;

	public:
		void BeginPlay() override;
		void Tick(float DeltaTime) override;
		void EndPlay() override;

		Engine::APlayerController* GetOwningPlayerController() const;
		void SetOwningPlayerController(Engine::APlayerController* Controller);

		bool IsHUDVisible() const;
		bool SetHUDVisible(bool Visible);

		// 위젯 소유권을 등록하고 뷰포트 표시 계층에 추가
		bool AddWidget(std::unique_ptr<Engine::UUserWidget> Widget, Int32 ZOrder = 0);
		Engine::UUserWidget* AddWidgetFromAsset(const Core::FString& AssetPath, Int32 ZOrder = 0);
		bool RemoveWidget(Engine::UUserWidget* Widget);
		void ClearWidgets();

		const Core::TArray<std::unique_ptr<Engine::UUserWidget>>& GetWidgets() const;

		// 현재 HUD에 등록된 가시 위젯을 드로우 리스트에 수집
		virtual void CollectHUDDrawCommands(Engine::FWidgetDrawList& OutDrawList, const FVector2& ViewportSize) const;

		// 마지막으로 HUD를 그린 화면 크기(픽셀). 아직 그리지 않았으면 0, 0
		const FVector2& GetLastViewportSize() const;

		// 포인터 이동 및 클릭 입력을 활성 위젯에 전달
		virtual bool HandlePointerMove(const FVector2& PointerPosition, const FVector2& ViewportSize);
		virtual bool HandlePointerDown(const FVector2& PointerPosition, const FVector2& ViewportSize);
		virtual bool HandlePointerUp(const FVector2& PointerPosition, const FVector2& ViewportSize);

	private:
		UPROPERTY(Edit, Serialize, Category = "HUD", Getter = IsHUDVisible, Setter = SetHUDVisible)
		bool mShowHUD{true};

		CoreUObject::TObjectRef<Engine::APlayerController> mPlayerOwner{};
		Core::TArray<std::unique_ptr<Engine::UUserWidget>> mWidgets{};
		mutable FVector2 mLastViewportSize{};
	};

}
