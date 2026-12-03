#pragma once

#include "Core/Guid.h"
#include "Core/Math/FTransform.h"
#include "Core/Types.h"

#include <span>
#include <string_view>

namespace Engine {
    class FProject;
}

namespace Game {

    inline constexpr std::string_view NetProtocolVersion{"MACAW/2"};
    inline constexpr std::size_t MaxNetworkPlayers{16};

    struct FPlayerMove {
        FVector mDirection{};
        bool mJump{};
    };

    struct FPawnState {
        Uint64 mPlayerId{};
        Core::FGuid mPawnId{Core::FGuid::Null()};
        Core::FString mClassName{};
        FTransform mTransform{};
    };

    Core::FString DescribeNetMap(const Engine::FProject& Project, const Core::FString& Scene, Core::FString& Error);
    Core::FString EncodePlayerMove(const Game::FPlayerMove& Move);
    bool DecodePlayerMove(std::string_view Payload, Game::FPlayerMove& Move);
    Core::FString EncodePawnSnapshot(std::span<const Game::FPawnState> Pawns);
    bool DecodePawnSnapshot(std::string_view Payload, Core::TArray<Game::FPawnState>& Pawns);

}
