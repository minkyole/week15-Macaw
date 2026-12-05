#include "Engine/FStaticLightmap.h"

#include "Engine/FLightSceneProxy.h"
#include "Serialization/MemoryArchive.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Engine {

    namespace {
        constexpr Uint32 FormatVersion{1};
        constexpr Uint32 LegacyIndirectFormatVersion{2};
        constexpr Uint32 LegacyDirectFormatVersion{3};
        constexpr Uint32 LocalShadowFormatVersion{4};
        constexpr Uint32 MaximumSize{4096};
        constexpr Uint32 ReceiverBytes{16 + 16 * sizeof(float) + 4 * sizeof(Uint32)};
        constexpr std::size_t LocalShadowBytes{16 + 4 * sizeof(float) + StaticLocalShadowTexelCount * sizeof(std::uint16_t)};

        void SerializeGuid(Serialization::FMemoryArchive& Archive, Core::FGuid& Id) {
            if (Archive.IsLoading()) {
                const auto Bytes{Archive.ReadBytes(Id.mBytes.size())};
                if (!Archive.HasError()) {
                    std::ranges::copy(Bytes, Id.mBytes.begin());
                }
            } else {
                Archive.WriteBytes(Id.mBytes);
            }
        }

        void SerializeReceiver(Serialization::FMemoryArchive& Archive, FStaticLightmapReceiver& Receiver) {
            for (Index_t Row{}; Row < 4; ++Row) {
                for (Index_t Column{}; Column < 4; ++Column) {
                    Archive.Serialize("World", Receiver.mWorld(Row, Column));
                }
            }

            Uint32 Landscape{Receiver.mLandscape ? 1u : 0u};
            Archive.Serialize("X", Receiver.mX);
            Archive.Serialize("Y", Receiver.mY);
            Archive.Serialize("Size", Receiver.mSize);
            Archive.Serialize("Landscape", Landscape);
            Receiver.mLandscape = Landscape != 0;
        }

        void SerializeLocalShadow(Serialization::FMemoryArchive& Archive, FStaticLocalShadow& Shadow) {
            SerializeGuid(Archive, Shadow.mLightId);
            Archive.Serialize("Position", Shadow.mPosition);
            Archive.Serialize("Radius", Shadow.mRadius);
        }
    }

    bool FStaticLightmap::MatchesLight(const FLightSceneProxy& Light) const {
        return Light.mType == ELightType::Directional && Light.mId == mLightId && mDirection.Dot(Light.mDirection) >= 0.99999f;
    }

    std::shared_ptr<const FStaticLightmap> FStaticLightmap::Remap(const FGuidMap& Ids) const {
        const auto Light{Ids.find(mLightId)};
        if (Light == Ids.end()) {
            return {};
        }

        auto Result{std::make_shared<FStaticLightmap>()};
        Result->mLightId = Light->second;
        Result->mDirection = mDirection;
        Result->mWidth = mWidth;
        Result->mHeight = mHeight;
        Result->mTexels = mTexels;
        Result->mLocalShadows = mLocalShadows;
        Result->mLocalDepths = mLocalDepths;
        for (auto& Shadow : Result->mLocalShadows) {
            const auto Mapped{Ids.find(Shadow.mLightId)};
            Shadow.mLightId = Mapped != Ids.end() ? Mapped->second : Core::FGuid::Null();
        }
        Result->mReceivers.reserve(mReceivers.size());

        for (const auto& [Id, Receiver] : mReceivers) {
            const auto Mapped{Ids.find(Id)};
            if (Mapped != Ids.end()) {
                Result->mReceivers.emplace(Mapped->second, Receiver);
            }
        }

        return Result;
    }

    bool FStaticLightmap::Write(Core::TArray<Uint8>& Bytes, Core::FString& Error) const {
        Serialization::FMemoryArchive Archive{Bytes};
        Uint32 LocalCount{static_cast<Uint32>(std::ranges::count_if(mLocalShadows, [](const FStaticLocalShadow& Shadow) { return Shadow.mLightId.IsValid(); }))};
        if (LocalCount != 0 && (LocalCount > MaximumStaticLocalShadows || mLocalDepths == nullptr || mLocalDepths->size() != mLocalShadows.size() * StaticLocalShadowTexelCount)) {
            Error = "Invalid baked local shadow size";
            return false;
        }
        Uint32 Version{LocalCount != 0 ? LocalShadowFormatVersion : FormatVersion};
        auto LightId{mLightId};
        auto Direction{mDirection};
        Uint32 Width{mWidth};
        Uint32 Height{mHeight};
        Uint32 Count{static_cast<Uint32>(mReceivers.size())};
        Archive.Serialize("Version", Version);
        SerializeGuid(Archive, LightId);
        Archive.Serialize("Direction", Direction);
        Archive.Serialize("Width", Width);
        Archive.Serialize("Height", Height);
        Archive.Serialize("ReceiverCount", Count);

        Core::TArray<Core::FGuid> Ids{};
        Ids.reserve(Count);
        for (const auto& [Id, Receiver] : mReceivers) {
            Ids.push_back(Id);
        }

        std::ranges::sort(Ids, {}, &Core::FGuid::mBytes);
        for (auto Id : Ids) {
            auto Receiver{mReceivers.at(Id)};
            SerializeGuid(Archive, Id);
            SerializeReceiver(Archive, Receiver);
        }
        Archive.WriteBytes(*mTexels);
        if (LocalCount != 0) {
            Archive.Serialize("LocalShadowCount", LocalCount);
            const auto Depths{std::as_bytes(std::span<const std::uint16_t>{*mLocalDepths})};
            for (Index_t Index{}; Index < mLocalShadows.size(); ++Index) {
                auto Shadow{mLocalShadows[Index]};
                if (Shadow.mLightId.IsValid()) {
                    SerializeLocalShadow(Archive, Shadow);
                    const auto FaceData{Depths.subspan(Index * StaticLocalShadowTexelCount * sizeof(std::uint16_t), StaticLocalShadowTexelCount * sizeof(std::uint16_t))};
                    Archive.WriteBytes({reinterpret_cast<const Uint8*>(FaceData.data()), FaceData.size()});
                }
            }
        }

        Error = Archive.GetError();
        return !Archive.HasError();
    }

    bool FStaticLightmap::Read(std::span<const Uint8> Bytes, std::shared_ptr<const FStaticLightmap>& Lightmap, Core::FString& Error) {
        Lightmap.reset();
        if (Bytes.empty()) {
            return true;
        }

        Serialization::FMemoryArchive Archive{Bytes};
        auto Result{std::make_shared<FStaticLightmap>()};
        Uint32 Version{};
        Uint32 Count{};
        Archive.Serialize("Version", Version);
        SerializeGuid(Archive, Result->mLightId);
        Archive.Serialize("Direction", Result->mDirection);
        Archive.Serialize("Width", Result->mWidth);
        Archive.Serialize("Height", Result->mHeight);
        Archive.Serialize("ReceiverCount", Count);

        const Uint32 Width{Result->mWidth};
        const Uint32 Height{Result->mHeight};
        const bool HasLegacyLighting{Version == LegacyIndirectFormatVersion || Version == LegacyDirectFormatVersion};
        const bool HasLocalShadows{Version == LocalShadowFormatVersion};
        if (Archive.HasError() || (Version != FormatVersion && !HasLegacyLighting && !HasLocalShadows) || !Result->mLightId.IsValid() || !Result->mDirection.IsNormalized() || Width == 0 || Height == 0 || Width > MaximumSize || Height > MaximumSize || (HasLegacyLighting && (Width % 2 != 0 || Height % 2 != 0)) || Count == 0) {
            Error = "Invalid static lightmap header or size";
            return false;
        }

        const std::size_t TexelCount{static_cast<std::size_t>(Width) * Height};
        const std::size_t LegacyLightingBytes{Version == LegacyDirectFormatVersion ? TexelCount * 2 : HasLegacyLighting ? TexelCount : 0};
        const std::size_t RequiredBytes{static_cast<std::size_t>(Count) * ReceiverBytes + TexelCount + LegacyLightingBytes};
        if (HasLocalShadows ? RequiredBytes + sizeof(Uint32) > Archive.GetRemainingBytes() : RequiredBytes != Archive.GetRemainingBytes()) {
            Error = "Invalid static lightmap size";
            return false;
        }

        Result->mReceivers.reserve(Count);
        for (Uint32 Index{}; Index < Count; ++Index) {
            auto Id{Core::FGuid::Null()};
            FStaticLightmapReceiver Receiver{};
            SerializeGuid(Archive, Id);
            SerializeReceiver(Archive, Receiver);

            if (!Id.IsValid() || !Receiver.mWorld.IsFinite() || Receiver.mSize <= StaticLightmapChartBorder * 2 + 1 || Receiver.mSize > Width || Receiver.mSize > Height || Receiver.mX > Width - Receiver.mSize || Receiver.mY > Height - Receiver.mSize || !Result->mReceivers.emplace(Id, Receiver).second) {
                Error = "Invalid static lightmap receiver";
                return false;
            }
        }

        const auto Texels{Archive.ReadBytes(TexelCount)};
        Result->mTexels = std::make_shared<const Core::TArray<Uint8>>(Texels.begin(), Texels.end());
        if (HasLocalShadows) {
            Uint32 LocalCount{};
            Archive.Serialize("LocalShadowCount", LocalCount);
            if (LocalCount == 0 || LocalCount > MaximumStaticLocalShadows || Archive.GetRemainingBytes() != LocalCount * LocalShadowBytes) {
                Error = "Invalid baked local shadow size";
                return false;
            }

            auto Depths{std::make_shared<Core::TArray<std::uint16_t>>(static_cast<std::size_t>(LocalCount) * StaticLocalShadowTexelCount)};
            Result->mLocalShadows.resize(LocalCount);
            Core::TMap<Core::FGuid, bool, Core::FGuidHash> LocalIds{};
            for (Uint32 Index{}; Index < LocalCount; ++Index) {
                auto& Shadow{Result->mLocalShadows[Index]};
                SerializeLocalShadow(Archive, Shadow);
                if (Archive.HasError() || !Shadow.mLightId.IsValid() || !Shadow.mPosition.IsFinite() || !std::isfinite(Shadow.mRadius) || Shadow.mRadius <= 0.0f || !LocalIds.emplace(Shadow.mLightId, true).second) {
                    Error = "Invalid baked local shadow";
                    return false;
                }

                const auto Data{Archive.ReadBytes(StaticLocalShadowTexelCount * sizeof(std::uint16_t))};
                std::memcpy(Depths->data() + static_cast<std::size_t>(Index) * StaticLocalShadowTexelCount, Data.data(), Data.size());
            }
            Result->mLocalDepths = std::move(Depths);
        }
        Lightmap = std::move(Result);
        return true;
    }

}
