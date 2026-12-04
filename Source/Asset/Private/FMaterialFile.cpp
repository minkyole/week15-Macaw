/**
 * @file FMaterialFile.cpp
 * @brief 재질 직렬화와 프로젝트 참조 검증을 구현합니다.
 * @ingroup Asset
 */

#include "FMaterialFile.h"
#include "FMaterialAssetData.h"
#include "Asset/FAssetManager.h"
#include "Asset/UMaterial.h"
#include "Asset/FAssetFile.h"
#include "Asset/MaterialGraph/UMaterialInstance.h"
#include "Core/FilePath.h"
#include "Serialization/MemoryArchive.h"

#include <algorithm>
#include <utility>

namespace Asset {
    void Asset::FMaterialFile::SerializeInstance(Serialization::FMemoryArchive& Archive, Core::FGuid& Parent, Core::TArray<Asset::FMaterialParameterOverride>& Overrides, Core::FGuid& PreviewMesh) {
        constexpr Uint32 InitialVersion{1};
        constexpr Uint32 PreviewMeshVersion{2};
        constexpr Uint32 TextureOverrideVersion{3};
        Uint32 Version{PreviewMesh.IsValid() ? PreviewMeshVersion : InitialVersion};
        if (!Archive.IsLoading() && std::ranges::find(Overrides, Asset::EMaterialExpression::TextureObjectParameter, &Asset::FMaterialParameterOverride::mType) != Overrides.end()) {
            Version = TextureOverrideVersion;
        }

        Archive.Serialize("Version", Version);
        if (Archive.HasError() || Version < InitialVersion || Version > TextureOverrideVersion) {
            Archive.SetError("Unsupported Material Instance asset version.");

            return;
        }

        Archive.Serialize("Parent", Parent);
        Uint32 Count{static_cast<Uint32>(Overrides.size())};
        Archive.Serialize("OverrideCount", Count);
        if (Archive.HasError() || !Parent.IsValid() || Count > Asset::FMaterialGraph::MaxExpressions) {
            Archive.SetError("Invalid Material Instance asset data.");

            return;
        }

        if (Archive.IsLoading()) {
            Overrides.resize(Count);
        }

        for (auto& Override : Overrides) {
            Uint32 Type{static_cast<Uint32>(Override.mType)};
            Archive.Serialize("Parameter", Override.mId);
            Archive.Serialize("Type", Type);
            Override.mType = static_cast<Asset::EMaterialExpression>(Type);
            if (Override.mType == Asset::EMaterialExpression::TextureObjectParameter) {
                if (Version < TextureOverrideVersion) {
                    Archive.SetError("Texture overrides require a newer Material Instance version.");

                    return;
                }

                Archive.Serialize("TextureOverride", Override.mTexture);
            } else {
                Archive.Serialize("Value", Override.mValue);
            }
        }

        bool HasPreviewMesh{Version == PreviewMeshVersion || PreviewMesh.IsValid()};
        if (Version >= TextureOverrideVersion) {
            Archive.Serialize("HasPreviewMesh", HasPreviewMesh);
        }

        if (HasPreviewMesh) {
            Archive.Serialize("PreviewMesh", PreviewMesh);
        }
    }

    /**
     * @brief 단일 머티리얼 설정과 텍스처 참조를 읽고 검증합니다.
     */
    bool Asset::FMaterialFile::Load(const std::filesystem::path& Path, Asset::FAssetManager& Assets, Asset::UMaterial& Material, Core::FString& Error, bool DeferTextures) {
        Core::TArray<Uint8> Payload{};

        if (!Assets.ReadAssetPayload(Path, Asset::EAssetType::Material, Payload, Error)) {
            return false;
        }

        Serialization::FMemoryArchive Archive{static_cast<const Core::TArray<Uint8>&>(Payload)};
        Asset::FMaterialAssetData Data{};
        Data.Serialize(Archive);

        if (Archive.HasError() || Archive.GetRemainingBytes() != 0) {
            Error = Archive.HasError() ? Archive.GetError() : "Unexpected material asset data";

            return false;
        }

        Asset::EAssetType Type{};
        Core::FGuid Guid{Core::FGuid::Null()};

        if (!Asset::FAssetFile::GetIdentity(Path, Type, Guid, Error) || (Guid.IsValid() && !Material.RestoreGuid(Guid))) {
            return false;
        }

        return Data.ValidateReferences(Assets, Error) && Data.ApplyTo(Material, Error, &Assets, DeferTextures) && (DeferTextures || Material.ResolveTexture(Assets, Error));
    }

    /**
     * @brief 설정을 기록한 임시 파일로 기존 재질 에셋 파일을 교체합니다.
     */
    bool Asset::FMaterialFile::Save(const std::filesystem::path& Path, const Asset::FAssetManager& Assets, const Asset::UMaterial& Material, Core::FString& Error) {
        Error.clear();

        Asset::FMaterialAssetData Data{Material};

        if (!Data.ValidateReferences(Assets, Error)) {
            return false;
        }

        Core::TArray<Uint8> Payload{};
        Serialization::FMemoryArchive Archive{Payload};

        Data.Serialize(Archive);

        if (Archive.HasError()) {
            Error = Archive.GetError();

            return false;
        }

        return Asset::FAssetFile::Save(Path, Asset::EAssetType::Material, Payload, Error, Material.GetGuid());
    }

    bool Asset::FMaterialFile::LoadInstance(const std::filesystem::path& Path, Asset::FAssetManager& Assets, Asset::UMaterialInstance& Instance, Core::FString& Error, bool DeferTextures) {
        Core::TArray<Uint8> Payload{};
        if (!Assets.ReadAssetPayload(Path, Asset::EAssetType::MaterialInstance, Payload, Error)) {
            return false;
        }

        Serialization::FMemoryArchive Archive{std::as_const(Payload)};
        Core::FGuid ParentGuid{Core::FGuid::Null()};
        Core::FGuid PreviewMesh{Core::FGuid::Null()};
        Core::TArray<Asset::FMaterialParameterOverride> Overrides{};
        SerializeInstance(Archive, ParentGuid, Overrides, PreviewMesh);
        if (Archive.HasError() || Archive.GetRemainingBytes() != 0) {
            Error = Archive.HasError() ? Archive.GetError() : "Unexpected Material Instance asset data.";

            return false;
        }

        const auto ParentPath{Assets.FindAssetPath(ParentGuid, Error)};
        Asset::EAssetType Type{};
        if (ParentPath.empty() || !Asset::FAssetFile::GetType(Assets.ResolvePath(ParentPath, Error), Type, Error) || Type != Asset::EAssetType::Material) {
            Error = "Cannot resolve the parent Material: " + ParentGuid.ToString();

            return false;
        }

        Asset::UMaterial* Parent{Assets.LoadMaterial(ParentPath, Error)};
        if (Parent == nullptr || Parent->GetGuid() != ParentGuid) {
            Error = "Cannot load the parent Material: " + ParentGuid.ToString();

            return false;
        }

        Core::FGuid Guid{Core::FGuid::Null()};
        if (!Asset::FAssetFile::GetIdentity(Path, Type, Guid, Error) || !Instance.RestoreGuid(Guid)) {
            return false;
        }

        if (!Instance.SetName(Core::FilePath::ToUtf8(Path.stem())) || !Instance.SetParent(*Parent, Error) || !Instance.SetOverrides(std::move(Overrides), Error, &Assets, DeferTextures)) {
            return false;
        }

        Instance.SetPreviewMeshGuid(PreviewMesh);

        return true;
    }

    bool Asset::FMaterialFile::SaveInstance(const std::filesystem::path& Path, const Asset::UMaterialInstance& Instance, const Core::FGuid& Guid, Core::FString& Error) {
        Core::FGuid ParentGuid{Instance.GetParent()->GetGuid()};
        Core::FGuid PreviewMesh{Instance.GetPreviewMeshGuid()};
        auto Overrides{Instance.GetOverrides()};
        Core::TArray<Uint8> Payload{};
        Serialization::FMemoryArchive Archive{Payload};
        SerializeInstance(Archive, ParentGuid, Overrides, PreviewMesh);
        if (Archive.HasError()) {
            Error = Archive.GetError();

            return false;
        }

        return Asset::FAssetFile::Save(Path, Asset::EAssetType::MaterialInstance, Payload, Error, Guid);
    }
}
