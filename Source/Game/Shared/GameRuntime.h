#pragma once

#include "Core/Guid.h"
#include "Engine/ENetMode.h"
#include "Engine/EWorldType.h"

#include <filesystem>
#include <memory>

namespace Core {
    class FEditorPlayChannel;
}

namespace Engine {
    class FProject;
    class FWorldContext;
    class UEngine;
    class UWorld;
}

namespace Game {

    inline constexpr std::uint16_t DefaultNetPort{7777};

    struct FLaunchOptions {
        std::filesystem::path mProjectFile{};
        Core::FString mHost{};
        Core::FString mMap{};
        Core::FGuid mEditorSession{Core::FGuid::Null()};
        std::uint16_t mPort{Game::DefaultNetPort};
    };

    bool ParseLaunchOptions(int ArgumentCount, wchar_t* const* Arguments, bool DedicatedServer, Game::FLaunchOptions& Options);
    void RegisterRuntimeTypes();
    std::unique_ptr<Engine::FWorldContext> LoadRuntimeWorldContext(const Engine::FProject& Project, const Core::FString& Scene, Engine::EWorldType WorldType, Engine::ENetMode NetMode, Core::FString& Error);
    bool LoadRuntimeWorld(Engine::UEngine& Engine, const Engine::FProject& Project, const Core::FString& Scene, Engine::ENetMode NetMode, Core::FString& Error);
    void PublishEditorWorld(Core::FEditorPlayChannel& Channel, const Engine::UWorld& World, std::string_view Scene);

}
