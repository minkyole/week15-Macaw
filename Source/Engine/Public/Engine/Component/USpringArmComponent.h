#pragma once

#include "Core/Math/FRotator.h"
#include "Core/Math/FVector.h"
#include "Core/ReflectionMacros.h"
#include "Core/Types.h"
#include "Engine/Component/USceneComponent.h"
#include "USpringArmComponent.generated.h"

namespace Engine {

	// 자식 카메라 등을 일정 거리 뒤에 배치하고 장애물 충돌 시 길이를 조절하는 스프링 암 컴포넌트
	UCLASS()
	class USpringArmComponent : public Engine::USceneComponent {
		GENERATED_BODY()

	public:
		USpringArmComponent();
		~USpringArmComponent() override;

	public:
		void BeginPlay() override;
		void Tick(float DeltaTime) override;
		void EndPlay() override;

		// 현재 암 원점과 회전 및 충돌 길이를 계산해 자식 컴포넌트 변환을 갱신
		void UpdateDesiredArmLocation(float DeltaTime, const FVector& PresentationOffset = {});

		float GetTargetArmLength() const;
		bool SetTargetArmLength(float Length);

		const FVector& GetTargetOffset() const;
		bool SetTargetOffset(const FVector& Offset);

		const FVector& GetSocketOffset() const;
		bool SetSocketOffset(const FVector& Offset);

		bool IsDoCollisionTest() const;
		bool SetDoCollisionTest(bool DoCollisionTest);

		float GetProbeSize() const;
		bool SetProbeSize(float ProbeSize);

		bool ShouldUsePawnControlRotation() const;
		bool SetUsePawnControlRotation(bool UseControlRotation);

		bool IsCameraLagEnabled() const;
		bool SetCameraLagEnabled(bool Enabled);

		float GetCameraLagSpeed() const;
		bool SetCameraLagSpeed(float Speed);

		const FRotator& GetControlRotation() const;
		bool SetControlRotation(const FRotator& Rotation);
		void AddControlYawInput(float DeltaDegrees);
		void AddControlPitchInput(float DeltaDegrees);

		float GetCurrentArmLength() const;

	private:
		FQuat ResolveDesiredRotation() const;

	private:
		UPROPERTY(Edit, Serialize, Category = "Camera", Getter = GetTargetArmLength, Setter = SetTargetArmLength)
		float mTargetArmLength{4.0f};

		UPROPERTY(Edit, Serialize, Category = "Camera", Getter = GetTargetOffset, Setter = SetTargetOffset)
		FVector mTargetOffset{0.0f, 0.0f, 0.5f};

		UPROPERTY(Edit, Serialize, Category = "Camera", Getter = GetSocketOffset, Setter = SetSocketOffset)
		FVector mSocketOffset{};

		UPROPERTY(Edit, Serialize, Category = "Camera Collision", Getter = IsDoCollisionTest, Setter = SetDoCollisionTest)
		bool mDoCollisionTest{true};

		UPROPERTY(Edit, Serialize, Category = "Camera Collision", Getter = GetProbeSize, Setter = SetProbeSize)
		float mProbeSize{0.20f};

		UPROPERTY(Edit, Serialize, Category = "Camera Settings", Getter = ShouldUsePawnControlRotation, Setter = SetUsePawnControlRotation)
		bool mUsePawnControlRotation{true};

		UPROPERTY(Edit, Serialize, Category = "Lag", Getter = IsCameraLagEnabled, Setter = SetCameraLagEnabled)
		bool mEnableCameraLag{true};

		UPROPERTY(Edit, Serialize, Category = "Lag", Getter = GetCameraLagSpeed, Setter = SetCameraLagSpeed)
		float mCameraLagSpeed{12.0f};

		FRotator mControlRotation{-12.0f, 0.0f, 0.0f};
		FVector mPreviousArmOrigin{};
		float mCurrentArmLength{4.0f};
		bool mHasPreviousOrigin{};
	};

}
