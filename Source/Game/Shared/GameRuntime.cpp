#include "GameRuntime.h"
#include "GameReflection.h"
#include "PhysicsRuntimeReflection.h"
#include "Asset/FAssetManager.h"
#include "Core/FEditorPlayChannel.h"
#include "Core/FilePath.h"
#include "Core/Log/Log.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/UClass.h"
#include "Engine/ACharacter.h"
#include "Engine/APawn.h"
#include "Engine/Component/UCharacterMovementComponent.h"
#include "Engine/Component/UShapeComponent.h"
#include "Engine/Engine.h"
#include "Engine/FProject.h"
#include "Engine/FPrimitiveDrawInterface.h"
#include "Engine/FWorldContext.h"
#include "Engine/SceneSerializer.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"
#include "Engine/WorldPartition/FCellSerializer.h"

#include <Windows.h>
#include <algorithm>
#include <charconv>
#include <string_view>

namespace Game {

    DEFINE_LOG_CATEGORY_STATIC(LogGameRuntime, Log, All);

    namespace {
        void CopyDisplayName(std::string_view Text, std::span<char> Destination) {
            std::size_t Count{std::min(Text.size(), Destination.size() - 1)};
            while (Count < Text.size() && Count > 0 && (static_cast<unsigned char>(Text[Count]) & 0xc0) == 0x80) {
                --Count;
            }
            std::copy_n(Text.begin(), Count, Destination.begin());
        }

    }

    bool ParseNetworkEndpoint(std::string_view Text, Core::FString& Host, std::uint16_t& Port) {
        const std::size_t Separator{Text.find(':')};
        if (Text.empty() || Separator == 0 || Text.find_first_of(" \t\r\n") != std::string_view::npos || Text.find('\0') != std::string_view::npos) {
            return false;
        }

        std::uint16_t EndpointPort{Game::DefaultNetPort};
        if (Separator != std::string_view::npos) {
            const char* End{Text.data() + Text.size()};
            const auto Parsed{std::from_chars(Text.data() + Separator + 1, End, EndpointPort)};
            if (Parsed.ec != std::errc{} || Parsed.ptr != End || EndpointPort == 0) {
                return false;
            }
        }
        Host = Text.substr(0, Separator);
        Port = EndpointPort;
        return true;
    }

    bool ParseLaunchOptions(int ArgumentCount, wchar_t* const* Arguments, bool DedicatedServer, Game::FLaunchOptions& Options) {
        Options = {};
        if (DedicatedServer) {
            Options.mHost = "127.0.0.1";
        }
        const std::wstring_view EndpointFlag{DedicatedServer ? L"--listen" : L"--connect"};
        for (int Index{1}; Index < ArgumentCount; ++Index) {
            const std::wstring_view Flag{Arguments[Index]};
            if (Index + 1 >= ArgumentCount || Arguments[Index + 1][0] == L'\0') {
                return false;
            }
            const std::filesystem::path Value{Arguments[++Index]};
            if (Flag == L"--project") {
                Options.mProjectFile = Value;
            } else if (DedicatedServer && Flag == L"--map") {
                Options.mMap = Core::FilePath::ToGenericUtf8(Value);
            } else if (Flag == L"--editor-session") {
                if (!Core::FGuid::Parse(Core::FilePath::ToUtf8(Value), Options.mEditorSession) || !Options.mEditorSession.IsValid()) {
                    return false;
                }
            } else if (Flag == L"--editor-room-flow" && Value == L"1") {
                Options.mEditorRoomFlow = true;
            } else if (Flag != EndpointFlag || !ParseNetworkEndpoint(Core::FilePath::ToUtf8(Value), Options.mHost, Options.mPort)) {
                return false;
            }
        }

        if (Options.mProjectFile.empty()) {
            Core::TStaticArray<wchar_t, 32768> Executable{};
            const DWORD Length{GetModuleFileNameW(nullptr, Executable.data(), static_cast<DWORD>(Executable.size()))};
            if (Length == 0 || Length >= Executable.size()) {
                return false;
            }
            Options.mProjectFile = std::filesystem::path{Executable.data()}.parent_path() / "Game.mproject";
        }
        if (Options.mEditorRoomFlow && (!Options.mEditorSession.IsValid() || Options.mHost.empty())) {
            return false;
        }
        if (DedicatedServer && Options.mEditorSession.IsValid()) {
            Options.mHost = "127.0.0.1";
            Options.mPort = 0;
        }
        return true;
    }

    void RegisterRuntimeTypes() {
        PhysicsRuntime::ReflectionModules::RegisterPhysicsRuntimeTypes();
        Game::ReflectionModules::RegisterGameTypes();
    }

    std::unique_ptr<Engine::FWorldContext> LoadRuntimeWorldContext(const Engine::FProject& Project, const Core::FString& Scene, Engine::EWorldType WorldType, Engine::ENetMode NetMode, Core::FString& Error) {
        MACAW_LOG(LogGameRuntime, Log, "Loading game scene '{}'.", Scene);

        Asset::FAssetManager* Assets{Project.GetAssets()};
        const std::filesystem::path ScenePath{Assets->ResolvePath(Core::FilePath::FromUtf8(Scene), Error)};
        if (ScenePath.empty()) {
            return nullptr;
        }

        std::unique_ptr<Engine::FWorldContext> Context{};
        bool HandledPartition{};
        if (!Engine::FCellSerializer::TryLoadPartitionedScene(ScenePath, Assets, WorldType, false, Context, HandledPartition, Error) && !HandledPartition) {
            Context = Engine::FSceneSerializer::Load(ScenePath, Error, Assets, WorldType);
        }
        if (Context == nullptr) {
            return nullptr;
        }

        if (NetMode == Engine::ENetMode::Standalone && Context->GetWorld()->GetActiveCamera() == nullptr) {
            Error = "The startup scene requires an active world camera. Set one in the editor and save the scene.";
            return nullptr;
        }

        Context->GetTransitionState().mCurrentScenePath = Scene;
        if (!Context->SetNetMode(NetMode)) {
            Error = "Cannot initialize the startup world network mode";
            return nullptr;
        }
        return Context;
    }

    bool LoadRuntimeWorld(Engine::UEngine& Engine, const Engine::FProject& Project, const Core::FString& Scene, Engine::ENetMode NetMode, Core::FString& Error) {
        auto Context{LoadRuntimeWorldContext(Project, Scene, Engine::EWorldType::Game, NetMode, Error)};
        if (Context == nullptr) {
            return false;
        }
        if (!Engine.ReplaceWorld(std::move(Context))) {
            Error = "Cannot load the startup world";
            return false;
        }

        return true;
    }

    Engine::UCharacterMovementComponent* FindNetworkCharacterMovement(const Engine::APawn* Pawn) {
        const auto* Character{CoreUObject::Cast<Engine::ACharacter>(Pawn)};
        auto* Movement{Character != nullptr ? Character->GetCharacterMovement() : nullptr};
        return Movement != nullptr && Movement->GetUpdatedComponent() != nullptr && Movement->GetUpdatedComponent() == Pawn->GetRootComponent() ? Movement : nullptr;
    }

    void PublishEditorWorld(Core::FEditorPlayChannel& Channel, const Engine::UWorld& World, std::string_view Scene) {
        Core::FEditorPlayChannel::FWorldSnapshot Snapshot{};
        Snapshot.mWorldTick = World.GetTickCount();
        CopyDisplayName(Scene, Snapshot.mScene);
        const bool CollectDebug{Channel.IsDebugDrawingEnabled()};
        Engine::FPrimitiveDrawInterface Draw{};
        for (const auto* Level : World.GetActiveLevels()) {
            for (const auto& Actor : Level->GetActors()) {
                if (Actor->IsPendingDestroy()) {
                    continue;
                }

                if (Snapshot.mActors.size() < Core::FEditorPlayChannel::GetMaxActorCount()) {
                    auto& State{Snapshot.mActors.emplace_back()};
                    State.mId = Actor->GetGuid();
                    State.mTransform = Actor->GetActorTransform();
                    CopyDisplayName(Actor->GetName(), State.mName);
                    CopyDisplayName(Actor->GetClass()->GetName(), State.mClassName);
                } else {
                    Snapshot.mActorsTruncated = true;
                }

                if (CollectDebug && CoreUObject::Cast<Engine::APawn>(Actor.get()) != nullptr && Snapshot.mLines.size() < Core::FEditorPlayChannel::GetMaxLineCount()) {
                    for (const auto& Component : Actor->GetComponents()) {
                        if (const auto* Shape{CoreUObject::Cast<Engine::UShapeComponent>(Component.get())}; Shape != nullptr && Shape->GetCollisionEnabled() != PhysicsRuntime::ECollisionEnabled::NoCollision) {
                            Shape->DrawCollision(Draw, Shape->GetShapeColor(), 1.0f);
                        }
                    }
                    const FVector Center{Actor->GetActorLocation()};
                    Draw.DrawLine(Center - FVector{0.3f, 0.0f, 0.0f}, Center + FVector{0.3f, 0.0f, 0.0f}, {});
                    Draw.DrawLine(Center - FVector{0.0f, 0.3f, 0.0f}, Center + FVector{0.0f, 0.3f, 0.0f}, {});
                    for (const auto& Line : Draw.GetLines()) {
                        if (Snapshot.mLines.size() >= Core::FEditorPlayChannel::GetMaxLineCount()) {
                            break;
                        }
                        Snapshot.mLines.push_back({Line.mStart, Line.mEnd});
                    }
                    Draw.Clear();
                }
            }
        }
        Channel.PublishWorld(Snapshot);
    }

}
