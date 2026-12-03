#pragma once

#include "Core/Guid.h"
#include "Engine/ENetMode.h"

#include <filesystem>

namespace Engine {
    class FProject;
    class UEngine;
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
    bool LoadRuntimeWorld(Engine::UEngine& Engine, const Engine::FProject& Project, const Core::FString& Scene, Engine::ENetMode NetMode, Core::FString& Error);

}
