#include "GameRuntime.h"
#include "Network/FServerSession.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/FEditorPlayChannel.h"
#include "Core/FilePath.h"
#include "Core/Log/Log.h"
#include "Core/Log/OutputDeviceRedirector.h"
#include "Core/Stats.h"
#include "Engine/Engine.h"
#include "Engine/FProject.h"
#include "Engine/FWorldContext.h"
#include "Engine/UWorld.h"

#include <Windows.h>
#include <objbase.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <iostream>
#include <syncstream>
#include <thread>

namespace {

    DEFINE_LOG_CATEGORY_STATIC(LogServer, Log, All);

    std::atomic<bool> StopRequested{};

    class FConsoleOutputDevice final : public Core::FOutputDevice {
    public:
        void Serialize(const Core::FLogRecord& Record) override;
    };

    void FConsoleOutputDevice::Serialize(const Core::FLogRecord& Record) {
        std::osyncstream{std::clog} << Record.ToString() << std::endl;
    }

    BOOL WINAPI HandleConsoleControl(DWORD Event) {
        if (Event != CTRL_C_EVENT && Event != CTRL_BREAK_EVENT) {
            return FALSE;
        }

        StopRequested.store(true);
        return TRUE;
    }

    int ReportFailure(const Core::FString& Error) {
        MACAW_LOG(LogServer, Error, "{}", Error);
        return 1;
    }

    int TickServer(Engine::UEngine& Engine, Game::FServerSession& Session, Core::FEditorPlayChannel& EditorChannel) {
        using FClock = std::chrono::steady_clock;
        constexpr int TickRate{Game::PawnSnapshotRate};
        constexpr float MaxDeltaTime{Game::PlayerMoveStep * Game::MaxPlayerMoveStepsPerFrame};
        constexpr auto TickInterval{std::chrono::duration_cast<FClock::duration>(Game::PawnSnapshotInterval)};
        auto NextTick{FClock::now()};
        auto LastTick{NextTick - TickInterval};
        auto NextSnapshot{NextTick};
        MACAW_LOG(LogServer, Log, "Dedicated server running at {} Hz.", TickRate);

        for (;;) {
            std::this_thread::sleep_until(NextTick);
            if (StopRequested.load() || EditorChannel.IsStopRequested()) {
                break;
            }

            const auto TickStart{FClock::now()};
            const Core::FTime DeltaTime{Core::FTime::FromBase(std::min(std::chrono::duration<float>{TickStart - LastTick}.count(), MaxDeltaTime))};
            LastTick = TickStart;

            const Core::FScopedStatFrame StatFrame{};
            Core::FString NetworkError{};
            if (!Session.Tick(DeltaTime.GetBase(), NetworkError)) {
                return ReportFailure(NetworkError);
            }
            Engine.Tick(DeltaTime, false);
            if (!Session.ReplicatePawns(NetworkError)) {
                return ReportFailure(NetworkError);
            }

            Engine::FWorldHandle Replacement{};
            Core::FString TransitionError{};
            Engine.ProcessSceneTransition(Engine.GetWorldHandle(), Replacement, TransitionError, false);

            const Engine::UWorld* World{Engine.GetWorld()};
            if (World == nullptr || (!TransitionError.empty() && World->GetPlayState() == Engine::EWorldPlayState::Stopped)) {
                return ReportFailure(TransitionError.empty() ? "The dedicated server lost its game world" : TransitionError);
            }
            if (!TransitionError.empty()) {
                MACAW_LOG(LogServer, Warning, "Server scene transition failed. {}", TransitionError);
            }
            if (World->GetPlayState() == Engine::EWorldPlayState::Stopped) {
                break;
            }

            const auto Now{FClock::now()};
            if (EditorChannel.GetPort() != 0 && Now >= NextSnapshot) {
                Game::PublishEditorWorld(EditorChannel, *World, Engine.GetWorldContext()->GetTransitionState().mCurrentScenePath);
                NextSnapshot = Now + std::chrono::milliseconds{100};
            }
            NextTick = std::max(NextTick + TickInterval, Now);
        }

        const Engine::UWorld* World{Engine.GetWorld()};
        MACAW_LOG(LogServer, Log, "Dedicated server stopping at world tick {}.", World != nullptr ? World->GetTickCount() : 0);
        return 0;
    }

    int RunServer(const Game::FLaunchOptions& Options) {
        Core::FEditorPlayChannel EditorChannel{};
        if (Options.mEditorSession.IsValid() && !EditorChannel.Open(Options.mEditorSession)) {
            return ReportFailure("Cannot open the editor multiplayer channel");
        }

        Game::RegisterRuntimeTypes();

        Engine::FProject Project{};
        Core::FString Error{};
        MACAW_LOG(LogServer, Log, "Opening game project '{}'.", Core::FilePath::ToGenericUtf8(Options.mProjectFile));
        if (!Project.Open(Options.mProjectFile, Error)) {
            return ReportFailure(Error);
        }

        Engine::UEngine Engine{};
        Engine.SetProject(&Project);
        if (!Engine.Initialize()) {
            return ReportFailure("Cannot initialize the dedicated server engine");
        }
        const Core::FString Scene{Options.mMap.empty() ? Project.ResolveMultiplayerScene({}) : Options.mMap};
        if (!Game::LoadRuntimeWorld(Engine, Project, Scene, Engine::ENetMode::DedicatedServer, Error)) {
            return ReportFailure(Error);
        }
        if (!Engine.GetWorld()->BeginPlay()) {
            return ReportFailure("Cannot start the dedicated server world");
        }

        Game::FServerSession Session{Engine, Project};
        if (!Session.Listen(Options, Error)) {
            return ReportFailure(Error);
        }

        MACAW_LOG(LogServer, Log, "Game world started from '{}'.", Scene);
        EditorChannel.PublishPort(Session.GetListenPort());
        return TickServer(Engine, Session, EditorChannel);
    }

}

int wmain(int ArgumentCount, wchar_t** Arguments) {
    Core::ErrorHandler::Initialize();
    Core::FOutputDeviceRedirector::Get()->AddOutputDevice(std::make_shared<FConsoleOutputDevice>());

    Game::FLaunchOptions Options{};
    if (!Game::ParseLaunchOptions(ArgumentCount, Arguments, true, Options)) {
        return ReportFailure("Usage: MacawServer.exe [--project Project.mproject] [--listen IPv4[:port]] [--map Maps/Scene.masset]");
    }

    const HRESULT ComResult{CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)};
    if (FAILED(ComResult)) {
        return ReportFailure("Cannot initialize COM for the dedicated server");
    }

    SetConsoleCtrlHandler(HandleConsoleControl, TRUE);
    const int Result{RunServer(Options)};
    SetConsoleCtrlHandler(HandleConsoleControl, FALSE);
    CoUninitialize();
    return Result;
}
