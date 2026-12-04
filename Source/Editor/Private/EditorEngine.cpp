/**
 * @file EditorEngine.cpp
 * @brief 엔진, UI 독립 편집 컨텍스트와 UI 호스트의 수명을 연결합니다.
 * @ingroup Editor
 */

#include "Editor/EditorEngine.h"
#include "EditorReflection.h"
#include "Editor/Subsystem/ULevelEditorSubsystem.h"
#include "Core/FilePath.h"
#include "Core/LoadingStatus.h"
#include "Core/Log/Log.h"
#include "FEditorUI.h"
#include "Engine/UWorld.h"
#include "Engine/AStaticMeshActor.h"
#include "Engine/ACameraActor.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/EPrimitiveType.h"
#include "Engine/FProject.h"

namespace Editor {

    DEFINE_LOG_CATEGORY_STATIC(LogEditor, Log, All);

    /**
     * @brief 편집 상태와 UI의 비소유 연결 및 새 액터 배치 변환 제공 경로를 구성합니다.
     */
    Editor::UEditorEngine::UEditorEngine()
		: mContext{this},
		  mViewport{&mContext},
		  mPlaySession{this, &mContext, &mViewport},
		  mUI{std::make_unique<Editor::FEditorUI>(&mContext, &mViewport, &mPlaySession)} {
        mContext.SetPlacementProvider([this]() {
            return FTransform{mUI->GetActiveViewport()->GetClient()->GetPlacementLocation(), {}, {1.0f, 1.0f, 1.0f}};
        });

        mContext.SetViewportProvider([this]() {
            return mUI->GetActiveViewport();
        });

        mContext.SetCameraHandlers([this]() {
            return mViewport.GetClient()->GetPerspectiveCamera();
        }, [this](const Engine::FEditorCameraState& State) {
            mViewport.GetClient()->SetPerspectiveCamera(State);
        });
    }

    /**
     * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
     */
    Editor::UEditorEngine::~UEditorEngine() {
        Shutdown();
    }

    /**
     * @brief 헤드리스 엔진과 편집 월드 연결을 준비합니다.
     */
    bool Editor::UEditorEngine::Initialize() {
        Editor::ReflectionModules::RegisterEditorTypes();
        return Engine::UEngine::Initialize() && InitializeEditorContext();
    }

    /**
     * @brief 렌더러가 연결된 엔진과 편집 월드를 준비합니다.
     */
    bool Editor::UEditorEngine::Initialize(RenderCore::IRendererModule* Renderer) {
        Editor::ReflectionModules::RegisterEditorTypes();
        return Engine::UEngine::Initialize(Renderer) && InitializeEditorContext();
    }

    bool Editor::UEditorEngine::InitializeEditorContext() {
        if (!mContext.SetWorld(GetWorldHandle())) {
            MACAW_LOG(LogEditor, Error, "Cannot bind the editor context to its initial world.");
            Engine::UEngine::Shutdown();

            return false;
        }

        mEditorSubsystems.Initialize(*this, Editor::UEditorSubsystem::StaticClass());
        return true;
    }

    /**
     * @brief 엔진, ImGui 백엔드, 뷰포트와 초기 장면을 준비합니다.
     */
    bool Editor::UEditorEngine::InitializeEditor(RenderCore::IRendererModule* Renderer, Platform::FWindowsApplication* Platform) {
        if (Renderer == nullptr || Platform == nullptr) {
            MACAW_LOG(LogEditor, Error, "Editor initialization requires a renderer and a platform window.");

            return false;
        }

        if (!Initialize(Renderer)) {
            return false;
        }

        if (!mViewport.Initialize(Renderer)) {
            MACAW_LOG(LogEditor, Error, "Cannot initialize the editor viewport.");
            Shutdown();

            return false;
        }

        if (!mUI->Initialize(Renderer, Platform)) {
            MACAW_LOG(LogEditor, Error, "Cannot initialize the editor UI.");
            Shutdown();

            return false;
        }

        if (GetProject() != nullptr) {
            const Core::FString& Startup{GetProject()->GetStartupScene()};

            Core::LoadingStatus::BeginStage("Loading startup scene...", 0.82f);
            MACAW_LOG(LogEditor, Log, "Loading editor startup scene '{}'.", Startup);

            if (!GetEditorSubsystem<Editor::ULevelEditorSubsystem>()->LoadLevel(Core::FilePath::FromUtf8(Startup))) {
                MACAW_LOG(LogEditor, Error, "Cannot load editor startup scene '{}'.", Startup);
                Shutdown();

                return false;
            }
        }

        SynchronizeWorld();
        MACAW_LOG(LogEditor, Log, "Editor initialized.");

        return true;
    }

    /**
     * @brief 안전한 엔진 경계에서 UI, 편집 상태와 월드를 역순으로 정리합니다.
     */
    void Editor::UEditorEngine::Shutdown() {
        if (IsDispatching()) {
            Engine::UEngine::Shutdown();

            return;
        }

        mPlaySession.Stop(true);

        if (mPlaySession.IsActive()) {
            return;
        }

        mUI->Shutdown();
        mEditorSubsystems.Deinitialize();
        mViewport.Shutdown();
        mContext.Reset();
        Engine::UEngine::Shutdown();
    }

    /**
     * @brief UI 입력, 월드 실행과 렌더 동기화를 순서대로 진행합니다.
     */
    bool Editor::UEditorEngine::TickFrame(Core::FTime DeltaTime) {
        if (IsDispatching()) {
            return false;
        }

        mPlaySession.Update();

        const bool HasUI{mUI->BeginFrame(DeltaTime.GetBase())};

        mPlaySession.Update();
        mPlaySession.TickListenServer(false, DeltaTime.GetBase());
        Engine::UEngine::Tick(DeltaTime, !mPlaySession.IsActive());
        mPlaySession.TickListenServer(true, DeltaTime.GetBase());
        mPlaySession.Update();
        SynchronizeWorld();

        return HasUI && mUI->EndFrame(DeltaTime.GetBase());
    }

    /**
     * @brief 에디터 엔진이 소유한 PIE 실행 세션의 주소를 반환합니다.
     */
    Editor::FPlayInEditorSession* Editor::UEditorEngine::GetPlaySession() {
        return &mPlaySession;
    }

    /**
     * @brief 공유 편집 컨텍스트의 비소유 주소를 반환합니다.
     */
    Editor::FEditorContext* Editor::UEditorEngine::GetEditorContext() {
        return &mContext;
    }

    /**
     * @brief 에디터 뷰포트 클라이언트를 반환합니다.
     */
    Editor::FEditorViewportClient* Editor::UEditorEngine::GetViewportClient() {
        return mViewport.GetClient();
    }

    /**
     * @brief 독립 뷰포트가 소유한 렌더 타깃을 반환합니다.
     */
    Engine::FRenderTarget* Editor::UEditorEngine::GetViewportTarget() const {
        return mViewport.GetRenderTarget();
    }

    /**
     * @brief 에디터에서 프로그램 종료를 요청했는지 검사합니다.
     */
    bool Editor::UEditorEngine::WantsExit() const {
        return mUI->WantsExit();
    }

    /**
     * @brief 엔진이 소유한 기본 독립 에디터 뷰포트의 비소유 주소를 반환합니다.
     */
    Editor::FEditorViewport* Editor::UEditorEngine::GetEditorViewport() {
        return &mViewport;
    }

}
