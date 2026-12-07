#pragma once

#include "Core/Literals/QuantityTypes.h"
#include "Engine/Navigation/ANavigationData.h"

#include <functional>
#include <memory>

#include "ARecastNavMesh.generated.h"

class dtNavMesh;

namespace Serialization {
    class FMemoryArchive;
}

namespace Engine {

    class FPImplRecastNavMesh;

    UCLASS()
    class ARecastNavMesh final : public Engine::ANavigationData {
        GENERATED_BODY()

    public:
        using FBakedNavMesh = std::shared_ptr<const dtNavMesh>;

    public:
        ARecastNavMesh();
        ~ARecastNavMesh() override;

    public:
        Core::FLength GetAgentRadius() const;
        Core::FLength GetAgentHeight() const;
        Core::FLength GetMaxStepHeight() const;
        Core::FAngle GetMaxSlopeAngle() const;

        Core::FLength GetCellSize() const;
        Core::FLength GetCellHeight() const;
        Int32 GetTileSizeInCells() const;

        bool BuildNavigation(const Core::TArray<FBox>& Bounds, Core::FString& Error) override;
        bool PostDuplicate(const CoreUObject::UObject* Source, const CoreUObject::FObjectDuplicationContext* Context) override;
        Engine::FNavigationPath FindPath(const FVector& Start, const FVector& Goal) const override;
        bool FindNearestPolygonCenter(const FVector& Location, FVector& OutCenter, const std::function<bool(const FVector&)>& IsUsable) const;
        bool TraceNavigation(const FVector& Start, const FVector& End, float VerticalExtent, float& Fraction, FVector& Normal) const;
        void DrawNavigation(Engine::FPrimitiveDrawInterface& DrawInterface) const override;

        Engine::ARecastNavMesh::FBakedNavMesh GetBakedNavMesh() const;
        bool SetBakedNavMesh(Engine::ARecastNavMesh::FBakedNavMesh Mesh, Core::FString& Error);
        void SerializeBakedNavMesh(Serialization::FMemoryArchive& Archive);

    private:
        UPROPERTY(Edit, Serialize, Category = "Agent")
        Core::FLength mAgentRadius{};

        UPROPERTY(Edit, Serialize, Category = "Agent")
        Core::FLength mAgentHeight{};

        UPROPERTY(Edit, Serialize, Category = "Agent")
        Core::FLength mMaxStepHeight{};

        UPROPERTY(Edit, Serialize, Category = "Agent", Meta = (DisplayUnit = "deg"))
        Core::FAngle mMaxSlopeAngle{};

        UPROPERTY(Edit, Serialize, Category = "Generation")
        Core::FLength mCellSize{};

        UPROPERTY(Edit, Serialize, Category = "Generation")
        Core::FLength mCellHeight{};

        UPROPERTY(Edit, Serialize, Category = "Generation")
        Int32 mTileSizeInCells{};

        std::unique_ptr<Engine::FPImplRecastNavMesh> mImpl{};
    };

}
