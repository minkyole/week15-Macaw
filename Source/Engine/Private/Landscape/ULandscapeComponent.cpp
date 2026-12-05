#include "Engine/Landscape/ULandscapeComponent.h"

#include "Asset/FAssetManager.h"
#include "Asset/UMaterial.h"
#include "Asset/UStaticMesh.h"
#include "Asset/UTexture2D.h"
#include "Core/FilePath.h"
#include "Core/Math/FRay.h"
#include "Core/Math/MathUtility.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/EPrimitiveType.h"
#include "Engine/FPrimitiveSceneProxy.h"
#include "Engine/Landscape/ALandscape.h"
#include "Engine/Landscape/ALandscapeStreamingProxy.h"
#include "Engine/Landscape/FLandscapeComponentSceneProxy.h"
#include "Engine/Landscape/ULandscapeHeightfieldCollisionComponent.h"
#include "Engine/Landscape/ULandscapeSubsystem.h"
#include "Engine/UWorld.h"
#include "PhysicsRuntime/UBodySetup.h"

#include <algorithm>
#include <utility>

namespace Engine {

    ULandscapeComponent::ULandscapeComponent() {
        Engine::USceneComponent::SetMobility(Engine::EComponentMobility::Static);
        SetCollisionPreset(PhysicsRuntime::ECollisionPreset::NoCollision);
    }

    Engine::EPrimitiveType ULandscapeComponent::GetPrimitiveType() const {
        return Engine::EPrimitiveType::Count;
    }

    Asset::UStaticMesh* ULandscapeComponent::GetStaticMesh() const {
        return mGrid.get();
    }

    const Asset::FMeshData& ULandscapeComponent::GetMeshData() const {
        static const Asset::FMeshData Empty{};
        const auto* Mesh{GetStaticMesh()};

        return Mesh != nullptr ? Mesh->GetMeshData() : Empty;
    }

    FBox ULandscapeComponent::GetWorldBounds() const {
        return mBaseGrid != nullptr && mHeightmapRegion.mTexture.IsValid() ? mLocalBounds.Transformed(GetWorldMatrix()) : Engine::UPrimitiveComponent::GetWorldBounds();
    }

    bool ULandscapeComponent::Raycast(const FRay& Ray, float& Distance) const {
        FMatrix Inverse{};
        const auto& Region{GetHeightmapRegion()};
        const auto* Texture{Region.mTexture.Get()};

        if (mGrid == nullptr || Texture == nullptr || !GetWorldBounds().Intersects(Ray, Distance) || !GetWorldMatrix().TryInverse(Inverse)) {
            return false;
        }

        const FRay LocalRay{Inverse.TransformPosition(Ray.mOrigin), Inverse.TransformVector(Ray.mDirection)};

        if (!mLocalBounds.Intersects(LocalRay, Distance)) {
            return false;
        }

        const Asset::FMeshData& Mesh{GetMeshData()};
        const auto& Indices{Mesh.GetIndices()};
        const auto GetPosition{[&](Uint32 Index) {
            FVector Position{Mesh.GetPositions()[Index]};
            Position.z += Region.ReadHeight(*Texture, Index % Region.mSamplesPerSide, Index / Region.mSamplesPerSide);

            return Position;
        }};
        bool Found{};
        const auto TestTriangle{[&](const FVector& A, const FVector& B, const FVector& C) {
            float HitDistance{};

            if (Core::Math::IntersectTriangle(LocalRay, A, B, C, HitDistance) && HitDistance < Distance) {
                Distance = HitDistance;
                Found = true;
            }
        }};

        for (Index_t Index{}; Index < Indices.size(); Index += 3) {
            TestTriangle(GetPosition(Indices[Index]), GetPosition(Indices[Index + 1]), GetPosition(Indices[Index + 2]));
        }

        return Found;
    }

    std::unique_ptr<Engine::FPrimitiveSceneProxy> ULandscapeComponent::CreateSceneProxy() const {
        const auto* Owner{CoreUObject::Cast<Engine::ALandscapeProxy>(GetOwner())};
        const auto& Region{GetHeightmapRegion()};
        auto Texture{Owner != nullptr ? Owner->RetainHeightmap(Region.mTexture) : nullptr};

        if (mGrid == nullptr || Texture == nullptr) {
            return {};
        }

        const FVector2 Origin{static_cast<float>(Region.mOriginX), static_cast<float>(Region.mOriginY)};

        // 루트 Landscape ID와 전역 타일 좌표로 StreamingProxy를 넘어 이웃을 찾습니다.
        const auto* StreamingProxy{CoreUObject::Cast<Engine::ALandscapeStreamingProxy>(Owner)};
        const Engine::ALandscape* Landscape{StreamingProxy != nullptr ? StreamingProxy->GetLandscapeActor().Get() : CoreUObject::Cast<Engine::ALandscape>(Owner)};

        // 1×1 섹션에서 LOD 모핑을 적용합니다. 0은 기본 높이 처리 경로를 뜻합니다.
        const Uint32 BaseQuads{mSections.size() == 1u ? mQuadsPerSide : 0u};
        const bool HasHoles{mGrid != mBaseGrid};
        const bool SetTessFlag{UsesCollisionTessFlag()};
        auto SurfaceGrid{HasHoles && !SetTessFlag ? Engine::CreateLandscapeSurfaceGrid(mQuadsPerSide, mQuadHoleMasks) : mBaseGrid};
        if (SurfaceGrid == nullptr) {
            return {};
        }

        const Engine::FLandscapeTileLocation TileLocation{Landscape != nullptr ? Landscape->GetGuid() : Core::FGuid{}, mTileX, mTileY, BaseQuads};
        auto LodGrids{BaseQuads != 0u ? Engine::AcquireLandscapeGridLods(BaseQuads) : nullptr};
        Engine::FLandscapeHoleMask HoleMask{HasHoles ? Engine::FLandscapeHoleMask{mQuadHoleMasks, mQuadsPerSide, SetTessFlag} : Engine::FLandscapeHoleMask{}};
        auto Proxy{std::make_unique<Engine::FLandscapeComponentSceneProxy>(
            SurfaceGrid, std::move(Texture), Origin, Region.mHeightEncoding, std::move(LodGrids),
            TileLocation, std::move(HoleMask), mWeightmapData)};
        InitializeSceneProxy(*Proxy);
        Proxy->mMesh = SurfaceGrid.get();
        Proxy->mMaterial = mWeightmapData.mMaterial;
        if (!mMaterialPath.empty()) {
            Asset::FAssetManager* Assets{GetWorld() != nullptr ? GetWorld()->GetAssets() : nullptr};
            const auto Weak{CoreUObject::MakeObjectRef(const_cast<Engine::ULandscapeComponent*>(this))};
            auto* Material{mMaterialLoad.Resolve<Asset::UMaterial>(Assets, mMaterialPath, [Weak] {
                if (auto* Component{Weak.Get()}; Component != nullptr && Component->IsRegistered()) {
                    Component->MarkRenderStateDirty();
                }
            })};

            if (Material != nullptr) {
                Proxy->mMaterial = Material;
            }
        }

        return Proxy;
    }

    bool ULandscapeComponent::ShouldCreateRenderState() const {
        return mGrid != nullptr && mHeightmapRegion.mTexture.IsValid();
    }

    Engine::ULandscapeHeightfieldCollisionComponent* ULandscapeComponent::GetCollisionComponent() const {
        return mCollisionComponent.Get();
    }

    const Engine::FLandscapeHeightmapRegion& ULandscapeComponent::GetHeightmapRegion() const {
        return mHeightmapRegion;
    }

    const Engine::FLandscapeWeightmapData& ULandscapeComponent::GetWeightmapData() const {
        return mWeightmapData;
    }

    bool ULandscapeComponent::UsesCollisionTessFlag() const {
        const auto* Owner{CoreUObject::Cast<Engine::ALandscapeProxy>(GetOwner())};
        return Owner == nullptr || Owner->mSetCollisionTessFlag;
    }

    Uint8 ULandscapeComponent::GetQuadHoleMask(Uint32 X, Uint32 Y) const {
        const Index_t Index{static_cast<Index_t>(Y) * mQuadsPerSide + X};
        return X < mQuadsPerSide && Y < mQuadsPerSide && Index < mQuadHoleMasks.size() ? mQuadHoleMasks[Index] : Uint8{0};
    }

    bool ULandscapeComponent::SetQuadHoleMasks(Core::TArray<Uint8> QuadHoleMasks) {
        if (QuadHoleMasks == mQuadHoleMasks) {
            return true;
        }

        std::shared_ptr<Asset::UStaticMesh> Grid{};
        if (!BuildPickingGrid(QuadHoleMasks, Grid)) {
            return false;
        }

        mQuadHoleMasks = std::move(QuadHoleMasks);
        mGrid = std::move(Grid);
        Engine::UWorld::MarkRaycastStructureChanged();
        MarkRenderStateDirty();

        if (auto* Collision{GetCollisionComponent()}; Collision != nullptr) {
            Collision->RefreshHeightfield();
        }

        return true;
    }

    Int32 ULandscapeComponent::GetTileX() const {
        return mTileX;
    }

    bool ULandscapeComponent::SetTileX(Int32 X) {
        return SetTileCoordinates(X, mTileY);
    }

    Int32 ULandscapeComponent::GetTileY() const {
        return mTileY;
    }

    bool ULandscapeComponent::SetTileY(Int32 Y) {
        return SetTileCoordinates(mTileX, Y);
    }

    const Core::TArray<Engine::FLandscapeSection>& ULandscapeComponent::GetSections() const {
        return mSections;
    }

    void ULandscapeComponent::SetSections(Core::TArray<Engine::FLandscapeSection> Sections) {
        mSections = std::move(Sections);
    }

    void ULandscapeComponent::SetQuadsPerSide(Uint32 Quads) {
        mQuadsPerSide = Quads;
    }

    void ULandscapeComponent::OnRegister() {
        if (auto* Proxy{CoreUObject::Cast<Engine::ALandscapeProxy>(GetOwner())}; Proxy != nullptr) {
            Proxy->RegisterLandscapeComponent(*this);
        }

        mBaseGrid = Engine::AcquireLandscapeGrid(mQuadsPerSide);
        if (!BuildPickingGrid(mQuadHoleMasks, mGrid)) {
            mQuadHoleMasks.clear();
            mGrid = mBaseGrid;
        }

        UpdateTile();

        if (auto* Subsystem{GetLandscapeSubsystem()}; Subsystem != nullptr) {
            Subsystem->RegisterLandscapeComponent(*this);
        }
    }

    void ULandscapeComponent::OnUnregister() {
        if (auto* Subsystem{GetLandscapeSubsystem()}; Subsystem != nullptr) {
            Subsystem->UnregisterLandscapeComponent(*this);
        }

        const auto PreviousTexture{mHeightmapRegion.mTexture};
        mHeightmapRegion = {};
        mWeightmapData = {};
        mGrid.reset();
        mBaseGrid.reset();

        if (auto* Proxy{CoreUObject::Cast<Engine::ALandscapeProxy>(GetOwner())}; Proxy != nullptr) {
            Proxy->UnregisterLandscapeComponent(*this);
            Proxy->ReleaseUnusedHeightmap(PreviousTexture);
        }
    }

    bool ULandscapeComponent::SetTileCoordinates(Int32 X, Int32 Y) {
        if (X < 0 || Y < 0) {
            return false;
        }

        if (X == mTileX && Y == mTileY) {
            return true;
        }

        auto* Subsystem{GetLandscapeSubsystem()};

        if (Subsystem != nullptr) {
            Subsystem->UnregisterLandscapeComponent(*this);
        }

        mTileX = X;
        mTileY = Y;
        UpdateTile();

        if (Subsystem != nullptr) {
            Subsystem->RegisterLandscapeComponent(*this);
        }

        return true;
    }

    Engine::ULandscapeSubsystem* ULandscapeComponent::GetLandscapeSubsystem() const {
        const auto* World{GetWorld()};

        return World != nullptr ? World->GetSubsystem<Engine::ULandscapeSubsystem>() : nullptr;
    }

    void ULandscapeComponent::UpdateTile() {
        auto* Owner{CoreUObject::Cast<Engine::ALandscapeProxy>(GetOwner())};

        if (mBaseGrid == nullptr || Owner == nullptr) {
            return;
        }

        const auto PreviousTexture{mHeightmapRegion.mTexture};
        const Uint32 TileX{static_cast<Uint32>(mTileX)};
        const Uint32 TileY{static_cast<Uint32>(mTileY)};
        mHeightmapRegion = Owner->AcquireHeightmapRegion(TileX, TileY, mQuadsPerSide);
        mWeightmapData = Owner->AcquireWeightmap(TileX, TileY, mQuadsPerSide);
        if (PreviousTexture != mHeightmapRegion.mTexture) {
            Owner->ReleaseUnusedHeightmap(PreviousTexture);
        }

        if (const auto* Texture{mHeightmapRegion.mTexture.Get()}; Texture != nullptr) {
            mLocalBounds = mHeightmapRegion.GetBounds(*Texture, mBaseGrid->GetMeshData().GetBounds());
        }

        UpdateTilePlacement();
        MarkRenderStateDirty();

        if (auto* Collision{GetCollisionComponent()}; Collision != nullptr) {
            Collision->RefreshHeightfield();
        }
    }

    void ULandscapeComponent::RefreshHeightmap(const Engine::FLandscapeHeightEncoding& Encoding, bool HeightsChanged) {
        mHeightmapRegion.mHeightEncoding = Encoding;

        if (HeightsChanged) {
            const auto* Texture{mHeightmapRegion.mTexture.Get()};
            if (mBaseGrid != nullptr && Texture != nullptr) {
                mLocalBounds = mHeightmapRegion.GetBounds(*Texture, mBaseGrid->GetMeshData().GetBounds());
            }

            mHeightmapCollisionDirty = true;
        }

        MarkRenderStateDirty();
    }

    void ULandscapeComponent::FinishHeightmapCollision() {
        if (!mHeightmapCollisionDirty) {
            return;
        }

        mHeightmapCollisionDirty = false;
        if (auto* Collision{GetCollisionComponent()}) {
            Collision->RefreshHeightfield();
        }
    }

    bool ULandscapeComponent::BuildPickingGrid(const Core::TArray<Uint8>& QuadHoleMasks, std::shared_ptr<Asset::UStaticMesh>& Grid) const {
        if (!QuadHoleMasks.empty() && (QuadHoleMasks.size() != static_cast<Index_t>(mQuadsPerSide) * mQuadsPerSide ||
            std::ranges::any_of(QuadHoleMasks, [](Uint8 Mask) { return Mask > PhysicsRuntime::HeightFieldQuadHole; }))) {
            return false;
        }

        Grid = mBaseGrid;
        if (mBaseGrid == nullptr || std::ranges::none_of(QuadHoleMasks, [](Uint8 Mask) { return Mask != 0; })) {
            return true;
        }
        if (std::ranges::all_of(QuadHoleMasks, [](Uint8 Mask) { return Mask == PhysicsRuntime::HeightFieldQuadHole; })) {
            Grid.reset();
            return true;
        }

        Grid = Engine::AcquireLandscapeGrid(mQuadsPerSide, UsesCollisionTessFlag(), QuadHoleMasks);
        return Grid != nullptr;
    }

    void ULandscapeComponent::UpdateTilePlacement() {
        auto* Owner{GetOwner()};

        if (Owner == nullptr || mBaseGrid == nullptr) {
            return;
        }

        auto* Root{Owner->GetRootComponent()};
        const auto* Proxy{CoreUObject::Cast<Engine::ALandscapeStreamingProxy>(Owner)};
        const Int32 RegionStartX{Proxy != nullptr ? Proxy->GetRegionStartX() : 0};
        const Int32 RegionStartY{Proxy != nullptr ? Proxy->GetRegionStartY() : 0};

        if (Proxy != nullptr && Root != nullptr && Root != this && GetAttachParent() != Root) {
            SetAttachParent(Root);
        }

        const float TileSize{Engine::LandscapeQuadSize.GetBase() * mQuadsPerSide};
        FTransform Transform{Owner->GetActorTransform()};
        Transform.mLocation = Transform.TransformPosition({TileSize * (mTileX - RegionStartX), TileSize * (mTileY - RegionStartY), 0.0f});
        SetTransform(Transform);
    }

}
