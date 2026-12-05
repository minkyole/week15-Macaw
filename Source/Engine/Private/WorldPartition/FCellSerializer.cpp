#include "Engine/WorldPartition/FCellSerializer.h"
#include "Core/FAtomicFileWriter.h"
#include "Core/FilePath.h"
#include "Core/GuidHash.h"
#include "CoreUObject/Reflection/Cast.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Engine/AActor.h"
#include "Engine/FWorldContext.h"
#include "Engine/FStaticLightmap.h"
#include "Engine/Navigation/ARecastNavMesh.h"
#include "Engine/SceneSerializer.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"
#include "Engine/WorldPartition/FWorldPartitionManifest.h"
#include "Engine/WorldPartition/UWorldPartitionSubsystem.h"
#include "Serialization/JsonArchive.h"
#include "Serialization/MemoryArchive.h"

#include <algorithm>
#include <fstream>
#include <span>

namespace Engine {

	namespace {
		// 영속 액터 목록에서 구워진 네비메시 바이너리를 기록
		void SavePersistentNavigation(const Core::TArray<Engine::AActor*>& Actors, Serialization::FMemoryArchive& Archive) {
			for (Engine::AActor* Actor : Actors) {
				Engine::ARecastNavMesh* NavMesh{CoreUObject::Cast<Engine::ARecastNavMesh>(Actor)};

				if (NavMesh != nullptr && !NavMesh->IsPendingDestroy() && NavMesh->GetBakedNavMesh() != nullptr) {
					Archive.WriteBytes(NavMesh->GetGuid().mBytes);
					NavMesh->SerializeBakedNavMesh(Archive);
				}
			}
		}

		// 영속 레벨에 로드된 네비메시 액터로 바이너리를 복원
		void LoadPersistentNavigation(const Engine::ULevel& Level, Serialization::FMemoryArchive& Archive) {
			Core::TMap<Core::FGuid, Engine::ARecastNavMesh*, Core::FGuidHash> NavMeshes{};

			for (const auto& Actor : Level.GetActors()) {
				Engine::ARecastNavMesh* NavMesh{CoreUObject::Cast<Engine::ARecastNavMesh>(Actor.get())};

				if (NavMesh != nullptr) {
					NavMeshes.emplace(NavMesh->GetGuid(), NavMesh);
				}
			}

			while (!Archive.HasError() && Archive.GetRemainingBytes() != 0) {
				Core::FGuid Guid{Core::FGuid::Null()};
				const std::span<const Uint8> GuidBytes{Archive.ReadBytes(Guid.mBytes.size())};

				if (Archive.HasError()) {
					return;
				}

				std::ranges::copy(GuidBytes, Guid.mBytes.begin());
				Core::TMap<Core::FGuid, Engine::ARecastNavMesh*, Core::FGuidHash>::node_type Entry{NavMeshes.extract(Guid)};

				if (Entry.empty()) {
					Archive.SetError("Baked NavMesh references a missing or duplicate persistent actor");
					return;
				}

				Entry.mapped()->SerializeBakedNavMesh(Archive);
			}
		}
	}

	bool FCellSerializer::SaveCell(const std::filesystem::path& FilePath, const Engine::FCellIndex& CellIndex, const Core::TArray<Engine::AActor*>& Actors, Core::FString& OutError) {
		OutError.clear();

		Serialization::FJsonArchive Archive{Core::EArchiveMode::Saving};
		Uint32 Version{CurrentVersion};
		Int32 CellX{CellIndex.X};
		Int32 CellY{CellIndex.Y};

		Archive.Serialize("Version", Version);
		Archive.Serialize("CellX", CellX);
		Archive.Serialize("CellY", CellY);
		Engine::FWorldSerializer::SaveActors(Archive, Actors);

		if (Archive.HasError()) {
			OutError = Archive.GetError();

			return false;
		}

		const Core::FString Payload{Archive.ToString()};
		Core::FAtomicFileWriter Writer{};

		if (!Writer.Open(FilePath, OutError)) {
			return false;
		}

		Writer.GetStream().write(Payload.data(), static_cast<std::streamsize>(Payload.size()));

		return Writer.Commit(OutError);
	}

	bool FCellSerializer::LoadCellSync(const std::filesystem::path& FilePath, Engine::UWorld* TargetWorld, std::unique_ptr<Engine::ULevel>& OutLevel, Core::FString& OutError) {
		OutError.clear();
		OutLevel.reset();

		std::ifstream File{FilePath, std::ios::binary};

		if (!File.is_open()) {
			OutError = "Cannot open world partition cell file";

			return false;
		}

		const Core::FString Content{std::istreambuf_iterator<char>{File}, std::istreambuf_iterator<char>{}};
		Serialization::FJsonArchive Archive{Core::EArchiveMode::Loading};

		if (!Archive.Parse(Content)) {
			OutError = Archive.GetError();

			return false;
		}

		Engine::FCellIndex CellIndex{};
		Engine::FWorldIncrementalLoadState LoadState{};

		if (!BeginCellLoad(Archive, CellIndex, LoadState)) {
			OutError = Archive.HasError() ? Archive.GetError() : "Cannot begin cell load";

			return false;
		}

		Core::FString Label{};

		while (LoadState.mDeserializedActors < LoadState.mTotalActors) {
			if (!StepDeserializeActor(Archive, LoadState, Label)) {
				OutError = Archive.HasError() ? Archive.GetError() : "Failed to deserialize cell actor";

				return false;
			}
		}

		if (!FinalizeCellReferences(Archive, TargetWorld, LoadState)) {
			OutError = Archive.HasError() ? Archive.GetError() : "Failed to bind cell references";

			return false;
		}

		std::unique_ptr<Engine::ULevel> Level{CoreUObject::NewObject<Engine::ULevel>()};

		if (Level == nullptr) {
			OutError = "Cannot allocate streaming level";

			return false;
		}

		Level->SetName("Cell_" + std::to_string(CellIndex.X) + "_" + std::to_string(CellIndex.Y));

		while (LoadState.mRegisteredActors < LoadState.mPendingActors.size()) {
			if (!StepAddActorToLevel(Archive, Level.get(), LoadState, Label)) {
				OutError = Archive.HasError() ? Archive.GetError() : "Failed to attach actor to streaming level";

				return false;
			}
		}

		OutLevel = std::move(Level);

		return true;
	}

	bool FCellSerializer::BeginCellLoad(Core::FArchive& Archive, Engine::FCellIndex& OutCellIndex, Engine::FWorldIncrementalLoadState& State) {
		Uint32 Version{};
		Archive.Serialize("Version", Version);

		if (Archive.HasError() || Version != CurrentVersion) {
			if (!Archive.HasError()) {
				Archive.SetError("Unsupported cell file version");
			}

			return false;
		}

		Archive.Serialize("CellX", OutCellIndex.X);
		Archive.Serialize("CellY", OutCellIndex.Y);

		if (Archive.HasError()) {
			return false;
		}

		return Engine::FWorldSerializer::BeginActorsIncrementalLoad(Archive, State);
	}

	bool FCellSerializer::StepDeserializeActor(Core::FArchive& Archive, Engine::FWorldIncrementalLoadState& State, Core::FString& OutActorLabel) {
		return Engine::FWorldSerializer::StepDeserializeActor(Archive, State, OutActorLabel);
	}

	bool FCellSerializer::FinalizeCellReferences(Core::FArchive& Archive, const Engine::UWorld* World, Engine::FWorldIncrementalLoadState& State) {
		return Engine::FWorldSerializer::FinalizeActorsWithWorldContext(Archive, World, State);
	}

	bool FCellSerializer::StepAddActorToLevel(Core::FArchive& Archive, Engine::ULevel* TargetLevel, Engine::FWorldIncrementalLoadState& State, Core::FString& OutActorLabel) {
		return Engine::FWorldSerializer::StepRegisterActorToLevel(Archive, TargetLevel, State, OutActorLabel);
	}

	bool FCellSerializer::SavePersistentScene(const std::filesystem::path& FilePath, const Engine::FWorldContext* SourceContext, const Core::TArray<Engine::AActor*>& PersistentActors, Core::FString& OutError) {
		OutError.clear();

		Serialization::FJsonArchive Archive{Core::EArchiveMode::Saving};
		Engine::FWorldSerializer::SerializeFilteredWorld(Archive, SourceContext, PersistentActors);

		if (!Archive.HasError() && SourceContext != nullptr && Archive.BeginObject("PerspectiveCamera")) {
			Engine::FEditorCameraState Camera{SourceContext->GetEditorCamera()};
			Camera.Serialize(Archive);
			Archive.EndObject();
		}

		if (Archive.HasError()) {
			OutError = Archive.GetError();

			return false;
		}

		const Core::FString Json{Archive.ToString()};
		const std::span<const Uint8> JsonBytes{reinterpret_cast<const Uint8*>(Json.data()), Json.size()};
		Core::TArray<Uint8> Navigation{};
		Serialization::FMemoryArchive NavigationArchive{Navigation};
		SavePersistentNavigation(PersistentActors, NavigationArchive);

		if (NavigationArchive.HasError()) {
			OutError = NavigationArchive.GetError();

			return false;
		}

		Core::TArray<Uint8> CombinedPayload{};
		std::span<const Uint8> OutputBytes{JsonBytes};
        Core::TArray<Uint8> Lightmap{};
        if (const auto& StaticLightmap{SourceContext->GetWorld()->GetStaticLightmap()}; StaticLightmap != nullptr && !StaticLightmap->Write(Lightmap, OutError)) {
            return false;
        }

		if (!Navigation.empty() || !Lightmap.empty()) {
			if (!Engine::FSceneSerializer::BuildPayload(JsonBytes, Navigation, CombinedPayload, OutError, Lightmap)) {
				return false;
			}

			OutputBytes = CombinedPayload;
		}

		Core::FAtomicFileWriter Writer{};

		if (!Writer.Open(FilePath, OutError)) {
			return false;
		}

		Writer.GetStream().write(reinterpret_cast<const char*>(OutputBytes.data()), static_cast<std::streamsize>(OutputBytes.size()));

		return Writer.Commit(OutError);
	}

	std::unique_ptr<Engine::FWorldContext> FCellSerializer::LoadPersistentScene(const std::filesystem::path& FilePath, Asset::FAssetManager* Assets, Engine::EWorldType Type, Core::FString& OutError) {
		OutError.clear();

		std::ifstream File{FilePath, std::ios::binary};

		if (!File.is_open()) {
			OutError = "Cannot open world partition persistent scene";

			return nullptr;
		}

		const Core::FString RawContent{std::istreambuf_iterator<char>{File}, std::istreambuf_iterator<char>{}};
		const std::span<const Uint8> RawBytes{reinterpret_cast<const Uint8*>(RawContent.data()), RawContent.size()};
		std::span<const Uint8> Json{};
		std::span<const Uint8> Navigation{};
        std::span<const Uint8> Lightmap{};

		if (!Engine::FSceneSerializer::SplitPayload(RawBytes, Json, Navigation, OutError, &Lightmap)) {
			return nullptr;
		}

		Serialization::FJsonArchive Archive{Core::EArchiveMode::Loading};

		if (!Archive.Parse(Core::FString{reinterpret_cast<const char*>(Json.data()), Json.size()})) {
			OutError = Archive.GetError();

			return nullptr;
		}

		std::unique_ptr<Engine::FWorldContext> Context{std::make_unique<Engine::FWorldContext>(Type)};
		Context->GetWorld()->SetAssets(Assets);
		Engine::FWorldSerializer::Serialize(Archive, Context.get());

		if (!Archive.HasError() && Archive.HasField("PerspectiveCamera") && Archive.BeginObject("PerspectiveCamera")) {
			Context->GetEditorCamera().Serialize(Archive);
			Archive.EndObject();
		}

		if (Archive.HasError()) {
			OutError = Archive.GetError();

			return nullptr;
		}

		if (!Navigation.empty() && Context->GetWorld()->GetPersistentLevel() != nullptr) {
			Serialization::FMemoryArchive NavigationArchive{Navigation};
			LoadPersistentNavigation(*Context->GetWorld()->GetPersistentLevel(), NavigationArchive);

			if (NavigationArchive.HasError()) {
				OutError = NavigationArchive.GetError();

				return nullptr;
			}
		}

        std::shared_ptr<const Engine::FStaticLightmap> Data{};
        if (!Engine::FStaticLightmap::Read(Lightmap, Data, OutError)) {
            return nullptr;
        }
        Context->GetWorld()->SetStaticLightmap(std::move(Data));
		return Context;
	}

	bool FCellSerializer::TryLoadPartitionedScene(const std::filesystem::path& SourceScenePath, Asset::FAssetManager* Assets, Engine::EWorldType Type, bool EnforceFreshness, std::unique_ptr<Engine::FWorldContext>& OutContext, bool& OutHandledPartition, Core::FString& OutError) {
		OutContext.reset();
		OutHandledPartition = false;
		OutError.clear();

		if (SourceScenePath.empty()) {
			return false;
		}

		const std::filesystem::path ManifestPath{Engine::FWorldPartitionManifest::GetManifestPath(SourceScenePath)};
		std::error_code Code{};

		if (ManifestPath.empty() || !std::filesystem::is_regular_file(ManifestPath, Code)) {
			return false;
		}

		Engine::FWorldPartitionManifest Manifest{};

		if (!Manifest.LoadFromFile(ManifestPath, OutError)) {
			OutHandledPartition = true;

			return false;
		}

		if (!Manifest.mSettings.mEnabled) {
			return false;
		}

		OutHandledPartition = true;

		if (EnforceFreshness && std::filesystem::is_regular_file(SourceScenePath, Code) && Manifest.mSourceContentHash != 0ull) {
			const Uint64 CurrentHash{Engine::FWorldPartitionManifest::ComputeSourceSignature(SourceScenePath, Manifest.mSettings)};

			if (CurrentHash != Manifest.mSourceContentHash) {
				OutError = "World Partition build is out of date. Please run Build World Partition before playing.";

				return false;
			}
		}

		const std::filesystem::path PersistentPath{ManifestPath.parent_path() / Core::FilePath::FromUtf8(Manifest.mPersistentScenePath)};
		std::unique_ptr<Engine::FWorldContext> Context{LoadPersistentScene(PersistentPath, Assets, Type, OutError)};

		if (Context == nullptr || Context->GetWorld() == nullptr) {
			return false;
		}

		Engine::UWorldPartitionSubsystem* Partition{Context->GetWorld()->GetSubsystem<Engine::UWorldPartitionSubsystem>()};

		if (Partition == nullptr || !Partition->InitializeFromManifest(ManifestPath, OutError)) {
			if (OutError.empty()) {
				OutError = "Could not initialize World Partition subsystem from manifest";
			}

			return false;
		}

		OutContext = std::move(Context);

		return true;
	}

}
