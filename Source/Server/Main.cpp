#include "GameRuntime.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/FilePath.h"
#include "Core/Log/Log.h"
#include "Core/Log/OutputDeviceRedirector.h"
#include "Core/Stats.h"
#include "Engine/Engine.h"
#include "Engine/FProject.h"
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

    int TickServer(Engine::UEngine& Engine) {
        using FClock = std::chrono::steady_clock;
        constexpr int TickRate{30};
        constexpr Core::FTime DeltaTime{Core::FTime::FromBase(1.0f / TickRate)};
        constexpr auto TickInterval{std::chrono::duration_cast<FClock::duration>(std::chrono::duration<double>{1.0 / TickRate})};
        auto NextTick{FClock::now()};
        MACAW_LOG(LogServer, Log, "Dedicated server running at {} Hz.", TickRate);

        for (;;) {
            std::this_thread::sleep_until(NextTick);
            if (StopRequested.load()) {
                break;
            }

            const Core::FScopedStatFrame StatFrame{};
            Engine.Tick(DeltaTime, false);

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

            NextTick = std::max(NextTick + TickInterval, FClock::now());
        }

        const Engine::UWorld* World{Engine.GetWorld()};
        MACAW_LOG(LogServer, Log, "Dedicated server stopping at world tick {}.", World != nullptr ? World->GetTickCount() : 0);
        return 0;
    }

    int RunServer(const std::filesystem::path& ProjectFile) {
        Game::RegisterRuntimeTypes();

        Engine::FProject Project{};
        Core::FString Error{};
        MACAW_LOG(LogServer, Log, "Opening game project '{}'.", Core::FilePath::ToGenericUtf8(ProjectFile));
        if (!Project.Open(ProjectFile, Error)) {
            return ReportFailure(Error);
        }

        Engine::UEngine Engine{};
        Engine.SetProject(&Project);
        if (!Engine.Initialize()) {
            return ReportFailure("Cannot initialize the dedicated server engine");
        }
        if (!Game::LoadStartupWorld(Engine, Project, Engine::ENetMode::DedicatedServer, Error)) {
            return ReportFailure(Error);
        }
        if (!Engine.GetWorld()->BeginPlay()) {
            return ReportFailure("Cannot start the dedicated server world");
        }

        MACAW_LOG(LogServer, Log, "Game world started from '{}'.", Project.GetStartupScene());
        return TickServer(Engine);
    }

}

int wmain(int ArgumentCount, wchar_t** Arguments) {
    Core::ErrorHandler::Initialize();
    Core::FOutputDeviceRedirector::Get()->AddOutputDevice(std::make_shared<FConsoleOutputDevice>());

    const std::filesystem::path ProjectFile{Game::ResolveProjectFile(ArgumentCount, Arguments)};
    if (ProjectFile.empty()) {
        return ReportFailure("Usage: MacawServer.exe [--project Project.mproject]");
    }

    const HRESULT ComResult{CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)};
    if (FAILED(ComResult)) {
        return ReportFailure("Cannot initialize COM for the dedicated server");
    }

    SetConsoleCtrlHandler(HandleConsoleControl, TRUE);
    const int Result{RunServer(ProjectFile)};
    SetConsoleCtrlHandler(HandleConsoleControl, FALSE);
    CoUninitialize();
    return Result;
}
