/**
 * @file SceneSerializer.cpp
 * @brief 월드, 액터와 컴포넌트의 장면 파일 직렬화를 제공합니다.
 * @ingroup Engine
 */

#include "Engine/SceneSerializer.h"
#include "Engine/FWorldSerializer.h"
#include "Engine/FStaticLightmap.h"
#include "Engine/FWorldContext.h"
#include "Asset/FAssetFile.h"
#include "Core/GuidHash.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/Navigation/ARecastNavMesh.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"
#include "Serialization/JsonArchive.h"
#include "Serialization/MemoryArchive.h"

#include <algorithm>

namespace Engine {

    namespace {
        constexpr Core::TStaticArray<Uint8, 8> ScenePayloadMagic{'M', 'A', 'C', 'A', 'W', 'S', 'C', 'N'};
        constexpr Uint32 ScenePayloadVersion{1};
        constexpr Uint32 SceneLightmapPayloadVersion{2};
        constexpr std::size_t ScenePayloadHeaderSize{ScenePayloadMagic.size() + sizeof(Uint32) * 2};

        void SaveNavigation(const Engine::ULevel& Level, Serialization::FMemoryArchive& Archive) {
            for (const auto& Actor : Level.GetActors()) {
                auto* NavMesh{CoreUObject::Cast<Engine::ARecastNavMesh>(Actor.get())};
                if (NavMesh != nullptr && !NavMesh->IsPendingDestroy() && NavMesh->GetBakedNavMesh() != nullptr) {
                    Archive.WriteBytes(NavMesh->GetGuid().mBytes);
                    NavMesh->SerializeBakedNavMesh(Archive);
                }
            }
        }

        void LoadNavigation(const Engine::ULevel& Level, Serialization::FMemoryArchive& Archive) {
            Core::TMap<Core::FGuid, Engine::ARecastNavMesh*, Core::FGuidHash> NavMeshes{};
            for (const auto& Actor : Level.GetActors()) {
                if (auto* NavMesh{CoreUObject::Cast<Engine::ARecastNavMesh>(Actor.get())}; NavMesh != nullptr) {
                    NavMeshes.emplace(NavMesh->GetGuid(), NavMesh);
                }
            }

            while (!Archive.HasError() && Archive.GetRemainingBytes() != 0) {
                auto Guid{Core::FGuid::Null()};
                const auto GuidBytes{Archive.ReadBytes(Guid.mBytes.size())};
                if (Archive.HasError()) {
                    return;
                }

                std::ranges::copy(GuidBytes, Guid.mBytes.begin());
                const auto Entry{NavMeshes.extract(Guid)};
                if (Entry.empty()) {
                    Archive.SetError("Baked NavMesh references a missing or duplicate scene actor");
                    return;
                }

                Entry.mapped()->SerializeBakedNavMesh(Archive);
            }
        }
    }

    /**
     * @brief 월드 컨텍스트를 JSON 장면 파일로 저장합니다.
     */
    bool Engine::FSceneSerializer::Save(const std::filesystem::path& Path, Engine::FWorldContext* Context, Core::FString& Error) {
        Serialization::FJsonArchive Archive{Core::EArchiveMode::Saving};

        Serialize(Archive, Context);

        if (Archive.HasError()) {
            Error = Archive.GetError();

            return false;
        }

        const Core::FString Json{Archive.ToString()};
        const std::span<const Uint8> JsonBytes{reinterpret_cast<const Uint8*>(Json.data()), Json.size()};
        Core::TArray<Uint8> Navigation{};
        Serialization::FMemoryArchive NavigationArchive{Navigation};
        SaveNavigation(*Context->GetWorld()->GetPersistentLevel(), NavigationArchive);

        if (NavigationArchive.HasError()) {
            Error = NavigationArchive.GetError();
            return false;
        }

        Core::TArray<Uint8> Lightmap{};
        if (const auto& StaticLightmap{Context->GetWorld()->GetStaticLightmap()}; StaticLightmap != nullptr && !StaticLightmap->Write(Lightmap, Error)) {
            return false;
        }

        if (Navigation.empty() && Lightmap.empty()) {
            return Asset::FAssetFile::Save(Path, Asset::EAssetType::Scene, JsonBytes, Error);
        }

        Core::TArray<Uint8> Payload{};

        return BuildPayload(JsonBytes, Navigation, Payload, Error, Lightmap) && Asset::FAssetFile::Save(Path, Asset::EAssetType::Scene, Payload, Error);
    }

    /**
     * @brief 파일을 읽고 검증한 새 월드 컨텍스트를 반환합니다.
     */
    std::unique_ptr<Engine::FWorldContext> Engine::FSceneSerializer::Load(const std::filesystem::path& Path, Core::FString& Error, Asset::FAssetManager* Assets, Engine::EWorldType Type) {
        Serialization::FJsonArchive Archive{Core::EArchiveMode::Loading};

        Core::TArray<Uint8> Payload{};

        if (!Asset::FAssetFile::Load(Path, Asset::EAssetType::Scene, Payload, Error)) {
            return nullptr;
        }

        std::span<const Uint8> Json{};
        std::span<const Uint8> Navigation{};
        std::span<const Uint8> Lightmap{};
        if (!SplitPayload(Payload, Json, Navigation, Error, &Lightmap)) {
            return nullptr;
        }

        if (!Archive.Parse(Core::FString{reinterpret_cast<const char*>(Json.data()), Json.size()})) {
            Error = Archive.GetError();

            return nullptr;
        }

        auto Context{std::make_unique<Engine::FWorldContext>(Type)};
        Context->GetWorld()->SetAssets(Assets);
        Serialize(Archive, Context.get());

        Error = Archive.GetError();
        if (Archive.HasError() || !LoadBakedData(*Context, Navigation, Lightmap, Error)) {
            return nullptr;
        }

        return Context;
    }

    bool Engine::FSceneSerializer::LoadBakedData(Engine::FWorldContext& Context, std::span<const Uint8> Navigation, std::span<const Uint8> Lightmap, Core::FString& Error) {
        auto* World{Context.GetWorld()};

        if (!Navigation.empty()) {
            Serialization::FMemoryArchive NavigationArchive{Navigation};
            LoadNavigation(*World->GetPersistentLevel(), NavigationArchive);
            if (NavigationArchive.HasError()) {
                Error = NavigationArchive.GetError();
                return false;
            }
        }

        std::shared_ptr<const Engine::FStaticLightmap> Data{};
        if (!Engine::FStaticLightmap::Read(Lightmap, Data, Error)) {
            return false;
        }
        World->SetStaticLightmap(std::move(Data));
        return true;
    }

    bool Engine::FSceneSerializer::SaveStaticLightmap(const std::filesystem::path& Path, const Engine::FStaticLightmap& Lightmap, Core::FString& Error) {
        Core::TArray<Uint8> Existing{};
        std::span<const Uint8> Json{};
        std::span<const Uint8> Navigation{};
        Core::TArray<Uint8> Section{};
        Core::TArray<Uint8> Payload{};
        return Asset::FAssetFile::Load(Path, Asset::EAssetType::Scene, Existing, Error) && SplitPayload(Existing, Json, Navigation, Error) && Lightmap.Write(Section, Error) && BuildPayload(Json, Navigation, Payload, Error, Section) && Asset::FAssetFile::Save(Path, Asset::EAssetType::Scene, Payload, Error);
    }

    bool Engine::FSceneSerializer::SplitPayload(std::span<const Uint8> Payload, std::span<const Uint8>& Json, std::span<const Uint8>& Navigation, Core::FString& Error, std::span<const Uint8>* Lightmap) {
        if (Payload.empty()) {
            Error = "Empty scene payload";
            return false;
        }

        Json = Payload;
        Navigation = {};
        if (Lightmap != nullptr) {
            *Lightmap = {};
        }
        if (Payload.size() < ScenePayloadMagic.size() || !std::ranges::equal(Payload.first(ScenePayloadMagic.size()), ScenePayloadMagic)) {
            return true;
        }

        Serialization::FMemoryArchive Archive{Payload};
        Archive.ReadBytes(ScenePayloadMagic.size());
        Uint32 Version{};
        Uint32 JsonSize{};
        Uint32 NavigationSize{};
        Archive.Serialize("ScenePayloadVersion", Version);
        Archive.Serialize("JsonSize", JsonSize);

        if (Version == SceneLightmapPayloadVersion) {
            Archive.Serialize("NavigationSize", NavigationSize);
        } else if (Version == ScenePayloadVersion && JsonSize < Archive.GetRemainingBytes()) {
            NavigationSize = static_cast<Uint32>(Archive.GetRemainingBytes() - JsonSize);
        }

        const auto Remaining{Archive.GetRemainingBytes()};
        if (Archive.HasError() || (Version != ScenePayloadVersion && Version != SceneLightmapPayloadVersion) || JsonSize == 0 || JsonSize >= Remaining || NavigationSize > Remaining - JsonSize || (Version == SceneLightmapPayloadVersion && NavigationSize == Remaining - JsonSize)) {
            Error = "Invalid scene payload header, version or section size";
            return false;
        }

        Json = Archive.ReadBytes(JsonSize);
        Navigation = Archive.ReadBytes(NavigationSize);
        if (Lightmap != nullptr) {
            *Lightmap = Archive.ReadBytes(Archive.GetRemainingBytes());
        }

        return true;
    }

    bool Engine::FSceneSerializer::BuildPayload(std::span<const Uint8> Json, std::span<const Uint8> Navigation, Core::TArray<Uint8>& Payload, Core::FString& Error, std::span<const Uint8> Lightmap) {
        const auto MaximumSize{Asset::FAssetFile::GetMaximumPayloadSize()};
        const std::size_t HeaderSize{!Lightmap.empty() ? ScenePayloadHeaderSize + sizeof(Uint32) : Navigation.empty() ? 0 : ScenePayloadHeaderSize};
        if (Json.empty() || Json.size() > MaximumSize - HeaderSize || Navigation.size() > MaximumSize - HeaderSize - Json.size() || Lightmap.size() > MaximumSize - HeaderSize - Json.size() - Navigation.size()) {
            Error = "Scene payload exceeds the asset size limit or has no JSON";
            return false;
        }

        Core::TArray<Uint8> Candidate{};
        Candidate.reserve(HeaderSize + Json.size() + Navigation.size() + Lightmap.size());
        Serialization::FMemoryArchive Archive{Candidate};

        if (HeaderSize != 0) {
            Uint32 Version{Lightmap.empty() ? ScenePayloadVersion : SceneLightmapPayloadVersion};
            Uint32 JsonSize{static_cast<Uint32>(Json.size())};
            Archive.WriteBytes(ScenePayloadMagic);
            Archive.Serialize("ScenePayloadVersion", Version);
            Archive.Serialize("JsonSize", JsonSize);
            if (!Lightmap.empty()) {
                Uint32 NavigationSize{static_cast<Uint32>(Navigation.size())};
                Archive.Serialize("NavigationSize", NavigationSize);
            }
        }

        Archive.WriteBytes(Json);
        Archive.WriteBytes(Navigation);
        Archive.WriteBytes(Lightmap);
        Payload = std::move(Candidate);

        return true;
    }

    /**
     * @brief 아카이브 모드에 따라 값을 읽거나 저장합니다.
     */
    void Engine::FSceneSerializer::Serialize(Core::FArchive& Archive, Engine::FWorldContext* Context) {
        Engine::FWorldSerializer::Serialize(Archive, Context);

        if (Archive.HasError() || Context == nullptr || (Archive.IsLoading() && !Archive.HasField("PerspectiveCamera"))) {
            return;
        }

        if (Archive.BeginObject("PerspectiveCamera")) {
            Context->GetEditorCamera().Serialize(Archive);
            Archive.EndObject();
        }
    }

}
