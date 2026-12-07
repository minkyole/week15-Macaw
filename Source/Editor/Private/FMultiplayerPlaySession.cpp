#include <winsock2.h>
#include <ws2tcpip.h>
#include <Windows.h>

#include "FMultiplayerPlaySession.h"
#include "Core/FilePath.h"
#include "Editor/FEditorContext.h"
#include "GameRuntime.h"

#include <format>

namespace Editor {

    namespace {
        constexpr std::chrono::seconds StartupTimeout{60};
        constexpr std::chrono::seconds ShutdownTimeout{3};
        constexpr std::wstring_view ServerExecutable{L"ServerRuntime/MacawServer.exe"};
        constexpr std::wstring_view GameExecutable{L"GameRuntime/MacawGame.exe"};

        bool IsRunning(HANDLE Process) {
            return WaitForSingleObject(Process, 0) == WAIT_TIMEOUT;
        }

        Core::FString GetProcessExitMessage(std::string_view ProcessName, HANDLE Process) {
            DWORD ExitCode{};
            GetExitCodeProcess(Process, &ExitCode);
            return std::format("{} exited with code {}. See the project Log directory.", ProcessName, ExitCode);
        }
    }

    FMultiplayerPlaySession::FMultiplayerPlaySession() = default;

    FMultiplayerPlaySession::~FMultiplayerPlaySession() {
        Stop(true);
    }

    bool FMultiplayerPlaySession::Start(const std::filesystem::path& Project, const Core::FString& Scene, Uint32 ClientCount, bool DebugDrawing, std::uint16_t ListenPort, Core::FString& Error, bool RoomServer) {
        const bool DedicatedServer{ListenPort == 0};
        if (!Prepare(Project, ClientCount, DedicatedServer, Error)) {
            return false;
        }

        mRoomServer = RoomServer;
        mChannel.SetDebugDrawingEnabled(DebugDrawing);
        if (DedicatedServer) {
            std::wstring Arguments{L" --map \"" + Core::FilePath::FromUtf8(Scene).wstring() + L"\" --editor-session " + Core::FilePath::FromUtf8(mSessionId.ToString()).wstring()};
            if (mRoomServer) {
                Arguments += L" --editor-room-flow 1";
            }
            mServer = Launch(mRuntimeDirectory / ServerExecutable, Arguments, true, Error);
            if (mServer == nullptr) {
                Reset();
                return false;
            }
        } else {
            mChannel.PublishPort(ListenPort);
        }

        mPhase = EPhase::Starting;
        mDeadline = std::chrono::steady_clock::now() + StartupTimeout;
        return true;
    }

    bool FMultiplayerPlaySession::StartRemote(const std::filesystem::path& Project, const Core::FString& ServerAddress, std::uint16_t Port, Uint32 ClientCount, Core::FString& Error) {
        constexpr std::string_view Whitespace{" \t\r\n"};
        constexpr std::string_view TcpScheme{"tcp://"};
        std::string_view Endpoint{ServerAddress};
        const std::size_t First{Endpoint.find_first_not_of(Whitespace)};
        if (First != std::string_view::npos) {
            Endpoint = Endpoint.substr(First, Endpoint.find_last_not_of(Whitespace) - First + 1);
        }
        if (Endpoint.starts_with(TcpScheme)) {
            Endpoint.remove_prefix(TcpScheme.size());
        }

        Core::FString Host{};
        std::uint16_t EndpointPort{};
        if (!Game::ParseNetworkEndpoint(Endpoint, Host, EndpointPort) || Host.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-") != Core::FString::npos) {
            Error = "Enter a valid server address in Play > Connect to Server, such as 192.168.0.20 or tcp://host:port.";
            return false;
        }

        IN_ADDR Address{};
        const bool NumericHost{Host.find_first_not_of("0123456789.") == Core::FString::npos};
        if (NumericHost && (InetPtonA(AF_INET, Host.c_str(), &Address) != 1 || Address.s_addr == 0)) {
            Error = "Enter a valid IPv4 address in Play > Connect to Server.";
            return false;
        }
        if (Endpoint.find(':') == std::string_view::npos) {
            EndpointPort = Port;
        }

        if (!Prepare(Project, ClientCount, false, Error)) {
            return false;
        }

        mRemoteEndpoint = std::format("{}:{}", Host, EndpointPort);
        if (!LaunchClients(mRemoteEndpoint, Error)) {
            Reset();
            return false;
        }

        return true;
    }

    bool FMultiplayerPlaySession::Prepare(const std::filesystem::path& Project, Uint32 ClientCount, bool DedicatedServer, Core::FString& Error) {
        if (IsActive() || (DedicatedServer && ClientCount == 0)) {
            return false;
        }

        Core::TStaticArray<wchar_t, 32768> Executable{};
        const DWORD Length{GetModuleFileNameW(nullptr, Executable.data(), static_cast<DWORD>(Executable.size()))};
        if (Length == 0 || Length >= Executable.size()) {
            Error = "Cannot locate the editor runtime directory.";
            return false;
        }

        const auto Runtime{std::filesystem::path{Executable.data()}.parent_path()};
        std::error_code Code{};
        if ((ClientCount != 0 && !std::filesystem::is_regular_file(Runtime / GameExecutable, Code)) || (DedicatedServer && !std::filesystem::is_regular_file(Runtime / ServerExecutable, Code))) {
            Error = DedicatedServer ? "Both MacawServer and MacawGame must be built in the editor's configuration." : "MacawGame must be built in the editor's configuration.";
            return false;
        }

        mSessionId = Core::FGuid{};
        mJob = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits{};
        Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (mJob == nullptr || !SetInformationJobObject(mJob, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)) || !mChannel.Create(mSessionId)) {
            Error = "Cannot create an isolated multiplayer test session.";
            Reset();
            return false;
        }

        mProject = Project;
        mRuntimeDirectory = Runtime;
        mClientCount = ClientCount;
        return true;
    }

    void FMultiplayerPlaySession::Stop(bool Wait) {
        if (mPhase == EPhase::Idle) {
            return;
        }

        if (mServer == nullptr && mRemoteEndpoint.empty()) {
            Reset();
            return;
        }

        if (mPhase != EPhase::Stopping) {
            mChannel.RequestStop();
            mWorldSnapshot = {};
            mPhase = EPhase::Stopping;
            mDeadline = std::chrono::steady_clock::now() + ShutdownTimeout;
        }
        if (Wait) {
            if (mServer != nullptr) {
                WaitForSingleObject(mServer, 1000);
            } else if (!mClients.empty()) {
                WaitForMultipleObjects(static_cast<DWORD>(mClients.size()), mClients.data(), TRUE, 1000);
            }
            Reset();
        }
    }

    void FMultiplayerPlaySession::Update(Editor::FEditorContext& Context) {
        if (!IsActive()) {
            return;
        }

        const bool ServerRunning{mServer == nullptr || IsRunning(mServer)};
        const auto Now{std::chrono::steady_clock::now()};
        for (auto Position{mClients.begin()}; Position != mClients.end();) {
            const HANDLE Client{*Position};
            if (IsRunning(Client)) {
                ++Position;
            } else {
                DWORD ExitCode{};
                if (mPhase != EPhase::Stopping && GetExitCodeProcess(Client, &ExitCode) && ExitCode != 0) {
                    Context.AddLog(GetProcessExitMessage("Multiplayer client", Client));
                }
                CloseHandle(Client);
                Position = mClients.erase(Position);
            }
        }

        if (mPhase == EPhase::Stopping) {
            if (((mServer == nullptr || !ServerRunning) && mClients.empty()) || Now >= mDeadline) {
                Reset();
                Context.AddLog("Multiplayer play stopped");
            }
            return;
        }
        if (!ServerRunning) {
            Context.AddLog(GetProcessExitMessage("Multiplayer server", mServer));
            Reset();
            return;
        }
        mChannel.ReadWorld(mWorldSnapshot);
        if (mPhase == EPhase::Running) {
            if (mClients.empty() && (mServer != nullptr || !mRemoteEndpoint.empty())) {
                Stop();
            }
            return;
        }

        const auto Port{mChannel.GetPort()};
        if (Port == 0) {
            if (Now >= mDeadline) {
                Context.AddLog("Multiplayer server did not become ready. See the project Log directory.");
                Stop();
            }
            return;
        }

        const Core::FString Endpoint{std::format("127.0.0.1:{}", Port)};
        Core::FString Error{};
        if (!LaunchClients(Endpoint, Error)) {
            Context.AddLog(Error);
            Stop();
            return;
        }

        Context.AddLog(std::format("Multiplayer play launched {} client(s) on {}", mClients.size(), Endpoint));
    }

    bool FMultiplayerPlaySession::LaunchClients(const Core::FString& Endpoint, Core::FString& Error) {
        std::wstring Arguments{std::format(L" --connect {} --editor-session {}", Core::FilePath::FromUtf8(Endpoint).wstring(), Core::FilePath::FromUtf8(mSessionId.ToString()).wstring())};
        if (mRoomServer) {
            Arguments += L" --editor-room-flow 1";
        }
        const auto Executable{mRuntimeDirectory / GameExecutable};
        for (Uint32 Index{}; Index < mClientCount; ++Index) {
            const HANDLE Client{Launch(Executable, Arguments, false, Error)};
            if (Client == nullptr) {
                return false;
            }
            mClients.push_back(Client);
        }

        mPhase = EPhase::Running;
        return true;
    }

    bool FMultiplayerPlaySession::IsActive() const {
        return mPhase != EPhase::Idle;
    }

    Core::FString FMultiplayerPlaySession::GetStatus() const {
        switch (mPhase) {
        case EPhase::Starting:
            return mRoomServer ? "Starting local room server" : (mServer != nullptr ? "Starting dedicated server" : "Starting listen server clients");
        case EPhase::Running: {
            if (!mRemoteEndpoint.empty()) {
                return std::format("Remote Server {} ({} clients)", mRemoteEndpoint, mClients.size());
            }
            const char* ServerMode{mRoomServer ? "Local Room Server" : (mServer != nullptr ? "Dedicated Server" : "Listen Server")};
            return std::format("{} ({} clients)", ServerMode, mClients.size());
        }
        case EPhase::Stopping:
            return "Stopping multiplayer";
        case EPhase::Idle:
            return {};
        }
        return {};
    }

    const Core::FEditorPlayChannel::FWorldSnapshot& FMultiplayerPlaySession::GetServerWorld() const {
        return mWorldSnapshot;
    }

    void FMultiplayerPlaySession::PublishServerWorld(const Engine::UWorld& World, std::string_view Scene) {
        const auto Now{std::chrono::steady_clock::now()};
        if (Now >= mNextSnapshot) {
            Game::PublishEditorWorld(mChannel, World, Scene);
            mNextSnapshot = Now + std::chrono::milliseconds{100};
        }
    }

    void FMultiplayerPlaySession::SetDebugDrawing(bool Enabled) {
        mChannel.SetDebugDrawingEnabled(Enabled);
    }

    void* FMultiplayerPlaySession::Launch(const std::filesystem::path& Executable, const std::wstring& Arguments, bool Server, Core::FString& Error) {
        const auto Directory{mProject.parent_path()};
        std::wstring CommandLine{L"\"" + Executable.wstring() + L"\" --project \"" + mProject.wstring() + L"\"" + Arguments};
        STARTUPINFOW Startup{};
        Startup.cb = sizeof(Startup);
        PROCESS_INFORMATION Process{};
        const DWORD Flags{CREATE_SUSPENDED | (Server ? CREATE_NO_WINDOW : 0u)};
        if (!CreateProcessW(Executable.c_str(), CommandLine.data(), nullptr, nullptr, FALSE, Flags, nullptr, Directory.c_str(), &Startup, &Process)) {
            Error = std::format("Cannot launch {} (Win32 error {}).", Core::FilePath::ToUtf8(Executable.filename()), GetLastError());
            return nullptr;
        }

        if (!AssignProcessToJobObject(mJob, Process.hProcess) || ResumeThread(Process.hThread) == static_cast<DWORD>(-1)) {
            Error = std::format("Cannot start the managed {} process (Win32 error {}).", Core::FilePath::ToUtf8(Executable.filename()), GetLastError());
            TerminateProcess(Process.hProcess, 1);
            CloseHandle(Process.hThread);
            CloseHandle(Process.hProcess);
            return nullptr;
        }

        CloseHandle(Process.hThread);
        return Process.hProcess;
    }

    void FMultiplayerPlaySession::Reset() {
        if (mJob != nullptr) {
            CloseHandle(mJob);
            mJob = nullptr;
        }
        if (mServer != nullptr) {
            CloseHandle(mServer);
            mServer = nullptr;
        }
        for (const HANDLE Client : mClients) {
            CloseHandle(Client);
        }
        mClients.clear();
        mRemoteEndpoint.clear();
        mChannel.Close();
        mSessionId = Core::FGuid::Null();
        mWorldSnapshot = {};
        mNextSnapshot = {};
        mPhase = EPhase::Idle;
        mRoomServer = false;
    }

}
