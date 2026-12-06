#include "Engine/FStaticLightmap.h"
#include "Asset/FAssetManager.h"
#include "Asset/UMaterial.h"
#include "Asset/UStaticMesh.h"
#include "Asset/UTexture2D.h"
#include "Core/FilePath.h"
#include "Core/Log/Log.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/AActor.h"
#include "Engine/Component/UDirectionalLightComponent.h"
#include "Engine/Component/ULocalLightComponent.h"
#include "Engine/Component/UStaticMeshComponent.h"
#include "Engine/FLightSceneProxy.h"
#include "Engine/Landscape/ULandscapeComponent.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <format>
#include <limits>
#include <map>
#include <thread>
#include <tuple>

using namespace Engine;

namespace {

    DEFINE_LOG_CATEGORY_STATIC(LogStaticLightmap, Log, All);
    constexpr Uint32 ProjectionSize{4096};
    constexpr Uint32 ChartBorder{StaticLightmapChartBorder};

    struct FBakePrimitive {
        const UPrimitiveComponent* mComponent{};
        const ULandscapeComponent* mLandscape{};
        const Asset::FMeshData* mMesh{};
        FMatrix mWorld{};
        Core::TArray<const Asset::FSubMesh*> mSections{};
        Uint32 mSize{};
        bool mCasts{};
    };

    struct FChartSample {
        FVector mPosition{};
        FVector mNormal{};
        bool mValid{};
    };

    struct FRasterTriangle {
        FRasterTriangle(const FVector& A, const FVector& B, const FVector& C, Int32 Size);

        bool GetWeights(Int32 X, Int32 Y, float& WeightB, float& WeightC) const;

        Int32 mMinX{};
        Int32 mMinY{};
        Int32 mMaxX{-1};
        Int32 mMaxY{-1};

    private:
        FVector2 mOrigin{};
        FVector2 mAB{};
        FVector2 mAC{};
        float mInverseArea{};
    };

    FRasterTriangle::FRasterTriangle(const FVector& A, const FVector& B, const FVector& C, Int32 Size)
        : mOrigin{A.x, A.y},
          mAB{B.x - A.x, B.y - A.y},
          mAC{C.x - A.x, C.y - A.y} {
        const float Area{mAB.x * mAC.y - mAB.y * mAC.x};
        if (std::abs(Area) < 0.00001f) {
            return;
        }

        mMinX = std::max(0, static_cast<Int32>(std::ceil(std::min({A.x, B.x, C.x}))));
        mMaxX = std::min(Size - 1, static_cast<Int32>(std::floor(std::max({A.x, B.x, C.x}))));
        mMinY = std::max(0, static_cast<Int32>(std::ceil(std::min({A.y, B.y, C.y}))));
        mMaxY = std::min(Size - 1, static_cast<Int32>(std::floor(std::max({A.y, B.y, C.y}))));
        mInverseArea = 1.0f / Area;
    }

    bool FRasterTriangle::GetWeights(Int32 X, Int32 Y, float& WeightB, float& WeightC) const {
        const float DeltaX{static_cast<float>(X) - mOrigin.x};
        const float DeltaY{static_cast<float>(Y) - mOrigin.y};
        WeightB = (DeltaX * mAC.y - DeltaY * mAC.x) * mInverseArea;
        WeightC = (mAB.x * DeltaY - mAB.y * DeltaX) * mInverseArea;
        return WeightB >= -0.00001f && WeightC >= -0.00001f && WeightB + WeightC <= 1.00001f;
    }

    class FLightProjection {
    public:
        explicit FLightProjection(const FVector& Direction);

    public:
        void Include(const FBox& Bounds);
        void Initialize();
        FVector Project(const FVector& Position) const;
        void Draw(const FVector& A, const FVector& B, const FVector& C);
        Uint8 Read(const FVector& Position, const FVector& Normal) const;

    private:
        FVector mForward{};
        FVector mRight{};
        FVector mUp{};
        FVector2 mMinimum{std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()};
        FVector2 mMaximum{-std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
        float mTexelSize{};
        float mInverseTexelSize{};
        Core::TArray<float> mDepth{};
    };

    FLightProjection::FLightProjection(const FVector& Direction)
        : mForward{Direction},
          mRight{(std::abs(Direction.z) < 0.98f ? FVector{0.0f, 0.0f, 1.0f} : FVector{0.0f, 1.0f, 0.0f}).Cross(Direction).Normalized()},
          mUp{Direction.Cross(mRight)} {
    }

    void FLightProjection::Include(const FBox& Bounds) {
        for (Uint32 Corner{}; Corner < 8; ++Corner) {
            const FVector Position{Corner & 1u ? Bounds.mMaximum.x : Bounds.mMinimum.x, Corner & 2u ? Bounds.mMaximum.y : Bounds.mMinimum.y, Corner & 4u ? Bounds.mMaximum.z : Bounds.mMinimum.z};
            const float X{Position.Dot(mRight)};
            const float Y{Position.Dot(mUp)};
            mMinimum = {std::min(mMinimum.x, X), std::min(mMinimum.y, Y)};
            mMaximum = {std::max(mMaximum.x, X), std::max(mMaximum.y, Y)};
        }
    }

    void FLightProjection::Initialize() {
        mMinimum -= FVector2{1.0f, 1.0f};
        mTexelSize = (std::max(mMaximum.x - mMinimum.x, mMaximum.y - mMinimum.y) + 1.0f) / static_cast<float>(ProjectionSize);
        mInverseTexelSize = 1.0f / mTexelSize;
        mDepth.assign(ProjectionSize * ProjectionSize, std::numeric_limits<float>::infinity());
    }

    FVector FLightProjection::Project(const FVector& Position) const {
        return {(Position.Dot(mRight) - mMinimum.x) * mInverseTexelSize - 0.5f, (Position.Dot(mUp) - mMinimum.y) * mInverseTexelSize - 0.5f, Position.Dot(mForward)};
    }

    void FLightProjection::Draw(const FVector& A, const FVector& B, const FVector& C) {
        const FRasterTriangle Triangle{A, B, C, ProjectionSize};
        for (Int32 Y{Triangle.mMinY}; Y <= Triangle.mMaxY; ++Y) {
            for (Int32 X{Triangle.mMinX}; X <= Triangle.mMaxX; ++X) {
                float WeightB{};
                float WeightC{};
                if (Triangle.GetWeights(X, Y, WeightB, WeightC)) {
                    float& Depth{mDepth[Y * ProjectionSize + X]};
                    Depth = std::min(Depth, A.z + (B.z - A.z) * WeightB + (C.z - A.z) * WeightC);
                }
            }
        }
    }

    Uint8 FLightProjection::Read(const FVector& Position, const FVector& Normal) const {
        const FVector Projected{Project(Position)};
        const float NormalDepth{Normal.Dot(mForward)};
        const float InverseNormalDepth{std::abs(NormalDepth) > 0.05f ? -1.0f / NormalDepth : 0.0f};
        const float SlopeX{std::clamp(Normal.Dot(mRight) * InverseNormalDepth, -2.0f, 2.0f) * mTexelSize};
        const float SlopeY{std::clamp(Normal.Dot(mUp) * InverseNormalDepth, -2.0f, 2.0f) * mTexelSize};
        const float Bias{std::max(0.035f, mTexelSize * 0.25f)};
        const Int32 X{static_cast<Int32>(std::floor(Projected.x))};
        const Int32 Y{static_cast<Int32>(std::floor(Projected.y))};
        const float FractionX{Projected.x - static_cast<float>(X)};
        const float FractionY{Projected.y - static_cast<float>(Y)};
        float Visibility{};

        for (Int32 OffsetY{}; OffsetY < 2; ++OffsetY) {
            for (Int32 OffsetX{}; OffsetX < 2; ++OffsetX) {
                const Int32 SampleX{std::clamp(X + OffsetX, 0, static_cast<Int32>(ProjectionSize) - 1)};
                const Int32 SampleY{std::clamp(Y + OffsetY, 0, static_cast<Int32>(ProjectionSize) - 1)};
                const float ReceiverDepth{Projected.z + (static_cast<float>(SampleX) - Projected.x) * SlopeX + (static_cast<float>(SampleY) - Projected.y) * SlopeY};
                if (ReceiverDepth <= mDepth[SampleY * ProjectionSize + SampleX] + Bias) {
                    Visibility += (OffsetX == 0 ? 1.0f - FractionX : FractionX) * (OffsetY == 0 ? 1.0f - FractionY : FractionY);
                }
            }
        }

        return static_cast<Uint8>(std::lround(std::clamp(Visibility, 0.0f, 1.0f) * 255.0f));
    }

    FVector ReadLandscapeVertex(const ULandscapeComponent& Landscape, const FVector& GridPosition) {
        const auto& Region{Landscape.GetHeightmapRegion()};
        const Uint32 X{static_cast<Uint32>(std::lround(GridPosition.x / LandscapeQuadSize.GetBase()))};
        const Uint32 Y{static_cast<Uint32>(std::lround(GridPosition.y / LandscapeQuadSize.GetBase()))};
        return {GridPosition.x, GridPosition.y, Region.ReadHeight(*Region.mTexture.Get(), X, Y)};
    }

    void DrawPrimitive(const FBakePrimitive& Primitive, FLightProjection& Projection) {
        const auto& Mesh{*Primitive.mMesh};
        const auto& Indices{Mesh.GetIndices()};
        Core::TArray<FVector> Vertices{};
        Vertices.reserve(Mesh.GetPositions().size());

        for (const FVector& Position : Mesh.GetPositions()) {
            const FVector Local{Primitive.mLandscape != nullptr ? ReadLandscapeVertex(*Primitive.mLandscape, Position) : Position};
            Vertices.push_back(Projection.Project(Primitive.mWorld.TransformPosition(Local)));
        }

        for (const auto* Section : Primitive.mSections) {
            const Index_t End{Section->GetFirstIndex() + Section->GetIndexCount()};
            for (Index_t Index{Section->GetFirstIndex()}; Index + 2 < End; Index += 3) {
                Projection.Draw(Vertices[Indices[Index]], Vertices[Indices[Index + 1]], Vertices[Indices[Index + 2]]);
            }
        }
    }

    struct FLocalCaster {
        const FBakePrimitive* mPrimitive{};
        FBox mBounds{};
    };

    bool IntersectsLight(const FBox& Bounds, const FVector& Position, float RadiusSquared) {
        const FVector Nearest{std::clamp(Position.x, Bounds.mMinimum.x, Bounds.mMaximum.x), std::clamp(Position.y, Bounds.mMinimum.y, Bounds.mMaximum.y), std::clamp(Position.z, Bounds.mMinimum.z, Bounds.mMaximum.z)};
        return Position.DistanceSquared(Nearest) <= RadiusSquared;
    }

    void RasterLocalShadowTriangle(const FVector& A, const FVector& B, const FVector& C, float InverseRadius, std::span<std::uint16_t> Face) {
        constexpr float Scale{static_cast<float>(StaticLocalShadowResolution) * 0.5f};
        const auto Project{[](const FVector& Vertex) {
            const float InverseDepth{1.0f / Vertex.z};
            return FVector{(Vertex.x * InverseDepth + 1.0f) * Scale - 0.5f, (1.0f - Vertex.y * InverseDepth) * Scale - 0.5f, InverseDepth};
        }};
        const FVector ProjectedA{Project(A)};
        const FVector ProjectedB{Project(B)};
        const FVector ProjectedC{Project(C)};
        const FRasterTriangle Triangle{ProjectedA, ProjectedB, ProjectedC, StaticLocalShadowResolution};
        const float DeltaB{ProjectedB.z - ProjectedA.z};
        const float DeltaC{ProjectedC.z - ProjectedA.z};
        for (Int32 Y{Triangle.mMinY}; Y <= Triangle.mMaxY; ++Y) {
            for (Int32 X{Triangle.mMinX}; X <= Triangle.mMaxX; ++X) {
                float WeightB{};
                float WeightC{};
                if (Triangle.GetWeights(X, Y, WeightB, WeightC)) {
                    const float InverseDepth{ProjectedA.z + DeltaB * WeightB + DeltaC * WeightC};
                    const auto Depth{static_cast<std::uint16_t>(std::clamp(InverseRadius / InverseDepth, 0.0f, 1.0f) * 65535.0f + 0.5f)};
                    std::uint16_t& Texel{Face[Y * StaticLocalShadowResolution + X]};
                    Texel = std::min(Texel, Depth);
                }
            }
        }
    }

    void DrawLocalShadowTriangle(const FVector& A, const FVector& B, const FVector& C, float Near, float InverseRadius, std::span<std::uint16_t> Face) {
        if ((A.x < -A.z && B.x < -B.z && C.x < -C.z) || (A.x > A.z && B.x > B.z && C.x > C.z) || (A.y < -A.z && B.y < -B.z && C.y < -C.z) || (A.y > A.z && B.y > B.z && C.y > C.z)) {
            return;
        }

        if (A.z >= Near && B.z >= Near && C.z >= Near) {
            RasterLocalShadowTriangle(A, B, C, InverseRadius, Face);
            return;
        }
        if (A.z < Near && B.z < Near && C.z < Near) {
            return;
        }

        const Core::TStaticArray<FVector, 3> Vertices{A, B, C};
        Core::TStaticArray<FVector, 4> Clipped{};
        Uint32 Count{};
        FVector Previous{C};
        for (const FVector& Current : Vertices) {
            if ((Previous.z >= Near) != (Current.z >= Near)) {
                const float Fraction{(Near - Previous.z) / (Current.z - Previous.z)};
                Clipped[Count++] = Previous + (Current - Previous) * Fraction;
            }
            if (Current.z >= Near) {
                Clipped[Count++] = Current;
            }
            Previous = Current;
        }
        for (Uint32 Index{2}; Index < Count; ++Index) {
            RasterLocalShadowTriangle(Clipped[0], Clipped[Index - 1], Clipped[Index], InverseRadius, Face);
        }
    }

    void BakeLocalShadow(const FStaticLocalShadow& Light, std::span<const FLocalCaster> Casters, std::span<std::uint16_t> Depths) {
        const Core::TStaticArray<FVector, StaticLocalShadowFaces> Forward{{{1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}}};
        const Core::TStaticArray<FVector, StaticLocalShadowFaces> Up{{{0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}}};
        constexpr Uint32 FaceTexels{StaticLocalShadowResolution * StaticLocalShadowResolution};
        const float RadiusSquared{Light.mRadius * Light.mRadius};
        const float InverseRadius{1.0f / Light.mRadius};
        const float Near{std::min(0.05f, Light.mRadius * 0.01f)};
        Core::TArray<FVector> Offsets{};
        Core::TArray<FVector> Vertices{};
        for (const FLocalCaster& Caster : Casters) {
            if (!IntersectsLight(Caster.mBounds, Light.mPosition, RadiusSquared)) {
                continue;
            }

            const auto& Primitive{*Caster.mPrimitive};
            const auto& Mesh{*Primitive.mMesh};
            const auto& Indices{Mesh.GetIndices()};
            Offsets.clear();
            Offsets.reserve(Mesh.GetPositions().size());
            for (const FVector& Position : Mesh.GetPositions()) {
                const FVector Local{Primitive.mLandscape != nullptr ? ReadLandscapeVertex(*Primitive.mLandscape, Position) : Position};
                Offsets.push_back(Primitive.mWorld.TransformPosition(Local) - Light.mPosition);
            }

            for (Uint32 Face{}; Face < StaticLocalShadowFaces; ++Face) {
                const FVector Right{Up[Face].Cross(Forward[Face])};
                const auto FaceDepth{Depths.subspan(Face * FaceTexels, FaceTexels)};
                Vertices.clear();
                Vertices.reserve(Offsets.size());
                for (const FVector& Offset : Offsets) {
                    Vertices.emplace_back(Offset.Dot(Right), Offset.Dot(Up[Face]), Offset.Dot(Forward[Face]));
                }

                for (const auto* Section : Primitive.mSections) {
                    const Index_t End{Section->GetFirstIndex() + Section->GetIndexCount()};
                    for (Index_t Index{Section->GetFirstIndex()}; Index + 2 < End; Index += 3) {
                        DrawLocalShadowTriangle(Vertices[Indices[Index]], Vertices[Indices[Index + 1]], Vertices[Indices[Index + 2]], Near, InverseRadius, FaceDepth);
                    }
                }
            }
        }
    }

    void BakeLocalShadows(FStaticLightmap& Lightmap, const Core::TArray<FBakePrimitive>& Primitives) {
        if (Lightmap.mLocalShadows.empty()) {
            return;
        }

        Core::TArray<FLocalCaster> Casters{};
        for (const auto& Primitive : Primitives) {
            if (Primitive.mCasts) {
                const FBox Bounds{Primitive.mLandscape != nullptr ? Primitive.mLandscape->GetWorldBounds() : Primitive.mMesh->GetBounds().Transformed(Primitive.mWorld)};
                Casters.push_back({&Primitive, Bounds});
            }
        }

        auto Depths{std::make_shared<Core::TArray<std::uint16_t>>()};
        Depths->assign(Lightmap.mLocalShadows.size() * StaticLocalShadowTexelCount, std::numeric_limits<std::uint16_t>::max());
        std::atomic<Index_t> NextLight{};
        Core::TArray<std::jthread> Workers{};
        const Uint32 WorkerCount{std::min(std::clamp(std::thread::hardware_concurrency(), 1u, 16u), static_cast<Uint32>(Lightmap.mLocalShadows.size()))};
        Workers.reserve(WorkerCount);
        for (Uint32 Index{}; Index < WorkerCount; ++Index) {
            Workers.emplace_back([&] {
                for (Index_t LightIndex{NextLight.fetch_add(1, std::memory_order_relaxed)}; LightIndex < Lightmap.mLocalShadows.size(); LightIndex = NextLight.fetch_add(1, std::memory_order_relaxed)) {
                    const auto LightDepth{std::span<std::uint16_t>{*Depths}.subspan(LightIndex * StaticLocalShadowTexelCount, StaticLocalShadowTexelCount)};
                    BakeLocalShadow(Lightmap.mLocalShadows[LightIndex], Casters, LightDepth);
                }
            });
        }
        Workers.clear();
        Lightmap.mLocalDepths = std::move(Depths);
    }

    Core::TArray<FChartSample> BuildChart(const FBakePrimitive& Primitive) {
        const auto& Mesh{*Primitive.mMesh};
        const auto& UVs{Mesh.GetUVChannels()[Primitive.mLandscape != nullptr ? 0 : 1]};
        const auto& Indices{Mesh.GetIndices()};
        const Uint32 Size{Primitive.mSize - ChartBorder * 2};
        const float Scale{static_cast<float>(Size - 1)};
        Core::TArray<FChartSample> Samples{static_cast<std::size_t>(Size) * Size};
        Core::TArray<FVector> Positions{};
        Positions.reserve(Mesh.GetPositions().size());
        for (const FVector& Position : Mesh.GetPositions()) {
            Positions.push_back(Primitive.mLandscape != nullptr ? ReadLandscapeVertex(*Primitive.mLandscape, Position) : Position);
        }

        bool Overlap{};
        bool Covered{};
        for (const auto* Section : Primitive.mSections) {
            const Index_t End{Section->GetFirstIndex() + Section->GetIndexCount()};
            for (Index_t Index{Section->GetFirstIndex()}; Index + 2 < End; Index += 3) {
                const Uint32 A{Indices[Index]};
                const Uint32 B{Indices[Index + 1]};
                const Uint32 C{Indices[Index + 2]};
                const FVector DeltaB{Positions[B] - Positions[A]};
                const FVector DeltaC{Positions[C] - Positions[A]};
                FVector Normal{DeltaB.Cross(DeltaC).Normalized()};
                const auto& Normals{Mesh.GetNormals()};
                if (!Normals.empty() && Normal.Dot(Normals[A] + Normals[B] + Normals[C]) < 0.0f) {
                    Normal = -Normal;
                }

                const FRasterTriangle Triangle{{UVs[A].x * Scale, UVs[A].y * Scale, 0.0f}, {UVs[B].x * Scale, UVs[B].y * Scale, 0.0f}, {UVs[C].x * Scale, UVs[C].y * Scale, 0.0f}, static_cast<Int32>(Size)};
                for (Int32 Y{Triangle.mMinY}; Y <= Triangle.mMaxY; ++Y) {
                    for (Int32 X{Triangle.mMinX}; X <= Triangle.mMaxX; ++X) {
                        float WeightB{};
                        float WeightC{};
                        if (Triangle.GetWeights(X, Y, WeightB, WeightC)) {
                            FChartSample& Sample{Samples[Y * Size + X]};
                            const FVector Position{Positions[A] + DeltaB * WeightB + DeltaC * WeightC};
                            Overlap = Overlap || (Sample.mValid && (Sample.mPosition - Position).LengthSquared() > 0.0001f);
                            Sample = {Position, Normal, true};
                            Covered = true;
                        }
                    }
                }
            }
        }

        return Overlap || !Covered ? Core::TArray<FChartSample>{} : std::move(Samples);
    }

    bool HasLightmapUVs(const Asset::FMeshData& Mesh) {
        const auto& Channels{Mesh.GetUVChannels()};
        return Channels.size() > 1 && !Channels[1].empty() && std::ranges::all_of(Channels[1], [](const FVector2& UV) {
            return UV.x >= -0.0001f && UV.y >= -0.0001f && UV.x <= 1.0001f && UV.y <= 1.0001f;
        });
    }

    Uint32 SelectChartSize(const FBox& Bounds, bool Landscape) {
        const FVector Extent{Bounds.mMaximum - Bounds.mMinimum};
        const float Span{std::max({Extent.x, Extent.y, Extent.z})};
        const float Target{std::clamp((Landscape ? 2.0f : 3.0f) * Span + 4.0f, 8.0f, Landscape ? 64.0f : 128.0f)};
        Uint32 Size{8};
        while (static_cast<float>(Size) < Target) {
            Size *= 2;
        }
        return Size;
    }

    Asset::UMaterial* LoadMaterial(Asset::FAssetManager* Assets, const Core::FString& Path) {
        Core::FString Error{};
        return Assets != nullptr && !Path.empty() ? Assets->LoadMaterial(Core::FilePath::FromUtf8(Path), Error) : nullptr;
    }

    bool IsOpaque(const Asset::UMaterial* Material) {
        return Material == nullptr || Material->GetBlendMode() == Asset::EBlendMode::Opaque;
    }

    void GetOpaqueSections(const UStaticMeshComponent& Component, const Asset::FMeshData& Mesh, Asset::FAssetManager* Assets, FBakePrimitive& Primitive) {
        const Asset::UMaterial* Override{Component.GetMaterial()};
        if (Override == nullptr) {
            Override = LoadMaterial(Assets, Component.GetMaterialPath());
        }

        const auto& Slots{Mesh.GetMaterialSlots()};
        for (const auto& Section : Mesh.GetSubMeshes()) {
            const Index_t Slot{Section.GetMaterialIndex()};
            const Asset::UMaterial* Material{Override != nullptr ? Override : Component.GetSlotMaterial(Slot)};
            if (Material == nullptr) {
                const auto& SlotPath{Component.GetSlotMaterialPath(Slot)};
                Material = LoadMaterial(Assets, SlotPath.empty() && Slot < Slots.size() ? Slots[Slot].GetMaterialPath() : SlotPath);
            }
            if (IsOpaque(Material)) {
                Primitive.mSections.push_back(&Section);
            }
        }
    }

    void BakeChart(const FBakePrimitive& Primitive, const FStaticLightmapReceiver& Receiver, const Core::TArray<FChartSample>& Samples, const FLightProjection& Projection, Core::TArray<Uint8>& Texture) {
        const Uint32 Size{Receiver.mSize};
        const Uint32 Interior{Size - ChartBorder * 2};
        Core::TArray<Int32> Values{};
        Values.assign(Size * Size, -1);
        FMatrix NormalMatrix{};
        if (!Primitive.mWorld.TryInverse(NormalMatrix)) {
            return;
        }
        NormalMatrix = NormalMatrix.Transposed();

        for (Uint32 Y{}; Y < Interior; ++Y) {
            for (Uint32 X{}; X < Interior; ++X) {
                const FChartSample& Sample{Samples[Y * Interior + X]};
                if (Sample.mValid) {
                    Values[(Y + ChartBorder) * Size + X + ChartBorder] = Projection.Read(Primitive.mWorld.TransformPosition(Sample.mPosition), NormalMatrix.TransformVector(Sample.mNormal).Normalized());
                }
            }
        }

        for (Uint32 Pass{}; Pass < ChartBorder; ++Pass) {
            const auto Previous{Values};
            for (Uint32 Y{}; Y < Size; ++Y) {
                for (Uint32 X{}; X < Size; ++X) {
                    const Uint32 Index{Y * Size + X};
                    if (Previous[Index] >= 0) {
                        continue;
                    }

                    Int32 Sum{};
                    Int32 Count{};
                    for (Uint32 NeighborY{Y > 0 ? Y - 1 : 0}; NeighborY <= std::min(Y + 1, Size - 1); ++NeighborY) {
                        for (Uint32 NeighborX{X > 0 ? X - 1 : 0}; NeighborX <= std::min(X + 1, Size - 1); ++NeighborX) {
                            const Int32 Value{Previous[NeighborY * Size + NeighborX]};
                            if (Value >= 0) {
                                Sum += Value;
                                ++Count;
                            }
                        }
                    }
                    if (Count != 0) {
                        Values[Index] = Sum / Count;
                    }
                }
            }
        }

        for (Uint32 Y{}; Y < Size; ++Y) {
            for (Uint32 X{}; X < Size; ++X) {
                const Int32 Value{Values[Y * Size + X]};
                if (Value >= 0) {
                    const Uint32 Index{(Receiver.mY + Y) * StaticLightmapAtlasWidth + Receiver.mX + X};
                    Texture[Index] = static_cast<Uint8>(Value);
                }
            }
        }
    }

}

std::shared_ptr<const FStaticLightmap> Engine::BakeStaticLightmap(UWorld& World, Core::FString& Error) {
    const auto Levels{World.GetActiveLevels()};
    FLightSceneProxy Light{};
    Light.mId = Core::FGuid::Null();
    Light.mIntensity = 0.0f;
    Asset::FAssetManager* Assets{World.GetAssets()};
    Core::TMap<Core::FString, const Asset::UStaticMesh*> Meshes{};
    Core::TMap<const Asset::FMeshData*, bool> ValidUVs{};
    Core::TArray<FBakePrimitive> Primitives{};
    Core::TArray<FStaticLocalShadow> LocalShadows{};

    for (const auto* Level : Levels) {
        for (const auto& Actor : Level->GetActors()) {
            if (!Actor->IsVisible() || Actor->IsPendingDestroy()) {
                continue;
            }

            for (const auto& Component : Actor->GetComponents()) {
                if (const auto* Directional{CoreUObject::Cast<UDirectionalLightComponent>(Component.get())}; Directional != nullptr) {
                    const auto Candidate{Directional->CreateLightProxy()};
                    if (Candidate.mVisible && Candidate.mIntensity > 0.0f && (!Light.mId.IsValid() || (Candidate.mAtmosphereSunLight && !Light.mAtmosphereSunLight) || (Candidate.mAtmosphereSunLight == Light.mAtmosphereSunLight && Candidate.mIntensity > Light.mIntensity))) {
                        Light = Candidate;
                    }
                    continue;
                }
                if (const auto* Local{CoreUObject::Cast<ULocalLightComponent>(Component.get())}; Local != nullptr) {
                    const auto Candidate{Local->CreateLightProxy()};
                    const float Radius{Candidate.mAttenuationRadius.GetBase()};
                    if ((Candidate.mType == ELightType::Point || Candidate.mType == ELightType::Rect) && Candidate.mMobility == EComponentMobility::Stationary && Candidate.mVisible && Candidate.mCastShadows && Candidate.mPosition.IsFinite() && std::isfinite(Radius) && Radius > 0.0f) {
                        if (LocalShadows.size() == MaximumStaticLocalShadows) {
                            Error = "Too many stationary local lights for the static shadow cube array";
                            return {};
                        }
                        LocalShadows.push_back({Candidate.mId, Candidate.mPosition, Radius});
                    }
                    continue;
                }
                const auto* Primitive{CoreUObject::Cast<UPrimitiveComponent>(Component.get())};
                if (Primitive == nullptr || Primitive->GetMobility() != EComponentMobility::Static || Primitive->IsHiddenInGame() || Primitive->GetBodyInstance().ShouldSimulatePhysics() || (!Primitive->GetCastShadow() && !Primitive->GetReceiveShadow())) {
                    continue;
                }

                const auto* Landscape{CoreUObject::Cast<ULandscapeComponent>(Primitive)};
                const auto* Static{CoreUObject::Cast<UStaticMeshComponent>(Primitive)};
                if (Landscape == nullptr && Static == nullptr) {
                    continue;
                }

                FBakePrimitive Entry{Primitive, Landscape, &Primitive->GetMeshData(), Primitive->GetWorldMatrix(), {}, 0, Primitive->GetCastShadow()};
                if (Landscape != nullptr) {
                    const auto& Region{Landscape->GetHeightmapRegion()};
                    if (Region.mTexture.Get() == nullptr || Region.mSamplesPerSide < 2) {
                        continue;
                    }
                    for (const auto& Section : Entry.mMesh->GetSubMeshes()) {
                        Entry.mSections.push_back(&Section);
                    }
                } else {
                    const auto& Path{Static->GetMeshPath()};
                    if (!Path.empty()) {
                        const auto [Found, Inserted]{Meshes.try_emplace(Path, Static->GetStaticMesh())};
                        if (Inserted && Found->second == nullptr && Assets != nullptr) {
                            Found->second = Assets->LoadMesh(Core::FilePath::FromUtf8(Path), Error);
                        }
                        if (Found->second == nullptr) {
                            // 파일이 없는 메시는 화면에도 안 나오므로 굽기에서 빼고 계속합니다.
                            MACAW_LOG(LogStaticLightmap, Warning, "Skipping a mesh that cannot be loaded for static lighting: {}. {}", Path, Error);
                            Error.clear();
                            continue;
                        }
                        Entry.mMesh = &Found->second->GetMeshData();
                    }
                    GetOpaqueSections(*Static, *Entry.mMesh, Assets, Entry);
                }

                if (Entry.mSections.empty() || !Entry.mWorld.IsFinite()) {
                    continue;
                }

                const auto [Validation, Inserted]{ValidUVs.try_emplace(Entry.mMesh, false)};
                if (Inserted) {
                    Validation->second = HasLightmapUVs(*Entry.mMesh);
                }
                if (Primitive->GetReceiveShadow() && (Landscape != nullptr || Validation->second)) {
                    const FBox Bounds{Landscape != nullptr ? Landscape->GetWorldBounds() : Entry.mMesh->GetBounds().Transformed(Entry.mWorld)};
                    const Uint32 Resolution{Static != nullptr ? Static->GetLightmapResolution() : 0u};
                    Entry.mSize = Resolution != 0 ? Resolution : SelectChartSize(Bounds, Landscape != nullptr);
                }
                if (Entry.mCasts || Entry.mSize != 0) {
                    Primitives.push_back(std::move(Entry));
                }
            }
        }
    }

    if (!Light.mId.IsValid() || !Light.mDirection.Normalize()) {
        Error = "The level has no visible directional light";
        return {};
    }
    if (Primitives.empty()) {
        Error = "The level has no static geometry to bake";
        return {};
    }

    FLightProjection Projection{Light.mDirection};
    for (const auto& Primitive : Primitives) {
        Projection.Include(Primitive.mLandscape != nullptr ? Primitive.mLandscape->GetWorldBounds() : Primitive.mMesh->GetBounds().Transformed(Primitive.mWorld));
    }
    Projection.Initialize();
    for (const auto& Primitive : Primitives) {
        if (Primitive.mCasts) {
            DrawPrimitive(Primitive, Projection);
        }
    }

    std::ranges::stable_sort(Primitives, std::greater<>{}, &FBakePrimitive::mSize);
    auto Result{std::make_shared<FStaticLightmap>()};
    auto Texture{std::make_shared<Core::TArray<Uint8>>()};
    Result->mLightId = Light.mId;
    Result->mDirection = Light.mDirection;
    Result->mWidth = StaticLightmapAtlasWidth;
    Uint32 X{};
    Uint32 Y{};
    Uint32 RowHeight{};

    using FChartKey = std::tuple<const Asset::FMeshData*, Uint32, Core::TArray<const Asset::FSubMesh*>>;
    std::map<FChartKey, Core::TArray<FChartSample>> Charts{};

    for (const auto& Primitive : Primitives) {
        const Uint32 Size{Primitive.mSize};
        if (Size == 0) {
            break;
        }

        Core::TArray<FChartSample> LandscapeChart{};
        const Core::TArray<FChartSample>* Chart{};
        if (Primitive.mLandscape != nullptr) {
            LandscapeChart = BuildChart(Primitive);
            Chart = &LandscapeChart;
        } else {
            auto [Found, Inserted]{Charts.try_emplace(FChartKey{Primitive.mMesh, Size, Primitive.mSections})};
            if (Inserted) {
                Found->second = BuildChart(Primitive);
            }
            Chart = &Found->second;
        }
        if (Chart->empty()) {
            continue;
        }
        if (X + Size > Result->mWidth) {
            Y += RowHeight;
            X = 0;
            RowHeight = 0;
        }
        if (Y + Size > MaximumStaticLightmapAtlasHeight) {
            Error = std::format("Static lightmap charts exceed the {} x {} atlas", Result->mWidth, MaximumStaticLightmapAtlasHeight);
            return {};
        }
        if (Size > RowHeight) {
            RowHeight = Size;
            Texture->resize(static_cast<std::size_t>(Result->mWidth) * (Y + RowHeight), 255u);
        }

        const FStaticLightmapReceiver Receiver{Primitive.mWorld, X, Y, Size, Primitive.mLandscape != nullptr};
        BakeChart(Primitive, Receiver, *Chart, Projection, *Texture);
        Result->mReceivers.emplace(Primitive.mComponent->GetGuid(), Receiver);
        X += Size;
    }

    if (Result->mReceivers.empty()) {
        Error = "No landscape tiles or meshes with non-overlapping lightmap UVs were found";
        return {};
    }

    Result->mHeight = Y + RowHeight;
    Result->mTexels = std::move(Texture);
    std::ranges::sort(LocalShadows, {}, [](const FStaticLocalShadow& Shadow) { return Shadow.mLightId.mBytes; });
    Result->mLocalShadows = std::move(LocalShadows);
    BakeLocalShadows(*Result, Primitives);
    Error.clear();
    return Result;
}
