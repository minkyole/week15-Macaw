#include "NetProtocol.h"
#include "Asset/FAssetManager.h"
#include "Core/FilePath.h"
#include "Engine/FProject.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <format>
#include <fstream>

namespace Game {

    namespace {
        constexpr std::size_t PawnStateSize{sizeof(Uint64) + 16 + 10 * sizeof(float) + 1};
        constexpr std::size_t MoveSize{2 * sizeof(float) + 1};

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

        bool IsValidPawnState(const Game::FPawnState& Pawn) {
            return Pawn.mPlayerId != 0 && Pawn.mPawnId.IsValid() && !Pawn.mClassName.empty() && Pawn.mClassName.size() <= 255 && Pawn.mClassName.find('\0') == Core::FString::npos && Pawn.mTransform.IsValid();
        }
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
        while (File) {
            File.read(Buffer.data(), static_cast<std::streamsize>(Buffer.size()));
            const std::streamsize Count{File.gcount()};
            for (std::streamsize Index{}; Index < Count; ++Index) {
                Fingerprint ^= static_cast<unsigned char>(Buffer[static_cast<std::size_t>(Index)]);
                Fingerprint *= 1099511628211ull;
            }
        }
        if (File.bad() || !File.eof()) {
            Error = std::format("Cannot read map '{}'.", Scene);
            return {};
        }

        return std::format("{}\n{:016x}", Scene, Fingerprint);
    }

    Core::FString EncodePlayerMove(const Game::FPlayerMove& Move) {
        Core::FString Payload{};
        WriteFloat(Payload, Move.mDirection.x);
        WriteFloat(Payload, Move.mDirection.y);
        WriteInteger(Payload, Move.mJump ? 1 : 0, 1);
        return Payload;
    }

    bool DecodePlayerMove(std::string_view Payload, Game::FPlayerMove& Move) {
        if (Payload.size() != MoveSize) {
            return false;
        }

        const FVector Direction{ReadFloat(Payload), ReadFloat(Payload), 0.0f};
        const auto Jump{ReadInteger(Payload, 1)};
        if (!Direction.IsFinite() || Direction.LengthSquared() > 1.001f || Jump > 1) {
            return false;
        }

        Move = {Direction.ClampedLength(1.0f), Jump != 0};
        return true;
    }

    Core::FString EncodePawnSnapshot(std::span<const Game::FPawnState> Pawns) {
        if (Pawns.size() > Game::MaxNetworkPlayers) {
            return {};
        }

        Core::FString Payload{};
        WriteInteger(Payload, Pawns.size(), 1);
        for (const auto& Pawn : Pawns) {
            if (!IsValidPawnState(Pawn)) {
                return {};
            }
            WriteInteger(Payload, Pawn.mPlayerId, sizeof(Uint64));
            Payload.append(reinterpret_cast<const char*>(Pawn.mPawnId.mBytes.data()), Pawn.mPawnId.mBytes.size());
            WriteTransform(Payload, Pawn.mTransform);
            WriteInteger(Payload, Pawn.mClassName.size(), 1);
            Payload.append(Pawn.mClassName);
        }
        return Payload;
    }

    bool DecodePawnSnapshot(std::string_view Payload, Core::TArray<Game::FPawnState>& Pawns) {
        if (Payload.empty()) {
            return false;
        }

        const auto Count{ReadInteger(Payload, 1)};
        if (Count > Game::MaxNetworkPlayers) {
            return false;
        }

        Core::TArray<Game::FPawnState> States{};
        States.reserve(static_cast<std::size_t>(Count));
        for (Uint64 Index{}; Index < Count; ++Index) {
            if (Payload.size() < PawnStateSize) {
                return false;
            }

            Game::FPawnState Pawn{};
            Pawn.mPlayerId = ReadInteger(Payload, sizeof(Uint64));
            std::memcpy(Pawn.mPawnId.mBytes.data(), Payload.data(), Pawn.mPawnId.mBytes.size());
            Payload.remove_prefix(Pawn.mPawnId.mBytes.size());
            Pawn.mTransform = ReadTransform(Payload);
            const auto ClassSize{static_cast<std::size_t>(ReadInteger(Payload, 1))};
            if (Payload.size() < ClassSize) {
                return false;
            }
            Pawn.mClassName = Payload.substr(0, ClassSize);
            Payload.remove_prefix(ClassSize);
            if (!IsValidPawnState(Pawn) || std::ranges::any_of(States, [&Pawn](const Game::FPawnState& State) { return State.mPlayerId == Pawn.mPlayerId || State.mPawnId == Pawn.mPawnId; })) {
                return false;
            }
            States.push_back(std::move(Pawn));
        }

        if (!Payload.empty()) {
            return false;
        }
        Pawns = std::move(States);
        return true;
    }

}
