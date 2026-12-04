#pragma once

#include "Asset/UMaterial.h"
#include "Core/GuidHash.h"
#include "UMaterialInstance.generated.h"

namespace Asset {
    struct FMaterialParameterOverride {
        Core::FGuid mId{Core::FGuid::Null()};
        Asset::EMaterialExpression mType{};
        FVector4 mValue{};
        Core::FGuid mTexture{Core::FGuid::Null()};

        bool operator==(const Asset::FMaterialParameterOverride& Other) const = default;
    };

    UCLASS()
    class UMaterialInstance final : public Asset::UMaterial {
        GENERATED_BODY()

    public:
        UMaterialInstance() = default;
        ~UMaterialInstance() override = default;

    public:
        Asset::UMaterial* GetParent() const;
        bool SetParent(Asset::UMaterial& Parent, Core::FString& Error);

        const Core::TArray<Asset::FMaterialParameterOverride>& GetOverrides() const;
        bool SetOverrides(Core::TArray<Asset::FMaterialParameterOverride> Overrides, Core::FString& Error, Asset::FAssetManager* Assets = nullptr, bool DeferTextures = false);

        const Core::FGuid& GetPreviewMeshGuid() const;
        void SetPreviewMeshGuid(const Core::FGuid& Guid);

    private:
        const Asset::UMaterial* GetGraphSource() const override;
        Core::FRevision GetGraphOverridesRevision() const override;
        void ApplyGraphParameterOverrides(const Asset::FMaterialGraphProgram& Program, std::span<FVector4> Values) const override;
        Asset::UTexture2D* GetGraphTextureOverride(const Core::FGuid& ParameterId, bool LoadNow, bool& Pending) const override;

    private:
        CoreUObject::TObjectRef<Asset::UMaterial> mParent{};
        Core::TArray<Asset::FMaterialParameterOverride> mOverrides{};
        Core::TMap<Core::FGuid, Asset::UMaterial::FTextureReference, Core::FGuidHash> mTextureOverrides{};
        Core::FRevision mOverridesRevision{};
        Core::FGuid mPreviewMeshGuid{Core::FGuid::Null()};
    };
}
