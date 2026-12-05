#pragma once

#include "Core/FEditorPlayChannel.h"

#include <chrono>
#include <filesystem>

namespace Engine {
    class UWorld;
}

namespace Editor {

    class FEditorContext;

    class FMultiplayerPlaySession {
    private:
        enum class EPhase {
            Idle,
            Starting,
            Running,
            Stopping
        };

    public:
        FMultiplayerPlaySession();
        ~FMultiplayerPlaySession();
        FMultiplayerPlaySession(const FMultiplayerPlaySession&) = delete;
        FMultiplayerPlaySession& operator=(const FMultiplayerPlaySession&) = delete;

    public:
        bool Start(const std::filesystem::path& Project, const Core::FString& Scene, Uint32 ClientCount, bool DebugDrawing, std::uint16_t ListenPort, Core::FString& Error, bool RoomServer = false);
        bool StartRemote(const std::filesystem::path& Project, const Core::FString& ServerAddress, std::uint16_t Port, Uint32 ClientCount, Core::FString& Error);
        void Stop(bool Wait = false);
        void Update(Editor::FEditorContext& Context);

        bool IsActive() const;
        Core::FString GetStatus() const;

        const Core::FEditorPlayChannel::FWorldSnapshot& GetServerWorld() const;
        void PublishServerWorld(const Engine::UWorld& World, std::string_view Scene);
        void SetDebugDrawing(bool Enabled);

    private:
        bool Prepare(const std::filesystem::path& Project, Uint32 ClientCount, bool DedicatedServer, Core::FString& Error);
        bool LaunchClients(const Core::FString& Endpoint, Core::FString& Error);
        void* Launch(const std::filesystem::path& Executable, const std::wstring& Arguments, bool Server, Core::FString& Error);
        void Reset();

    private:
        Core::FEditorPlayChannel mChannel{};
        Core::FEditorPlayChannel::FWorldSnapshot mWorldSnapshot{};
        Core::FGuid mSessionId{Core::FGuid::Null()};
        void* mJob{};
        void* mServer{};
        Core::TArray<void*> mClients{};
        std::filesystem::path mProject{};
        std::filesystem::path mRuntimeDirectory{};
        Core::FString mRemoteEndpoint{};
        std::chrono::steady_clock::time_point mDeadline{};
        std::chrono::steady_clock::time_point mNextSnapshot{};
        Editor::FMultiplayerPlaySession::EPhase mPhase{Editor::FMultiplayerPlaySession::EPhase::Idle};
        Uint32 mClientCount{};
        bool mRoomServer{};
    };

}
