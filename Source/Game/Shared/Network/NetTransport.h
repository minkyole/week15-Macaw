#pragma once

#include "Core/Types.h"

#include <memory>
#include <string_view>

namespace Game {

    enum class ENetMessage : Uint8 {
        Hello = 1,
        Welcome,
        Ready,
        Joined,
        Rejected,
        MoveInput,
        PawnBunches,
        PlayerControllerState,
        OwnerMoveState,
        GameAction,
        GameSnapshot,
        RoomList,
        ListRooms,
        CreateRoom,
        JoinRoom,
        RoomError,
        LobbyState,
        StartMatch,
        Travel,
        SetNickname,
        PrepareTravel,
        SendChat,
        ChatMessage
    };

    struct FNetMessage {
        Game::ENetMessage mType{};
        Core::FString mPayload{};
    };

    class FNetConnection {
    private:
        friend class FNetDriver;
        explicit FNetConnection(Uint64 Socket);

    public:
        ~FNetConnection();
        FNetConnection(const FNetConnection&) = delete;
        FNetConnection& operator=(const FNetConnection&) = delete;

    public:
        bool Poll();
        bool Flush();
        bool Queue(Game::ENetMessage Type, std::string_view Payload = {});
        bool Read(Game::FNetMessage& Message);
        bool HasPendingSend() const;

    private:
        Uint64 mSocket{};
        Core::FString mSend{};
        Core::FString mReceive{};
    };

    class FNetDriver {
    public:
        FNetDriver();
        ~FNetDriver();
        FNetDriver(const FNetDriver&) = delete;
        FNetDriver& operator=(const FNetDriver&) = delete;

    public:
        bool Listen(const Core::FString& Host, std::uint16_t Port, Core::FString& Error);
        std::uint16_t GetListenPort() const;
        std::unique_ptr<Game::FNetConnection> Accept();
        std::unique_ptr<Game::FNetConnection> Connect(const Core::FString& Host, std::uint16_t Port, Core::FString& Error);

    private:
        bool Initialize(Core::FString& Error);

    private:
        Uint64 mListener{~Uint64{}};
        bool mInitialized{};
    };

}
