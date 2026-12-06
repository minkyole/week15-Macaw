/**
 * @file FGameViewportClient.cpp
 * @brief 실행 월드의 활성 카메라 선택과 입력·뷰포트 갱신에 대한 구현입니다.
 * @ingroup Engine
 */

#include "Engine/FGameViewportClient.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/AActor.h"
#include "Engine/AHUD.h"
#include "Engine/APlayerController.h"
#include "Engine/Component/UShapeComponent.h"
#include "Engine/Engine.h"
#include "Engine/FWorldContext.h"
#include "Engine/Subsystem/ULoadingScreenSubsystem.h"
#include "Engine/UGameInstance.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"
#include "Engine/UWorldSettings.h"
#include "Engine/Component/UCameraComponent.h"
#include "Engine/APlayerCameraManager.h"
#include "Engine/FSceneViewport.h"
#include "Core/Input.h"
#include "Engine/FSceneViewFamily.h"
#include "Engine/FPrimitiveDrawInterface.h"
#include "Engine/Navigation/UNavigationSystem.h"
#include "Engine/PhysicsBodyDrawing.h"
#include "RenderCore/IRendererModule.h"

namespace {

    void ApplyOverrides(RenderCore::IRendererModule& Renderer, const Engine::FGameViewportClient::FRenderOverrides& Overrides) {
        Renderer.SetShadowSettings(Overrides.mShadows);
        Renderer.SetMeshLodEnabled(Overrides.mMeshLod);
        Renderer.SetHzbOcclusionEnabled(Overrides.mOcclusionCulling);
        Renderer.SetDepthPrepassEnabled(Overrides.mDepthPrepass);
        Renderer.SetSkinCacheEnabled(Overrides.mSkinCache);
    }

}

namespace Engine {

    /**
     * @brief 전달받은 설정과 의존성으로 FGameViewportClient의 초기 상태를 구성합니다.
     */
    Engine::FGameViewportClient::FGameViewportClient(Engine::UEngine* Engine)
		: mEngine{Engine} {
    }

    /**
     * @brief 엔진에서 월드 핸들을 검증하고 실행 뷰포트의 대상을 교체합니다.
     */
    bool Engine::FGameViewportClient::SetWorld(Engine::FWorldHandle World) {
		if (World.IsValid()) {
			const Engine::FWorldContext* Context{mEngine != nullptr ? mEngine->GetWorldContext(World) : nullptr};

			if (Context == nullptr) {
				return false;
			}

			const Engine::EWorldType TargetType{Context->GetWorldType()};

			if (TargetType != Engine::EWorldType::Game && TargetType != Engine::EWorldType::PIE) {
				return false;
			}
		}

        mWorld = World;

        return true;
    }

    /**
     * @brief 이 클라이언트가 그리는 월드의 핸들을 반환합니다.
     */
    Engine::FWorldHandle Engine::FGameViewportClient::GetWorldHandle() const {
        return mWorld;
    }

    /**
     * @brief 실행 월드의 활성 카메라로 뷰포트 크기에 맞는 장면 뷰를 계산합니다.
     */
    bool Engine::FGameViewportClient::CalcSceneView(const FVector2& Size, Engine::FSceneView& View) const {
        const Engine::UWorld* World{mEngine != nullptr ? mEngine->GetWorld(mWorld) : nullptr};
        const Engine::APlayerCameraManager* CameraManager{World != nullptr ? World->GetPlayerCameraManager() : nullptr};

        if (CameraManager != nullptr && CameraManager->HasCameraCache()) {
            return CameraManager->GetCameraCacheView().CalcSceneView(Size, View);
        }

        const Engine::UCameraComponent* Camera{World != nullptr ? World->GetActiveCamera() : nullptr};

        return Camera != nullptr && Camera->GetCameraView(Size, View);
    }

    void Engine::FGameViewportClient::SetDepthOfFieldShowFlag(bool Enabled) {
        mShowDepthOfField = Enabled;
    }

    void Engine::FGameViewportClient::SetGraphicsSettings(float RenderScale, float DisplayGamma, bool FXAA, bool Fog, bool Shadows) {
        mRenderScale = RenderScale;
        mDisplayGamma = DisplayGamma;
        mShowFXAA = FXAA;
        mShowFog = Fog;
        mShowShadows = Shadows;
    }

    void Engine::FGameViewportClient::SetRenderOverrides(std::optional<Engine::FGameViewportClient::FRenderOverrides> Overrides) {
        mRenderOverrides = std::move(Overrides);
    }

    void Engine::FGameViewportClient::SetMovementPathsShowFlag(bool Enabled, float LineThickness) {
        mMovementPathLineThickness = Enabled ? LineThickness : 0.0f;
    }

    void Engine::FGameViewportClient::SetServerDebugSnapshot(const Core::FEditorPlayChannel::FWorldSnapshot* Snapshot) {
        mServerDebugSnapshot = Snapshot;
    }

    void Engine::FGameViewportClient::SetPhysicsBodiesView(bool Enabled, float LineThickness) {
        mPhysicsBodyLineThickness = Enabled ? LineThickness : 0.0f;
    }

	void Engine::FGameViewportClient::SetWorldPartitionCellsView(bool Enabled) {
		mShowWorldPartitionCells = Enabled;
	}

    /**
     * @brief 게임 뷰포트가 연결된 월드에 프레임 입력을 전달합니다.
     */
    void Engine::FGameViewportClient::ProcessInput(const Core::FInput& Input, float DeltaTime) {
        ProcessInput(Input, DeltaTime, mLastViewportSize);
    }

    void Engine::FGameViewportClient::ProcessInput(const Core::FInput& Input, float DeltaTime, const FVector2& ViewportSize) {
		Engine::FWorldContext* Context{mEngine != nullptr ? mEngine->GetWorldContext(mWorld) : nullptr};
        Engine::UWorld* World{Context != nullptr ? Context->GetWorld() : nullptr};

        if (World != nullptr) {
			Engine::AHUD* Hud{World->GetHUD()};
			Engine::APlayerController* Controller{World->GetFirstPlayerController()};
			const bool RouteUI{Hud != nullptr && ViewportSize.x > 0.0f && ViewportSize.y > 0.0f && (Controller == nullptr || Controller->ShouldShowMouseCursor() || Controller->GetInputMode() != Engine::EPlayerInputMode::GameOnly)};

			if (RouteUI) {
				const FVector2 Pointer{Input.GetMousePosition(Core::EInputRoute::Application)};
				Hud->HandlePointerMove(Pointer, ViewportSize);

				if (Input.WasPressed(Core::EKey::MouseLeft, Core::EInputRoute::Application)) {
					Hud->HandlePointerDown(Pointer, ViewportSize);
				}

				if (Input.WasReleased(Core::EKey::MouseLeft, Core::EInputRoute::Application)) {
					Hud->HandlePointerUp(Pointer, ViewportSize);
				}
			}

            World->Input(Input, DeltaTime);
        }
    }

    /**
     * @brief 뷰포트 또는 패널의 현재 내용을 그립니다.
     */
    void Engine::FGameViewportClient::Draw(Engine::FSceneViewport* Viewport) {
		if (Viewport == nullptr || mEngine == nullptr) {
			return;
		}

		RenderCore::IRendererModule* Renderer{mEngine->GetRenderer()};
		Engine::FRenderTarget* Target{Viewport->GetRenderTarget()};
		const FVector2 ViewportSize{Viewport->GetSize()};

		if (Renderer == nullptr || Target == nullptr || ViewportSize.x <= 0.0f || ViewportSize.y <= 0.0f) {
			return;
		}

		mLastViewportSize = ViewportSize;

		Engine::FWorldContext* Context{mEngine->GetWorldContext(mWorld)};
		Engine::UWorld* World{Context != nullptr ? Context->GetWorld() : nullptr};
		Engine::FSceneView View{};
		const bool CanRenderScene{World != nullptr && World->GetScene() != nullptr && CalcSceneView(ViewportSize, View)};

		// 씬과 카메라가 모두 유효할 때만 월드 패스를 실행하고 아니면 배경을 초기화
		if (CanRenderScene) {
			Engine::FSceneViewFamily Family{World->GetScene(), Target, View, nullptr};
			Engine::FPrimitiveDrawInterface DrawInterface{};
			Family.mRenderScale = mRenderScale;
			Family.mDisplayGamma = mDisplayGamma;
			Family.mShowFlags.mFXAA = mShowFXAA;
			Family.mShowFlags.mFog = mShowFog;
			Family.mShowFlags.mShadows = mShowShadows;
			Family.mShowFlags.mDepthOfField = mShowDepthOfField;
			Family.mShowFlags.mMovementPaths = mMovementPathLineThickness > 0.0f;

			if (mPhysicsBodyLineThickness > 0.0f) {
				Engine::PhysicsBodyDrawing::DrawWorldBodies(DrawInterface, *World, mPhysicsBodyLineThickness);
				Family.mEditorElements = &DrawInterface;
				Family.mViewMode = Engine::EViewMode::PhysicsBodies;
			} else {
				if (mShowWorldPartitionCells) {
					Family.mViewMode = Engine::EViewMode::WorldPartitionCells;

					if (const Engine::UWorldSettings* WorldSettings{World->GetWorldSettings()}) {
						Family.mWorldPartitionGridOrigin = WorldSettings->GetWorldPartitionGridOrigin();
						Family.mWorldPartitionCellSize = WorldSettings->GetWorldPartitionCellSize();
					}
				}

				// 인게임 표시가 허용된 볼륨 셰이프의 와이어프레임 선을 수집
				bool HasVisibleGameShapes{};

				for (const Engine::ULevel* Level : World->GetActiveLevels()) {
					if (Level == nullptr) {
						continue;
					}

					for (const auto& Actor : Level->GetActors()) {
						if (Actor == nullptr || Actor->IsPendingDestroy() || !Actor->IsVisible()) {
							continue;
						}

						for (const auto& Component : Actor->GetComponents()) {
							if (const Engine::UShapeComponent* Shape{CoreUObject::Cast<Engine::UShapeComponent>(Component.get())}) {
								if (!Shape->IsHiddenInGame()) {
									Shape->DrawDebug(DrawInterface);
									HasVisibleGameShapes = true;
								}
							}
						}
					}
				}

				if (HasVisibleGameShapes) {
					Family.mEditorElements = &DrawInterface;
					Family.mShowFlags.mLightIcons = false;
					Family.mShowFlags.mFogIcons = false;
				}
			}

			if (const auto* NavigationSystem{Family.mShowFlags.mMovementPaths ? World->GetSubsystem<Engine::UNavigationSystem>() : nullptr}; NavigationSystem != nullptr) {
				NavigationSystem->DrawMovementPaths(DrawInterface, mMovementPathLineThickness);
				if (Family.mEditorElements == nullptr && !DrawInterface.GetLines().empty()) {
					Family.mEditorElements = &DrawInterface;
					Family.mShowFlags.mLightIcons = false;
					Family.mShowFlags.mFogIcons = false;
				}
			}

			if (mServerDebugSnapshot != nullptr && !mServerDebugSnapshot->mLines.empty()) {
				DrawInterface.DrawServerDebug(*mServerDebugSnapshot);
				Family.mEditorElements = &DrawInterface;
				Family.mShowFlags.mLightIcons = false;
				Family.mShowFlags.mFogIcons = false;
			}

            RenderScene(*Renderer, Family);
		} else {
			Renderer->ClearViewportRenderTarget(Target);
		}

		// 월드 유무와 무관하게 뷰포트 UI 드로우 명령을 수집해 출력
		mWidgetDrawList.Clear();

		if (World != nullptr) {
			if (const Engine::AHUD* Hud{World->GetHUD()}) {
				Hud->CollectHUDDrawCommands(mWidgetDrawList, ViewportSize);
			}
		}

		const Engine::UGameInstance* GameInstance{Context != nullptr ? Context->GetGameInstance() : nullptr};
		const Engine::ULoadingScreenSubsystem* LoadingScreen{GameInstance != nullptr ? GameInstance->GetSubsystem<Engine::ULoadingScreenSubsystem>() : nullptr};

		if (LoadingScreen != nullptr) {
			LoadingScreen->CollectLoadingDrawCommands(mWidgetDrawList, ViewportSize);
		}

		if (!mWidgetDrawList.IsEmpty()) {
			mWidgetDrawList.SortByZOrder();
			Renderer->RenderViewportUI(Target, mWidgetDrawList, ViewportSize);
		}
    }

    void Engine::FGameViewportClient::RenderScene(RenderCore::IRendererModule& Renderer, const Engine::FSceneViewFamily& Family) const {
        if (!mRenderOverrides) {
            Renderer.BeginRenderingViewFamily(Family);
            return;
        }

        const FRenderOverrides Previous{Renderer.GetShadowSettings(), Renderer.IsMeshLodEnabled(), Renderer.IsHzbOcclusionEnabled(), Renderer.IsDepthPrepassEnabled(), Renderer.IsSkinCacheEnabled()};
        ApplyOverrides(Renderer, *mRenderOverrides);
        Renderer.BeginRenderingViewFamily(Family);
        ApplyOverrides(Renderer, Previous);
    }

}
