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
    class APawn;
    class FProject;
    class FWorldContext;
    class UCharacterMovementComponent;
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
        bool mEditorRoomFlow{};
    };

    bool ParseLaunchOptions(int ArgumentCount, wchar_t* const* Arguments, bool DedicatedServer, Game::FLaunchOptions& Options);
    bool ParseNetworkEndpoint(std::string_view Text, Core::FString& Host, std::uint16_t& Port);
    void RegisterRuntimeTypes();
    std::unique_ptr<Engine::FWorldContext> LoadRuntimeWorldContext(const Engine::FProject& Project, const Core::FString& Scene, Engine::EWorldType WorldType, Engine::ENetMode NetMode, Core::FString& Error);
    bool LoadRuntimeWorld(Engine::UEngine& Engine, const Engine::FProject& Project, const Core::FString& Scene, Engine::ENetMode NetMode, Core::FString& Error);
    Engine::UCharacterMovementComponent* FindNetworkCharacterMovement(const Engine::APawn* Pawn);
    void PublishEditorWorld(Core::FEditorPlayChannel& Channel, const Engine::UWorld& World, std::string_view Scene);

}
