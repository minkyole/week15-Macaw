#pragma once

#include "Core/Guid.h"
#include "Core/Math/FTransform.h"
#include "Core/Types.h"
#include "Engine/FCharacterMoveState.h"

#include <chrono>
#include <span>
#include <string_view>

namespace Engine {
    class FProject;
}

namespace Game {

    inline constexpr std::string_view NetProtocolVersion{"MACAW/16"};
    inline constexpr std::size_t MaxNetworkPlayers{16};
    inline constexpr std::size_t MaxNetworkRooms{8};
    inline constexpr std::size_t MaxRoomNameBytes{96};
    inline constexpr std::size_t MaxChatCharacters{120};
    inline constexpr std::size_t MaxChatTextBytes{4 * MaxChatCharacters};
    inline constexpr Uint8 LobbyHostFlag{1};
    inline constexpr Uint8 LobbyCanStartFlag{2};
    inline constexpr int PawnSnapshotRate{60};
    inline constexpr std::chrono::duration<double> PawnSnapshotInterval{1.0 / PawnSnapshotRate};
    inline constexpr float PlayerMoveStep{static_cast<float>(PawnSnapshotInterval.count())};
    inline constexpr std::size_t MaxPendingPlayerMoves{120};
    inline constexpr std::size_t MaxPlayerMoveStepsPerFrame{6};
    inline constexpr std::size_t MaxPlayerMovesPerBatch{8};

    struct FRoomInfo {
        Uint32 mId{};
        Core::FString mName{};
        Uint8 mPlayerCount{};
        bool mInMatch{};
    };

    struct FChatMessage {
        Core::FString mNickname{};
        Core::FString mText{};
    };

    struct FPlayerMove {
        Uint32 mPawnChannelId{};
        Uint32 mSequence{};
        FVector mDirection{};
        bool mJump{};
        bool mSprint{};
    };

    struct FOwnerMoveState {
        Uint32 mPawnChannelId{};
        Uint32 mAcknowledgedMove{};
        Engine::FCharacterMoveState mState{};
    };

    struct FPlayerControllerState {
        Core::FGuid mControllerId{Core::FGuid::Null()};
        Core::FString mClassName{};
        Uint32 mPawnChannelId{};
    };

    struct FPawnMovementState {
        FTransform mTransform{};
        FVector mVelocity{};
        Engine::EMovementMode mMode{Engine::EMovementMode::None};
    };

    struct FPawnState {
        Uint64 mPlayerId{};
        Core::FGuid mPawnId{Core::FGuid::Null()};
        Core::FString mClassName{};
        Game::FPawnMovementState mMovement{};
    };

    enum class EPawnBunchType : Uint8 {
        Open = 1,
        Update,
        Close
    };

    struct FPawnBunch {
        Uint32 mChannelId{};
        Game::EPawnBunchType mType{};
        Game::FPawnState mState{};
    };

    Core::FString DescribeNetMap(const Engine::FProject& Project, const Core::FString& Scene, Core::FString& Error);
    bool IsValidNickname(std::string_view Name);
    bool IsValidRoomName(std::string_view Name);
    Core::FString EncodeRoomList(std::span<const Game::FRoomInfo> Rooms);
    bool DecodeRoomList(std::string_view Payload, Core::TArray<Game::FRoomInfo>& Rooms);

    bool IsValidChatText(std::string_view Text);
    Core::FString EncodeChatMessage(std::string_view Nickname, std::string_view Text);
    bool DecodeChatMessage(std::string_view Payload, Game::FChatMessage& Message);

    Core::FString EncodeGameAction(std::string_view Action, const FVector& Direction);
    bool DecodeGameAction(std::string_view Payload, std::string_view& Action, FVector& Direction);
    Core::FString EncodePlayerMoves(std::span<const Game::FPlayerMove> Moves);
    bool DecodePlayerMoves(std::string_view Payload, Core::TArray<Game::FPlayerMove>& Moves);
    Core::FString EncodeOwnerMoveState(const Game::FOwnerMoveState& State);
    bool DecodeOwnerMoveState(std::string_view Payload, Game::FOwnerMoveState& State);
    Core::FString EncodePlayerControllerState(const Game::FPlayerControllerState& State);
    bool DecodePlayerControllerState(std::string_view Payload, Game::FPlayerControllerState& State);
    Core::FString EncodePawnBunches(Uint64 ServerTimeMicroseconds, std::span<const Game::FPawnBunch> Bunches);
    bool DecodePawnBunches(std::string_view Payload, Uint64& ServerTimeMicroseconds, Core::TArray<Game::FPawnBunch>& Bunches);

}
