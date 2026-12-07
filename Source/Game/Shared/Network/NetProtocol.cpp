#include "NetProtocol.h"
#include "Asset/FAssetManager.h"
#include "Core/FilePath.h"
#include "Engine/FProject.h"

#include <Windows.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <format>
#include <fstream>
#include <limits>
#include <utility>

namespace Game {

    namespace {
        constexpr std::size_t TransformSize{10 * sizeof(float)};
        constexpr std::size_t PawnMovementSize{TransformSize + 3 * sizeof(float) + sizeof(Uint8)};
        constexpr std::size_t PawnOpenSize{sizeof(Uint64) + 16 + PawnMovementSize};
        constexpr std::size_t BunchHeaderSize{sizeof(Uint32) + sizeof(Uint8) + sizeof(std::uint16_t)};
        constexpr std::size_t MaxPawnBunches{Game::MaxNetworkPlayers * 2};
        constexpr std::size_t MoveBatchHeaderSize{2 * sizeof(Uint32)};
        constexpr std::size_t MoveRunSize{2 * sizeof(float) + 2};
        constexpr std::size_t OwnerMoveStateSize{2 * sizeof(Uint32) + TransformSize + 6 * sizeof(float) + 1};
        constexpr std::size_t MaxClassNameSize{255};
        constexpr std::size_t ControllerStateSize{16 + sizeof(Uint32)};
        constexpr std::size_t GameActionDirectionSize{3 * sizeof(float)};
        constexpr std::size_t MaxGameActionNameSize{24};
        constexpr std::size_t RoomHeaderSize{sizeof(Uint32) + 3 * sizeof(Uint8)};

        void WriteInteger(Core::FString& Payload, Uint64 Value, std::size_t Size) {
            for (std::size_t Index{Size}; Index > 0; --Index) {
                Payload.push_back(static_cast<char>((Value >> ((Index - 1) * 8)) & 0xff));
            }
        }

        Uint64 ReadInteger(std::string_view& Payload, std::size_t Size) {
            Uint64 Value{};
            for (const unsigned char Byte : Payload.substr(0, Size)) {
                Value = (Value << 8) | Byte;
            }
            Payload.remove_prefix(Size);
            return Value;
        }

        void WriteFloat(Core::FString& Payload, float Value) {
            WriteInteger(Payload, std::bit_cast<Uint32>(Value), sizeof(Uint32));
        }

        float ReadFloat(std::string_view& Payload) {
            return std::bit_cast<float>(static_cast<Uint32>(ReadInteger(Payload, sizeof(Uint32))));
        }

        void WriteGuid(Core::FString& Payload, const Core::FGuid& Guid) {
            Payload.append(reinterpret_cast<const char*>(Guid.mBytes.data()), Guid.mBytes.size());
        }

        void ReadGuid(std::string_view& Payload, Core::FGuid& Guid) {
            std::memcpy(Guid.mBytes.data(), Payload.data(), Guid.mBytes.size());
            Payload.remove_prefix(Guid.mBytes.size());
        }

        bool IsValidClassName(std::string_view Name) {
            return !Name.empty() && Name.size() <= MaxClassNameSize && Name.find('\0') == std::string_view::npos;
        }

        void WriteTransform(Core::FString& Payload, const FTransform& Transform) {
            for (const float Value : {Transform.mLocation.x, Transform.mLocation.y, Transform.mLocation.z, Transform.mRotation.x, Transform.mRotation.y, Transform.mRotation.z, Transform.mRotation.w, Transform.mScale.x, Transform.mScale.y, Transform.mScale.z}) {
                WriteFloat(Payload, Value);
            }
        }

        FTransform ReadTransform(std::string_view& Payload) {
            const FVector Location{ReadFloat(Payload), ReadFloat(Payload), ReadFloat(Payload)};
            const float X{ReadFloat(Payload)};
            const float Y{ReadFloat(Payload)};
            const float Z{ReadFloat(Payload)};
            const float W{ReadFloat(Payload)};
            const FVector Scale{ReadFloat(Payload), ReadFloat(Payload), ReadFloat(Payload)};
            const FQuat Rotation{X, Y, Z, W};
            FTransform Transform{};
            Transform.mLocation = Location;
            Transform.mRotation = Rotation;
            Transform.mScale = Scale;
            return Transform;
        }

        bool IsValidPawnMovement(const Game::FPawnMovementState& Movement) {
            return Movement.mTransform.IsValid() && Movement.mVelocity.IsFinite() && Movement.mMode <= Engine::EMovementMode::Flying;
        }

        void WritePawnMovement(Core::FString& Payload, const Game::FPawnMovementState& Movement) {
            WriteTransform(Payload, Movement.mTransform);
            WriteFloat(Payload, Movement.mVelocity.x);
            WriteFloat(Payload, Movement.mVelocity.y);
            WriteFloat(Payload, Movement.mVelocity.z);
            WriteInteger(Payload, static_cast<Uint8>(Movement.mMode), sizeof(Uint8));
        }

        Game::FPawnMovementState ReadPawnMovement(std::string_view& Payload) {
            const FTransform Transform{ReadTransform(Payload)};
            const FVector Velocity{ReadFloat(Payload), ReadFloat(Payload), ReadFloat(Payload)};
            const auto Mode{static_cast<Engine::EMovementMode>(ReadInteger(Payload, sizeof(Uint8)))};
            return {Transform, Velocity, Mode};
        }

        bool IsValidPawnState(const Game::FPawnState& Pawn) {
            return Pawn.mPlayerId != 0 && Pawn.mPawnId.IsValid() && IsValidClassName(Pawn.mClassName) && IsValidPawnMovement(Pawn.mMovement);
        }

        void WriteBunchHeader(Core::FString& Payload, const Game::FPawnBunch& Bunch, std::size_t BodySize) {
            WriteInteger(Payload, Bunch.mChannelId, sizeof(Uint32));
            WriteInteger(Payload, static_cast<Uint8>(Bunch.mType), sizeof(Uint8));
            WriteInteger(Payload, BodySize, sizeof(std::uint16_t));
        }

        bool ReadBunchBody(std::string_view Body, Game::FPawnBunch& Bunch) {
            switch (Bunch.mType) {
            case Game::EPawnBunchType::Open:
                if (Body.size() <= PawnOpenSize || Body.size() > PawnOpenSize + MaxClassNameSize) {
                    return false;
                }
                Bunch.mState.mPlayerId = ReadInteger(Body, sizeof(Uint64));
                ReadGuid(Body, Bunch.mState.mPawnId);
                Bunch.mState.mMovement = ReadPawnMovement(Body);
                Bunch.mState.mClassName = Body;
                return IsValidPawnState(Bunch.mState);
            case Game::EPawnBunchType::Update:
                if (Body.size() != PawnMovementSize) {
                    return false;
                }
                Bunch.mState.mMovement = ReadPawnMovement(Body);
                return IsValidPawnMovement(Bunch.mState.mMovement);
            case Game::EPawnBunchType::Close:
                return Body.empty();
            }
            return false;
        }
    }

    bool IsValidNickname(std::string_view Name) {
        if (!IsValidRoomName(Name)) return false;
        std::size_t Count{};
        for (const unsigned char Byte : Name) {
            if ((Byte & 0xc0) != 0x80) ++Count;
        }
        return Count <= 12;
    }

    bool IsValidRoomName(std::string_view Name) {
        if (Name.empty() || Name.size() > MaxRoomNameBytes || Name.front() == ' ' || Name.back() == ' ') {
            return false;
        }

        if (std::ranges::any_of(Name, [](unsigned char Byte) {
            return Byte < 0x20 || Byte == 0x7f;
        })) {
            return false;
        }

        return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Name.data(), static_cast<int>(Name.size()), nullptr, 0) > 0;
    }

    bool IsValidChatText(std::string_view Text) {
        if (Text.empty() || Text.size() > MaxChatTextBytes) {
            return false;
        }

        std::array<wchar_t, MaxChatTextBytes> WideText{};
        const int Length{MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Text.data(), static_cast<int>(Text.size()), WideText.data(), static_cast<int>(WideText.size()))};
        if (Length <= 0) {
            return false;
        }

        std::array<WORD, MaxChatTextBytes> Types{};
        if (!GetStringTypeW(CT_CTYPE1, WideText.data(), Length, Types.data())) {
            return false;
        }

        std::size_t Characters{};
        bool HasVisibleText{};
        for (int Index{}; Index < Length; ++Index) {
            const wchar_t Character{WideText[Index]};
            if ((Types[Index] & C1_CNTRL) != 0 || Character == 0x2028 || Character == 0x2029) {
                return false;
            }
            Characters += !IS_LOW_SURROGATE(Character);
            HasVisibleText |= (Types[Index] & C1_SPACE) == 0;
        }
        return HasVisibleText && Characters <= MaxChatCharacters;
    }

    Core::FString EncodeChatMessage(std::string_view Nickname, std::string_view Text) {
        Core::FString Payload{};
        Payload.reserve(1 + Nickname.size() + Text.size());
        WriteInteger(Payload, Nickname.size(), sizeof(Uint8));
        Payload.append(Nickname);
        Payload.append(Text);
        return Payload;
    }

    bool DecodeChatMessage(std::string_view Payload, Game::FChatMessage& Message) {
        if (Payload.empty()) {
            return false;
        }

        const std::size_t NicknameSize{ReadInteger(Payload, sizeof(Uint8))};
        if (NicknameSize >= Payload.size()) {
            return false;
        }

        const std::string_view Nickname{Payload.substr(0, NicknameSize)};
        const std::string_view Text{Payload.substr(NicknameSize)};
        if (!IsValidNickname(Nickname) || !IsValidChatText(Text)) {
            return false;
        }

        Message.mNickname = Nickname;
        Message.mText = Text;
        return true;
    }

    Core::FString EncodeRoomList(std::span<const Game::FRoomInfo> Rooms) {
        Core::FString Payload{};
        for (const auto& Room : Rooms) {
            WriteInteger(Payload, Room.mId, sizeof(Uint32));
            WriteInteger(Payload, Room.mPlayerCount, sizeof(Uint8));
            WriteInteger(Payload, Room.mInMatch, sizeof(Uint8));
            WriteInteger(Payload, Room.mName.size(), sizeof(Uint8));
            Payload.append(Room.mName);
        }
        return Payload;
    }

    bool DecodeRoomList(std::string_view Payload, Core::TArray<Game::FRoomInfo>& Rooms) {
        Core::TArray<Game::FRoomInfo> Decoded{};
        while (!Payload.empty()) {
            if (Payload.size() < RoomHeaderSize || Decoded.size() >= MaxNetworkRooms) {
                return false;
            }
            const auto Id{static_cast<Uint32>(ReadInteger(Payload, sizeof(Uint32)))};
            const auto PlayerCount{static_cast<Uint8>(ReadInteger(Payload, sizeof(Uint8)))};
            const auto InMatch{ReadInteger(Payload, sizeof(Uint8))};
            const auto NameSize{static_cast<std::size_t>(ReadInteger(Payload, sizeof(Uint8)))};
            if (Id == 0 || PlayerCount > MaxNetworkPlayers || InMatch > 1 || NameSize > Payload.size() || !IsValidRoomName(Payload.substr(0, NameSize))) {
                return false;
            }
            Decoded.push_back({Id, Core::FString{Payload.substr(0, NameSize)}, PlayerCount, InMatch != 0});
            Payload.remove_prefix(NameSize);
        }
        Rooms = std::move(Decoded);
        return true;
    }

    Core::FString EncodeGameAction(std::string_view Action, const FVector& Direction) {
        Core::FString Payload{};
        WriteFloat(Payload, Direction.x);
        WriteFloat(Payload, Direction.y);
        WriteFloat(Payload, Direction.z);
        Payload.append(Action);
        return Payload;
    }

    bool DecodeGameAction(std::string_view Payload, std::string_view& Action, FVector& Direction) {
        if (Payload.size() <= GameActionDirectionSize || Payload.size() > GameActionDirectionSize + MaxGameActionNameSize) {
            return false;
        }

        const FVector Decoded{ReadFloat(Payload), ReadFloat(Payload), ReadFloat(Payload)};
        const bool ValidName{std::ranges::all_of(Payload, [](char Value) {
            return (Value >= 'A' && Value <= 'Z') || (Value >= 'a' && Value <= 'z') || (Value >= '0' && Value <= '9');
        })};
        if (!ValidName || !Decoded.IsFinite() || Decoded.Dot(Decoded) < 0.99f || Decoded.Dot(Decoded) > 1.01f) {
            return false;
        }

        Action = Payload;
        Direction = Decoded;
        return true;
    }

    Core::FString DescribeNetMap(const Engine::FProject& Project, const Core::FString& Scene, Core::FString& Error) {
        if (Scene.empty() || Scene.size() > 1900 || Scene.find_first_of("\r\n") != Core::FString::npos || Scene.find('\0') != Core::FString::npos) {
            Error = "Invalid network map path.";
            return {};
        }

        const auto Path{Project.GetAssets()->ResolvePath(Core::FilePath::FromUtf8(Scene), Error)};
        if (Path.empty()) {
            return {};
        }

        std::ifstream File{Path, std::ios::binary};
        if (!File) {
            Error = std::format("Cannot open map '{}'.", Scene);
            return {};
        }

        std::array<char, 65536> Buffer{};
        Uint64 Fingerprint{14695981039346656037ull};
        const auto HashBytes{[&Fingerprint](std::string_view Bytes) {
            for (const unsigned char Byte : Bytes) {
                Fingerprint ^= Byte;
                Fingerprint *= 1099511628211ull;
            }
        }};
        while (File) {
            File.read(Buffer.data(), static_cast<std::streamsize>(Buffer.size()));
            HashBytes(std::string_view{Buffer.data(), static_cast<std::size_t>(File.gcount())});
        }
        if (File.bad() || !File.eof()) {
            Error = std::format("Cannot read map '{}'.", Scene);
            return {};
        }

        if (const auto* Character{Project.GetDefaultPlayerCharacter()}) {
            Core::FString Defaults{};
            for (const auto* AssetPath : {&Character->mMesh, &Character->mSkeleton, &Character->mAnimGraph}) {
                Defaults.append(*AssetPath);
                Defaults.push_back('\0');
            }
            WriteTransform(Defaults, Character->mMeshTransform);
            for (const float Value : {Character->mWalkSpeed, Character->mSprintSpeed, Character->mAcceleration, Character->mJumpSpeed, Character->mGravityScale}) {
                WriteFloat(Defaults, Value);
            }
            HashBytes(Defaults);
        }

        return std::format("{}\n{:016x}", Scene, Fingerprint);
    }

    Core::FString EncodePlayerMoves(std::span<const Game::FPlayerMove> Moves) {
        if (Moves.empty() || Moves.size() > Game::MaxPlayerMovesPerBatch || Moves.front().mPawnChannelId == 0 || Moves.front().mSequence == 0) {
            return {};
        }

        const auto& First{Moves.front()};
        for (std::size_t Index{}; Index < Moves.size(); ++Index) {
            const auto& Move{Moves[Index]};
            if (Move.mPawnChannelId != First.mPawnChannelId || Move.mSequence != static_cast<Uint64>(First.mSequence) + Index || !Move.mDirection.IsFinite() || Move.mDirection.LengthSquared() > 1.001f) {
                return {};
            }
        }

        Core::FString Payload{};
        WriteInteger(Payload, First.mPawnChannelId, sizeof(Uint32));
        WriteInteger(Payload, First.mSequence, sizeof(Uint32));
        for (std::size_t Index{}; Index < Moves.size();) {
            const auto& Start{Moves[Index]};
            auto End{Index + 1};
            while (End < Moves.size() && !Moves[End].mJump && Moves[End].mSprint == Start.mSprint && Moves[End].mDirection == Start.mDirection) {
                ++End;
            }

            WriteInteger(Payload, End - Index, 1);
            WriteFloat(Payload, Start.mDirection.x);
            WriteFloat(Payload, Start.mDirection.y);
            const Uint8 Flags{static_cast<Uint8>((Start.mJump ? 1 : 0) | (Start.mSprint ? 2 : 0))};
            WriteInteger(Payload, Flags, 1);
            Index = End;
        }
        return Payload;
    }

    bool DecodePlayerMoves(std::string_view Payload, Core::TArray<Game::FPlayerMove>& Moves) {
        if (Payload.size() < MoveBatchHeaderSize + MoveRunSize || Payload.size() > MoveBatchHeaderSize + MoveRunSize * Game::MaxPlayerMovesPerBatch || (Payload.size() - MoveBatchHeaderSize) % MoveRunSize != 0) {
            return false;
        }

        const auto PawnChannelId{static_cast<Uint32>(ReadInteger(Payload, sizeof(Uint32)))};
        auto Sequence{ReadInteger(Payload, sizeof(Uint32))};
        if (PawnChannelId == 0 || Sequence == 0) {
            return false;
        }

        Core::TArray<Game::FPlayerMove> Decoded{};
        while (!Payload.empty()) {
            const auto Count{ReadInteger(Payload, 1)};
            const FVector Direction{ReadFloat(Payload), ReadFloat(Payload), 0.0f};
            const auto Flags{ReadInteger(Payload, 1)};
            if (Count == 0 || Count > Game::MaxPlayerMovesPerBatch - Decoded.size() || Sequence + Count - 1 > std::numeric_limits<Uint32>::max() || !Direction.IsFinite() || Direction.LengthSquared() > 1.001f || Flags > 3) {
                return false;
            }

            const FVector ClampedDirection{Direction.ClampedLength(1.0f)};
            for (Uint64 Step{}; Step < Count; ++Step) {
                Decoded.push_back({PawnChannelId, static_cast<Uint32>(Sequence++), ClampedDirection, Step == 0 && (Flags & 1) != 0, (Flags & 2) != 0});
            }
        }

        Moves = std::move(Decoded);
        return true;
    }

    Core::FString EncodeOwnerMoveState(const Game::FOwnerMoveState& State) {
        const auto& MoveState{State.mState};
        Core::FString Payload{};
        WriteInteger(Payload, State.mPawnChannelId, sizeof(Uint32));
        WriteInteger(Payload, State.mAcknowledgedMove, sizeof(Uint32));
        WriteTransform(Payload, MoveState.mTransform);
        for (const auto& Vector : {MoveState.mVelocity, MoveState.mFloorNormal}) {
            WriteFloat(Payload, Vector.x);
            WriteFloat(Payload, Vector.y);
            WriteFloat(Payload, Vector.z);
        }
        WriteInteger(Payload, static_cast<Uint8>(MoveState.mMovementMode), 1);
        return Payload;
    }

    bool DecodeOwnerMoveState(std::string_view Payload, Game::FOwnerMoveState& State) {
        if (Payload.size() != OwnerMoveStateSize) {
            return false;
        }

        Game::FOwnerMoveState Decoded{};
        Decoded.mPawnChannelId = static_cast<Uint32>(ReadInteger(Payload, sizeof(Uint32)));
        Decoded.mAcknowledgedMove = static_cast<Uint32>(ReadInteger(Payload, sizeof(Uint32)));
        auto& MoveState{Decoded.mState};
        MoveState.mTransform = ReadTransform(Payload);
        MoveState.mVelocity = {ReadFloat(Payload), ReadFloat(Payload), ReadFloat(Payload)};
        MoveState.mFloorNormal = {ReadFloat(Payload), ReadFloat(Payload), ReadFloat(Payload)};
        const auto Mode{ReadInteger(Payload, 1)};
        if (Decoded.mPawnChannelId == 0 || !MoveState.mTransform.IsValid() || !MoveState.mVelocity.IsFinite() || !MoveState.mFloorNormal.IsFinite() || MoveState.mFloorNormal.LengthSquared() > 1.001f || Mode > static_cast<Uint8>(Engine::EMovementMode::Flying)) {
            return false;
        }

        MoveState.mMovementMode = static_cast<Engine::EMovementMode>(Mode);
        State = Decoded;
        return true;
    }

    Core::FString EncodePlayerControllerState(const Game::FPlayerControllerState& State) {
        if (!State.mControllerId.IsValid() || !IsValidClassName(State.mClassName)) {
            return {};
        }

        Core::FString Payload{};
        WriteGuid(Payload, State.mControllerId);
        WriteInteger(Payload, State.mPawnChannelId, sizeof(Uint32));
        Payload.append(State.mClassName);
        return Payload;
    }

    bool DecodePlayerControllerState(std::string_view Payload, Game::FPlayerControllerState& State) {
        if (Payload.size() <= ControllerStateSize || Payload.size() > ControllerStateSize + MaxClassNameSize) {
            return false;
        }

        Game::FPlayerControllerState Decoded{};
        ReadGuid(Payload, Decoded.mControllerId);
        Decoded.mPawnChannelId = static_cast<Uint32>(ReadInteger(Payload, sizeof(Uint32)));
        if (!Decoded.mControllerId.IsValid() || !IsValidClassName(Payload)) {
            return false;
        }

        Decoded.mClassName = Payload;
        State = std::move(Decoded);
        return true;
    }

    Core::FString EncodePawnBunches(Uint64 ServerTimeMicroseconds, std::span<const Game::FPawnBunch> Bunches) {
        if (Bunches.size() > MaxPawnBunches) {
            return {};
        }

        Core::FString Payload{};
        WriteInteger(Payload, ServerTimeMicroseconds, sizeof(ServerTimeMicroseconds));
        WriteInteger(Payload, Bunches.size(), 1);
        for (const auto& Bunch : Bunches) {
            if (Bunch.mChannelId == 0) {
                return {};
            }

            const auto& State{Bunch.mState};
            switch (Bunch.mType) {
            case Game::EPawnBunchType::Open:
                if (!IsValidPawnState(State)) {
                    return {};
                }
                WriteBunchHeader(Payload, Bunch, PawnOpenSize + State.mClassName.size());
                WriteInteger(Payload, State.mPlayerId, sizeof(Uint64));
                WriteGuid(Payload, State.mPawnId);
                WritePawnMovement(Payload, State.mMovement);
                Payload.append(State.mClassName);
                break;
            case Game::EPawnBunchType::Update:
                if (!IsValidPawnMovement(State.mMovement)) {
                    return {};
                }
                WriteBunchHeader(Payload, Bunch, PawnMovementSize);
                WritePawnMovement(Payload, State.mMovement);
                break;
            case Game::EPawnBunchType::Close:
                WriteBunchHeader(Payload, Bunch, 0);
                break;
            default:
                return {};
            }
        }
        return Payload;
    }

    bool DecodePawnBunches(std::string_view Payload, Uint64& ServerTimeMicroseconds, Core::TArray<Game::FPawnBunch>& Bunches) {
        if (Payload.size() < sizeof(ServerTimeMicroseconds) + 1) {
            return false;
        }

        const auto Timestamp{ReadInteger(Payload, sizeof(ServerTimeMicroseconds))};
        const auto Count{ReadInteger(Payload, 1)};
        if (Count > MaxPawnBunches) {
            return false;
        }

        Core::TArray<Game::FPawnBunch> Decoded{};
        Decoded.reserve(static_cast<std::size_t>(Count));
        for (Uint64 Index{}; Index < Count; ++Index) {
            if (Payload.size() < BunchHeaderSize) {
                return false;
            }

            Game::FPawnBunch Bunch{};
            Bunch.mChannelId = static_cast<Uint32>(ReadInteger(Payload, sizeof(Uint32)));
            Bunch.mType = static_cast<Game::EPawnBunchType>(ReadInteger(Payload, sizeof(Uint8)));
            const auto BodySize{static_cast<std::size_t>(ReadInteger(Payload, sizeof(std::uint16_t)))};
            if (Bunch.mChannelId == 0 || BodySize > Payload.size() || !ReadBunchBody(Payload.substr(0, BodySize), Bunch) || std::ranges::find(Decoded, Bunch.mChannelId, &Game::FPawnBunch::mChannelId) != Decoded.end()) {
                return false;
            }
            Payload.remove_prefix(BodySize);
            Decoded.push_back(std::move(Bunch));
        }

        if (!Payload.empty()) {
            return false;
        }
        ServerTimeMicroseconds = Timestamp;
        Bunches = std::move(Decoded);
        return true;
    }

}
