#include "Engine/APlayerStart.h"
#include "Core/Literals/UnitLiterals.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Engine/Component/UArrowComponent.h"
#include "Engine/Component/UCapsuleComponent.h"
#include "PhysicsRuntime/CollisionTypes.h"

#include <utility>

using namespace Core::Literals;

namespace Engine {

	APlayerStart::APlayerStart() = default;

	APlayerStart::~APlayerStart() = default;

	bool APlayerStart::InitializeDefaultComponents() {
		if (!GetComponents().empty()) {
			return false;
		}

		std::unique_ptr<Engine::UCapsuleComponent> Capsule{CoreUObject::NewObject<Engine::UCapsuleComponent>()};
		Capsule->SetName("CapsuleComponent");
		Capsule->SetCapsuleSize(0.35_m, 0.90_m);
		Capsule->SetCollisionPreset(PhysicsRuntime::ECollisionPreset::NoCollision);
		Capsule->SetGenerateOverlapEvents(false);
		Capsule->SetHiddenInGame(true);
		Capsule->SetDrawOnlyIfSelected(false);
		Capsule->SetShapeColor({0.20f, 0.90f, 0.45f, 1.0f});
		Engine::UCapsuleComponent* CapsulePtr{Capsule.get()};

		if (!AddComponent(std::move(Capsule))) {
			return false;
		}

		std::unique_ptr<Engine::UArrowComponent> Arrow{CoreUObject::NewObject<Engine::UArrowComponent>()};
		Arrow->SetName("ArrowComponent");
		Arrow->SetArrowLength(1.2f);
		Arrow->SetArrowHeadSize(0.28f);
		Arrow->SetShapeColor({0.25f, 0.85f, 1.0f, 1.0f});
		Engine::UArrowComponent* ArrowPtr{Arrow.get()};

		if (!AddComponent(std::move(Arrow))) {
			return false;
		}

		ArrowPtr->SetAttachParent(CapsulePtr);
		mArrowComponent = ArrowPtr;

		return true;
	}

	const Core::FString& APlayerStart::GetPlayerStartTag() const {
		return mPlayerStartTag;
	}

	bool APlayerStart::SetPlayerStartTag(const Core::FString& Tag) {
		if (Tag.find('\0') != Core::FString::npos) {
			return false;
		}

		mPlayerStartTag = Tag;

		return true;
	}

	bool APlayerStart::IsEnabledForNetMode(Engine::ENetMode NetMode) const {
		return !mMultiplayerOnly || NetMode != Engine::ENetMode::Standalone;
	}

	Engine::UCapsuleComponent* APlayerStart::GetCapsuleComponent() const {
		for (const auto& Component : GetComponents()) {
			if (Engine::UCapsuleComponent* Capsule{CoreUObject::Cast<Engine::UCapsuleComponent>(Component.get())}) {
				return Capsule;
			}
		}

		return nullptr;
	}

	Engine::UArrowComponent* APlayerStart::GetArrowComponent() const {
		for (const auto& Component : GetComponents()) {
			if (Engine::UArrowComponent* Arrow{CoreUObject::Cast<Engine::UArrowComponent>(Component.get())}) {
				return Arrow;
			}
		}

		return nullptr;
	}

}
