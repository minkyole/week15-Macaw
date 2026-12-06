#pragma once

#include "Core/GuidHash.h"
#include "Core/Math/FMatrix.h"
#include "Core/Types.h"

#include <memory>
#include <span>

namespace Engine {

    class UWorld;
    struct FLightSceneProxy;

    inline constexpr Uint32 StaticLightmapAtlasWidth{4096};
    inline constexpr Uint32 MaximumStaticLightmapAtlasHeight{16384};
    inline constexpr Uint32 StaticLightmapChartBorder{2};
    inline constexpr Uint32 StaticLocalShadowResolution{128};
    inline constexpr Uint32 StaticLocalShadowFaces{6};
    inline constexpr Uint32 StaticLocalShadowTexelCount{StaticLocalShadowResolution * StaticLocalShadowResolution * StaticLocalShadowFaces};
    inline constexpr Uint32 MaximumStaticLocalShadows{341};

    struct FStaticLightmapReceiver {
        FMatrix mWorld{};
        Uint32 mX{};
        Uint32 mY{};
        Uint32 mSize{};
        bool mLandscape{};
    };

    struct FStaticLocalShadow {
        Core::FGuid mLightId{Core::FGuid::Null()};
        FVector mPosition{};
        float mRadius{};
    };

    struct FStaticLightmap {
        using FReceiverMap = Core::TMap<Core::FGuid, Engine::FStaticLightmapReceiver, Core::FGuidHash>;
        using FGuidMap = Core::TMap<Core::FGuid, Core::FGuid, Core::FGuidHash>;

        bool MatchesLight(const Engine::FLightSceneProxy& Light) const;
        std::shared_ptr<const Engine::FStaticLightmap> Remap(const FGuidMap& Ids) const;
        bool Write(Core::TArray<Uint8>& Bytes, Core::FString& Error) const;
        static bool Read(std::span<const Uint8> Bytes, std::shared_ptr<const Engine::FStaticLightmap>& Lightmap, Core::FString& Error);

        Core::FGuid mLightId{Core::FGuid::Null()};
        FVector mDirection{};
        Uint32 mWidth{};
        Uint32 mHeight{};
        FReceiverMap mReceivers{};
        std::shared_ptr<const Core::TArray<Uint8>> mTexels{};
        Core::TArray<Engine::FStaticLocalShadow> mLocalShadows{};
        std::shared_ptr<const Core::TArray<std::uint16_t>> mLocalDepths{};
    };

    std::shared_ptr<const Engine::FStaticLightmap> BakeStaticLightmap(Engine::UWorld& World, Core::FString& Error);

}
