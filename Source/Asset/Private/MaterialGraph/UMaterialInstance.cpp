#include "Asset/MaterialGraph/UMaterialInstance.h"
#include "Asset/FAssetManager.h"
#include "Asset/UTexture2D.h"

#include <algorithm>
#include <cmath>
#include <utility>

using namespace Asset;

UMaterial* UMaterialInstance::GetParent() const {
    return mParent.Get();
}

bool UMaterialInstance::SetParent(UMaterial& Parent, Core::FString& Error) {
    Error.clear();

    if (Parent.IsA(UMaterialInstance::StaticClass()) || !Parent.GetMaterialGraph()) {
        Error = "A Material Instance requires a parent Material with a graph.";

        return false;
    }

    if (mParent.GetGuid() != Parent.GetGuid()) {
        mOverrides.clear();
        mTextureOverrides.clear();
        mOverridesRevision = Core::FRevision::Next();
    }

    mParent = &Parent;

    return true;
}

const Core::TArray<FMaterialParameterOverride>& UMaterialInstance::GetOverrides() const {
    return mOverrides;
}

bool UMaterialInstance::SetOverrides(Core::TArray<FMaterialParameterOverride> Overrides, Core::FString& Error, FAssetManager* Assets, bool DeferTextures) {
    Error.clear();

    if (Overrides.size() > FMaterialGraph::MaxExpressions) {
        Error = "Too many Material Instance parameter overrides.";

        return false;
    }

    for (auto Current{Overrides.begin()}; Current != Overrides.end(); ++Current) {
        const auto& Override{*Current};
        const bool Texture{Override.mType == EMaterialExpression::TextureObjectParameter};
        const bool Numeric{Override.mType == EMaterialExpression::ScalarParameter || Override.mType == EMaterialExpression::VectorParameter};
        const bool ValidValue{Texture ? Override.mTexture.IsValid() && Assets != nullptr : Numeric && std::ranges::all_of(Override.mValue.ToArray(), [](float Value) {
            return std::isfinite(Value);
        })};
        if (!Override.mId.IsValid() || !ValidValue) {
            Error = "Invalid Material Instance parameter override.";

            return false;
        }

        if (std::find_if(Overrides.begin(), Current, [&Override](const FMaterialParameterOverride& Other) {
            return Other.mId == Override.mId;
        }) != Current) {
            Error = "Duplicate Material Instance parameter ID.";

            return false;
        }
    }

    decltype(mTextureOverrides) Textures{};

    for (const auto& Override : Overrides) {
        if (Override.mType == EMaterialExpression::TextureObjectParameter) {
            FTextureReference Reference{Override.mTexture};

            if (!DeferTextures) {
                Core::FString TextureError{};
                Reference.mObject = Assets->LoadTextureByGuid(Reference.mGuid, TextureError);
            }

            Textures.emplace(Override.mId, std::move(Reference));
        }
    }
    mTextureOverrides = std::move(Textures);

    if (mOverrides != Overrides) {
        mOverrides = std::move(Overrides);
        mOverridesRevision = Core::FRevision::Next();
    }

    return true;
}

const Core::FGuid& UMaterialInstance::GetPreviewMeshGuid() const {
    return mPreviewMeshGuid;
}

void UMaterialInstance::SetPreviewMeshGuid(const Core::FGuid& Guid) {
    mPreviewMeshGuid = Guid;
}

const UMaterial* UMaterialInstance::GetGraphSource() const {
    return GetParent();
}

Core::FRevision UMaterialInstance::GetGraphOverridesRevision() const {
    return mOverridesRevision;
}

void UMaterialInstance::ApplyGraphParameterOverrides(const FMaterialGraphProgram& Program, std::span<FVector4> Values) const {
    for (Index_t Index{}; Index < Program.mParameters.size(); ++Index) {
        const auto& Parameter{Program.mParameters[Index]};
        const auto Override{std::ranges::find(mOverrides, Parameter.mId, &FMaterialParameterOverride::mId)};
        if (Override != mOverrides.end() && Override->mType == Parameter.mType) {
            Values[Index] = Override->mValue;
        }
    }
}

UTexture2D* UMaterialInstance::GetGraphTextureOverride(const Core::FGuid& ParameterId, bool LoadNow, bool& Pending) const {
    const auto Texture{mTextureOverrides.find(ParameterId)};

    return Texture == mTextureOverrides.end() ? nullptr : ResolveGraphTexture(Texture->second, LoadNow, Pending);
}
