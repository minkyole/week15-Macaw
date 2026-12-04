/**
 * @file UDecalComponent.cpp
 * @brief 박스 영역에 색상·노멀 텍스처를 투영하고 데칼 프록시를 장면과 동기화합니다.
 * @ingroup Engine
 */

#include "Engine/Component/UDecalComponent.h"
#include "Core/Literals/UnitLiterals.h"
#include "Asset/UTexture2D.h"

#include "Asset/FAssetManager.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/FilePath.h"
#include "Engine/FDecalSceneProxy.h"
#include "Engine/FSceneInterface.h"
#include "Engine/UWorld.h"

#include <cmath>

using namespace Core::Literals;

namespace Engine {

    Engine::UDecalComponent::UDecalComponent()
		: mExtent{(0.25_m).GetBase(), (0.5_m).GetBase(), (0.5_m).GetBase()} {
    }

    Engine::UDecalComponent::~UDecalComponent() {
        UnregisterComponent();
    }

    const Core::FString& Engine::UDecalComponent::GetTexturePath() const {
        return mTexturePath;
    }

    bool Engine::UDecalComponent::SetTexturePath(const Core::FString& Path) {
        return SetDecalTexturePath(Path, false);
    }

    const Core::FString& Engine::UDecalComponent::GetNormalMapPath() const {
        return mNormalMapPath;
    }

    bool Engine::UDecalComponent::SetNormalMapPath(const Core::FString& Path) {
        return SetDecalTexturePath(Path, true);
    }

    void Engine::UDecalComponent::ResolveTexture() {
        mTexture = LoadTexture(mTexturePath, false);
        mNormalMap = LoadTexture(mNormalMapPath, true);
        SynchronizeDecal();
    }

    float Engine::UDecalComponent::GetNormalStrength() const {
        return mNormalStrength;
    }

    bool Engine::UDecalComponent::SetNormalStrength(float Strength) {
        if (!std::isfinite(Strength) || Strength < 0.0f || Strength > 8.0f) {
            return false;
        }

        mNormalStrength = Strength;
        SynchronizeDecal();

        return true;
    }

    const FVector& Engine::UDecalComponent::GetExtent() const {
        return mExtent;
    }

    bool Engine::UDecalComponent::SetExtent(const FVector& Extent) {
        if (!Extent.IsFinite() || Extent.x <= 0.0f || Extent.y <= 0.0f || Extent.z <= 0.0f) {
            return false;
        }

        mExtent = Extent;
        SynchronizeDecal();

        return true;
    }

    FMatrix Engine::UDecalComponent::GetDecalToWorld() const {
        return FMatrix::Scale(mExtent) * GetWorldMatrix();
    }

    float Engine::UDecalComponent::GetOpacity() const {
        return mOpacity;
    }

    bool Engine::UDecalComponent::SetOpacity(float Opacity) {
        if (!std::isfinite(Opacity) || Opacity < 0.0f || Opacity > 1.0f) {
            return false;
        }

        mOpacity = Opacity;
        SynchronizeDecal();

        return true;
    }

    Int32 Engine::UDecalComponent::GetSortOrder() const {
        return mSortOrder;
    }

    void Engine::UDecalComponent::SetSortOrder(Int32 SortOrder) {
        mSortOrder = SortOrder;
        SynchronizeDecal();
    }

    bool Engine::UDecalComponent::SetTransform(const FTransform& Transform) {
        if (!Engine::USceneComponent::SetTransform(Transform)) {
            return false;
        }

        SynchronizeDecal();

        return true;
    }

    void Engine::UDecalComponent::OnOwnerVisibilityChanged() {
        SynchronizeDecal();
    }

    void Engine::UDecalComponent::UnregisterComponent() {
        mTextureLoad.Reset();
        mNormalLoad.Reset();

        if (GetWorld() != nullptr && GetWorld()->GetScene() != nullptr) {
            GetWorld()->GetScene()->RemoveDecal(GetGuid());
        }

        mTexture = nullptr;
        mNormalMap = nullptr;
        Engine::UActorComponent::UnregisterComponent();
    }

    void Engine::UDecalComponent::SynchronizeDecal() {
        Engine::FSceneInterface* Scene{GetWorld() != nullptr ? GetWorld()->GetScene() : nullptr};

        if (Scene == nullptr) {
            return;
        }

        const FMatrix DecalToWorld{GetDecalToWorld()};
        FMatrix WorldToDecal{};

        const bool HasNormal{mNormalMap != nullptr && mNormalStrength > 0.0f};

        if ((mTexture == nullptr && !HasNormal) || mOpacity <= 0.0f || !IsOwnerVisible() || !DecalToWorld.TryInverse(WorldToDecal)) {
            Scene->RemoveDecal(GetGuid());

            return;
        }

        Scene->AddDecal({GetGuid(), DecalToWorld, WorldToDecal, mTexture, mOpacity, mSortOrder, mNormalMap, mNormalStrength});
    }

    void Engine::UDecalComponent::OnRegister() {
        ResolveTexture();
    }

    bool Engine::UDecalComponent::SetDecalTexturePath(const Core::FString& Path, bool NormalMap) {
        if (Path.find('\0') != Core::FString::npos) {
            return false;
        }

        const std::filesystem::path AssetPath{Core::FilePath::FromUtf8(Path).lexically_normal()};

        if (!Path.empty() && (Core::FilePath::GetContentMount(AssetPath) == Core::FilePath::EContentMount::Invalid || AssetPath.begin() == AssetPath.end() || *AssetPath.begin() == L".." || !AssetPath.has_filename() || AssetPath == L".")) {
            return false;
        }

        (NormalMap ? mNormalMapPath : mTexturePath) = Core::FilePath::ToGenericUtf8(AssetPath);
        ResolveTexture();

        return true;
    }

    Asset::UTexture2D* Engine::UDecalComponent::LoadTexture(const Core::FString& Path, bool NormalMap) {
        Asset::FAssetManager* Assets{GetWorld() != nullptr ? GetWorld()->GetAssets() : nullptr};
        const auto Weak{CoreUObject::MakeObjectRef(this)};

        const auto Apply{[Weak] {
            if (auto* Component{Weak.Get()}; Component != nullptr && Component->IsRegistered()) {
                Component->ResolveTexture();
            }
        }};

        return NormalMap ? mNormalLoad.ResolveLinearTexture(Assets, Path, Apply) : mTextureLoad.Resolve<Asset::UTexture2D>(Assets, Path, Apply);
    }

}
