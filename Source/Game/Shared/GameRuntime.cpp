#include "GameRuntime.h"
#include "GameReflection.h"
#include "PhysicsRuntimeReflection.h"
#include "Asset/FAssetManager.h"
#include "Core/FilePath.h"
#include "Core/Log/Log.h"
#include "Engine/Engine.h"
#include "Engine/FProject.h"
#include "Engine/FWorldContext.h"
#include "Engine/SceneSerializer.h"
#include "Engine/UWorld.h"
#include "Engine/WorldPartition/FCellSerializer.h"

#include <Windows.h>
#include <string_view>

namespace Game {

    DEFINE_LOG_CATEGORY_STATIC(LogGameRuntime, Log, All);

    std::filesystem::path ResolveProjectFile(int ArgumentCount, wchar_t* const* Arguments) {
        if (ArgumentCount > 1) {
            std::filesystem::path ProjectFile{};
            for (int Index{1}; Index < ArgumentCount; ++Index) {
                if (std::wstring_view{Arguments[Index]} != L"--project" || Index + 1 >= ArgumentCount) {
                    return {};
                }

                ProjectFile = Arguments[++Index];
            }

            return ProjectFile;
        }

        Core::TStaticArray<wchar_t, 32768> Executable{};
        const DWORD Length{GetModuleFileNameW(nullptr, Executable.data(), static_cast<DWORD>(Executable.size()))};
        if (Length == 0 || Length >= Executable.size()) {
            return {};
        }

        return std::filesystem::path{Executable.data()}.parent_path() / "Game.mproject";
    }

    void RegisterRuntimeTypes() {
        PhysicsRuntime::ReflectionModules::RegisterPhysicsRuntimeTypes();
        Game::ReflectionModules::RegisterGameTypes();
    }

    bool LoadStartupWorld(Engine::UEngine& Engine, const Engine::FProject& Project, Engine::ENetMode NetMode, Core::FString& Error) {
        const Core::FString& Startup{Project.GetStartupScene()};
        MACAW_LOG(LogGameRuntime, Log, "Loading game startup scene '{}'.", Startup);

        Asset::FAssetManager* Assets{Project.GetAssets()};
        const std::filesystem::path ScenePath{Assets->ResolvePath(Core::FilePath::FromUtf8(Startup), Error)};
        if (ScenePath.empty()) {
            return false;
        }

        std::unique_ptr<Engine::FWorldContext> Context{};
        bool HandledPartition{};
        if (!Engine::FCellSerializer::TryLoadPartitionedScene(ScenePath, Assets, Engine::EWorldType::Game, false, Context, HandledPartition, Error) && !HandledPartition) {
            Context = Engine::FSceneSerializer::Load(ScenePath, Error, Assets, Engine::EWorldType::Game);
        }
        if (Context == nullptr) {
            return false;
        }

        if (NetMode == Engine::ENetMode::Standalone && Context->GetWorld()->GetActiveCamera() == nullptr) {
            Error = "The startup scene requires an active world camera. Set one in the editor and save the scene.";
            return false;
        }

        Context->GetTransitionState().mCurrentScenePath = Startup;
        if (!Context->SetNetMode(NetMode) || !Engine.ReplaceWorld(std::move(Context))) {
            Error = "Cannot load the startup world";
            return false;
        }

        return true;
    }

}
