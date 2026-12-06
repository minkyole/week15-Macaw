/**
 * @file FMeshData.cpp
 * @brief 메시 정점 속성·인덱스의 검증과 CPU 데이터 처리에 대한 구현입니다.
 * @ingroup Asset
 */

#include "Core/Types.h"
#include "Asset/FMeshData.h"
#include "Core/Math/FRay.h"
#include "Core/Math/MathUtility.h"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <new>

namespace Asset {

    struct FMeshData::FTriangleBVH {
    private:
        struct alignas(16) FNode {
            std::array<float, 3> mMinimum{};
            Uint32 mFirst{};
            std::array<float, 3> mMaximum{};
            Uint32 mCount{};
        };

        struct FBuildTriangle {
            FBox mBounds{};
            FVector mCenter{};
            Uint32 mIndex{};
        };

        struct FVisit {
            Uint32 mNode{};
            float mEntry{};
        };

    public:
        explicit FTriangleBVH(const FMeshData& Mesh);

    public:
        bool Raycast(const FMeshData& Mesh, const FRay& Ray, const FRayBoxIntersection& Intersection, float& Distance, bool IncludeEnd) const;
        std::size_t GetAllocatedBytes() const;

    private:
        void BuildNode(Core::TArray<FBuildTriangle>& Triangles, Uint32 NodeIndex, Uint32 First, Uint32 Count);
        bool IntersectsNode(Uint32 NodeIndex, const FRayBoxIntersection& Intersection, float Distance, float& Entry) const;

    private:
        Core::TArray<FNode> mNodes{};
        Core::TArray<Uint32> mTriangleIndices{};
    };

    namespace {
        constexpr Uint32 TriangleBVHLeafSize{8};
        constexpr Uint32 TriangleBVHMinTriangles{32};
        constexpr Index_t TriangleBlockIndexCount{32 * 3};
        constexpr Index_t TriangleBlockMinIndices{8 * TriangleBlockIndexCount};

        bool TestMeshTriangle(const FRay& Ray, const FVector& A, const FVector& B, const FVector& C, float& Distance, bool IncludeEnd) {
            float HitDistance{};

            if (!Core::Math::IntersectTriangle(Ray, A, B, C, HitDistance) || !(HitDistance < Distance || (IncludeEnd && HitDistance == Distance))) {
                return false;
            }

            Distance = HitDistance;
            return true;
        }
    }

    FMeshData::FTriangleBVH::FTriangleBVH(const FMeshData& Mesh) {
        static_assert(sizeof(FNode) == 32);
        const auto& Positions{Mesh.GetPositions()};
        const auto& Indices{Mesh.GetIndices()};
        const Uint32 Count{static_cast<Uint32>(Indices.size() / 3)};
        Core::TArray<FBuildTriangle> Triangles{};
        Triangles.reserve(Count);

        for (Uint32 Index{}; Index < Count * 3; Index += 3) {
            const FVector& A{Positions[Indices[Index]]};
            const FVector& B{Positions[Indices[Index + 1]]};
            const FVector& C{Positions[Indices[Index + 2]]};

            const FVector Minimum{A.Min(B).Min(C)};
            const FVector Maximum{A.Max(B).Max(C)};
            Triangles.push_back({FBox{Minimum, Maximum}, Minimum * 0.5f + Maximum * 0.5f, Index});
        }

        mNodes.reserve(2 * std::bit_ceil((Count + TriangleBVHLeafSize - 1) / TriangleBVHLeafSize) - 1);
        mNodes.emplace_back();
        mTriangleIndices.resize(Count);
        BuildNode(Triangles, 0, 0, Count);
    }

    void FMeshData::FTriangleBVH::BuildNode(Core::TArray<FBuildTriangle>& Triangles, Uint32 NodeIndex, Uint32 First, Uint32 Count) {
        const Uint32 End{First + Count};
        FVector Minimum{Triangles[First].mBounds.mMinimum};
        FVector Maximum{Triangles[First].mBounds.mMaximum};
        FVector CenterMin{Triangles[First].mCenter};
        FVector CenterMax{CenterMin};

        for (Uint32 Index{First + 1}; Index < End; ++Index) {
            const FBuildTriangle& Triangle{Triangles[Index]};
            Minimum = Minimum.Min(Triangle.mBounds.mMinimum);
            Maximum = Maximum.Max(Triangle.mBounds.mMaximum);
            CenterMin = CenterMin.Min(Triangle.mCenter);
            CenterMax = CenterMax.Max(Triangle.mCenter);
        }

        FNode& Node{mNodes[NodeIndex]};
        Node.mMinimum = Minimum.ToArray();
        Node.mMaximum = Maximum.ToArray();

        if (Count <= TriangleBVHLeafSize) {
            Node.mFirst = First;
            Node.mCount = Count;
            for (Uint32 Index{First}; Index < End; ++Index) {
                mTriangleIndices[Index] = Triangles[Index].mIndex;
            }
            return;
        }

        const auto Extent{(CenterMax - CenterMin).ToArray()};
        const auto Axis{std::max_element(Extent.begin(), Extent.end()) - Extent.begin()};
        const Uint32 Middle{First + Count / 2};
        std::nth_element(Triangles.begin() + First, Triangles.begin() + Middle, Triangles.begin() + End, [Axis](const FBuildTriangle& A, const FBuildTriangle& B) {
            return A.mCenter.mValue.m128_f32[Axis] < B.mCenter.mValue.m128_f32[Axis];
        });

        const Uint32 Left{static_cast<Uint32>(mNodes.size())};
        Node.mFirst = Left;
        mNodes.resize(Left + 2);
        BuildNode(Triangles, Left, First, Middle - First);
        BuildNode(Triangles, Left + 1, Middle, End - Middle);
    }

    bool FMeshData::FTriangleBVH::IntersectsNode(Uint32 NodeIndex, const FRayBoxIntersection& Intersection, float Distance, float& Entry) const {
        const FNode& Node{mNodes[NodeIndex]};
        return Intersection.Intersects(FVector{Node.mMinimum[0], Node.mMinimum[1], Node.mMinimum[2]}, FVector{Node.mMaximum[0], Node.mMaximum[1], Node.mMaximum[2]}, Distance, Entry);
    }

    bool FMeshData::FTriangleBVH::Raycast(const FMeshData& Mesh, const FRay& Ray, const FRayBoxIntersection& Intersection, float& Distance, bool IncludeEnd) const {
        std::array<FVisit, std::numeric_limits<Uint32>::digits> Stack{};
        std::size_t StackSize{1};
        Stack[0] = {0, 0.0f};
        bool Found{};
        const auto& Positions{Mesh.GetPositions()};
        const auto& Indices{Mesh.GetIndices()};

        while (StackSize != 0) {
            const FVisit Visit{Stack[--StackSize]};
            if (Visit.mEntry > Distance) {
                continue;
            }

            const FNode& Node{mNodes[Visit.mNode]};
            if (Node.mCount != 0) {
                const Uint32 End{Node.mFirst + Node.mCount};
                for (Uint32 Index{Node.mFirst}; Index < End; ++Index) {
                    const Uint32 Triangle{mTriangleIndices[Index]};
                    Found |= TestMeshTriangle(Ray, Positions[Indices[Triangle]], Positions[Indices[Triangle + 1]], Positions[Indices[Triangle + 2]], Distance, IncludeEnd && !Found);
                }
                continue;
            }

            FVisit Left{Node.mFirst, 0.0f};
            FVisit Right{Node.mFirst + 1, 0.0f};
            const bool HitLeft{IntersectsNode(Left.mNode, Intersection, Distance, Left.mEntry)};
            const bool HitRight{IntersectsNode(Right.mNode, Intersection, Distance, Right.mEntry)};

            if (HitLeft && HitRight) {
                if (Left.mEntry > Right.mEntry) {
                    std::swap(Left, Right);
                }
                Stack[StackSize++] = Right;
                Stack[StackSize++] = Left;
            } else if (HitLeft || HitRight) {
                Stack[StackSize++] = HitLeft ? Left : Right;
            }
        }

        return Found;
    }

    std::size_t FMeshData::FTriangleBVH::GetAllocatedBytes() const {
        return sizeof(FTriangleBVH) + mNodes.capacity() * sizeof(FNode) + mTriangleIndices.capacity() * sizeof(Uint32);
    }

    void FMeshData::BuildTriangleBVH() {
        if (mIndices.size() / 3 >= TriangleBVHMinTriangles && mIndices.size() <= std::numeric_limits<Uint32>::max()) {
            try {
                mTriangleBVH = std::make_shared<FTriangleBVH>(*this);
            } catch (const std::bad_alloc&) {
                mTriangleBVH.reset();
            }
        }
    }

    bool FMeshData::RaycastTriangles(const FRay& Ray, const FRayBoxIntersection& Intersection, float& Distance, bool IncludeEnd) const {
        if (mTriangleBVH != nullptr) {
            return mTriangleBVH->Raycast(*this, Ray, Intersection, Distance, IncludeEnd);
        }

        bool Found{};
        const auto& Positions{mPositions};
        const auto& Indices{mIndices};
        if (!mTriangleBlockBounds.empty()) {
            for (Index_t Block{}; Block < mTriangleBlockBounds.size(); ++Block) {
                if (!Intersection.Intersects(mTriangleBlockBounds[Block], Distance)) {
                    continue;
                }

                const Index_t First{Block * TriangleBlockIndexCount};
                const Index_t End{std::min(First + TriangleBlockIndexCount, Indices.size())};
                for (Index_t Index{First}; Index + 2 < End; Index += 3) {
                    Found |= TestMeshTriangle(Ray, Positions[Indices[Index]], Positions[Indices[Index + 1]], Positions[Indices[Index + 2]], Distance, IncludeEnd && !Found);
                }
            }
            return Found;
        }

        for (Index_t Index{}; Index + 2 < Indices.size(); Index += 3) {
            Found |= TestMeshTriangle(Ray, Positions[Indices[Index]], Positions[Indices[Index + 1]], Positions[Indices[Index + 2]], Distance, IncludeEnd && !Found);
        }
        return Found;
    }

    /**
     * @brief 정점별 위치 벡터 배열의 참조를 반환합니다.
     */
    Core::TArray<FVector>& Asset::FMeshData::GetPositions() {
        mTriangleBVH.reset();
        mTriangleBlockBounds.clear();
        return mPositions;
    }

    /**
     * @brief 정점별 위치 벡터 배열의 참조를 반환합니다.
     */
    const Core::TArray<FVector>& Asset::FMeshData::GetPositions() const {
        return mPositions;
    }

    /**
     * @brief 정점별 법선 벡터 배열의 참조를 반환합니다.
     */
    Core::TArray<FVector>& Asset::FMeshData::GetNormals() {
        return mNormals;
    }

    /**
     * @brief 정점별 법선 벡터 배열의 참조를 반환합니다.
     */
    const Core::TArray<FVector>& Asset::FMeshData::GetNormals() const {
        return mNormals;
    }

    /**
     * @brief 정점별 탄젠트와 방향 부호 배열의 참조를 반환합니다.
     */
    Core::TArray<FVector4>& Asset::FMeshData::GetTangents() {
        return mTangents;
    }

    /**
     * @brief 정점별 탄젠트와 방향 부호 배열의 참조를 반환합니다.
     */
    const Core::TArray<FVector4>& Asset::FMeshData::GetTangents() const {
        return mTangents;
    }

    /**
     * @brief 채널별 정점 UV 좌표 배열의 참조를 반환합니다.
     */
    Core::TArray<Core::TArray<FVector2>>& Asset::FMeshData::GetUVChannels() {
        return mUVChannels;
    }

    /**
     * @brief 채널별 정점 UV 좌표 배열의 참조를 반환합니다.
     */
    const Core::TArray<Core::TArray<FVector2>>& Asset::FMeshData::GetUVChannels() const {
        return mUVChannels;
    }

    /**
     * @brief 정점별 색상 배열의 참조를 반환합니다.
     */
    Core::TArray<FVector4>& Asset::FMeshData::GetColors() {
        return mColors;
    }

    /**
     * @brief 정점별 색상 배열의 참조를 반환합니다.
     */
    const Core::TArray<FVector4>& Asset::FMeshData::GetColors() const {
        return mColors;
    }

    /**
     * @brief 삼각형을 구성하는 정점 인덱스 배열의 참조를 반환합니다.
     */
    Core::TArray<Uint32>& Asset::FMeshData::GetIndices() {
        mTriangleBVH.reset();
        mTriangleBlockBounds.clear();
        return mIndices;
    }

    /**
     * @brief 삼각형을 구성하는 정점 인덱스 배열의 참조를 반환합니다.
     */
    const Core::TArray<Uint32>& Asset::FMeshData::GetIndices() const {
        return mIndices;
    }

    /**
     * @brief 메시의 로컬 공간 경계 상자를 반환합니다.
     */
    const FBox& Asset::FMeshData::GetBounds() const {
        return mBounds;
    }

    /**
     * @brief 메시의 로컬 공간 경계 상자를 교체합니다.
     */
    void Asset::FMeshData::SetBounds(const FBox& Bounds) {
        mBounds = Bounds;
    }

    /**
     * @brief 현재 정점 위치를 모두 감싸는 로컬 공간 경계 상자를 계산해 설정합니다.
     */
    void Asset::FMeshData::ComputeBounds(bool BuildTriangleBlocks) {
        mTriangleBlockBounds.clear();
        if (mPositions.empty()) {
            mBounds = {};

            return;
        }

        FVector Minimum{mPositions.front()};
        FVector Maximum{Minimum};

        for (const FVector& Position : mPositions) {
            Minimum = Minimum.Min(Position);
            Maximum = Maximum.Max(Position);
        }

        mBounds = {Minimum, Maximum};
        if (BuildTriangleBlocks && mIndices.size() >= TriangleBlockMinIndices) {
            BuildTriangleBlockBounds();
        }
    }

    void FMeshData::BuildTriangleBlockBounds() {
        for (Index_t VertexIndex : mIndices) {
            if (VertexIndex >= mPositions.size()) {
                return;
            }
        }

        try {
            mTriangleBlockBounds.reserve((mIndices.size() + TriangleBlockIndexCount - 1) / TriangleBlockIndexCount);
            for (Index_t First{}; First + 2 < mIndices.size(); First += TriangleBlockIndexCount) {
                const Index_t End{std::min(First + TriangleBlockIndexCount, mIndices.size() - mIndices.size() % 3)};
                FVector Minimum{mPositions[mIndices[First]]};
                FVector Maximum{Minimum};

                for (Index_t Index{First + 1}; Index < End; ++Index) {
                    const FVector& Position{mPositions[mIndices[Index]]};
                    Minimum = Minimum.Min(Position);
                    Maximum = Maximum.Max(Position);
                }
                mTriangleBlockBounds.emplace_back(Minimum, Maximum);
            }
        } catch (const std::bad_alloc&) {
            mTriangleBlockBounds.clear();
        }
    }

    /**
     * @brief 재질별 인덱스 구간을 반환합니다.
     */
    Core::TArray<Asset::FSubMesh>& Asset::FMeshData::GetSubMeshes() {
        return mSubMeshes;
    }

    /**
     * @brief 재질별 인덱스 구간을 반환합니다.
     */
    const Core::TArray<Asset::FSubMesh>& Asset::FMeshData::GetSubMeshes() const {
        return mSubMeshes;
    }

    /**
     * @brief 재질 슬롯을 반환합니다.
     */
    Core::TArray<Asset::FMeshMaterialSlot>& Asset::FMeshData::GetMaterialSlots() {
        return mMaterialSlots;
    }

    /**
     * @brief 재질 슬롯을 반환합니다.
     */
    const Core::TArray<Asset::FMeshMaterialSlot>& Asset::FMeshData::GetMaterialSlots() const {
        return mMaterialSlots;
    }

    /**
     * @brief 정점 속성과 인덱스 배열에 할당된 CPU 메모리 바이트 수를 반환합니다.
     */
    std::size_t Asset::FMeshData::GetAllocatedBytes() const {
        std::size_t Bytes{mPositions.capacity() * sizeof(FVector) + mNormals.capacity() * sizeof(FVector) + mTangents.capacity() * sizeof(FVector4) + mUVChannels.capacity() * sizeof(Core::TArray<FVector2>) + mColors.capacity() * sizeof(FVector4) + mIndices.capacity() * sizeof(Uint32)};

        for (const Core::TArray<FVector2>& Channel : mUVChannels) {
            Bytes += Channel.capacity() * sizeof(FVector2);
        }

        Bytes += mSubMeshes.capacity() * sizeof(Asset::FSubMesh) + mMaterialSlots.capacity() * sizeof(Asset::FMeshMaterialSlot);

        for (const Asset::FMeshMaterialSlot& Slot : mMaterialSlots) {
            Bytes += Slot.GetName().capacity() + Slot.GetMaterialPath().capacity();
        }

        return Bytes + mTriangleBlockBounds.capacity() * sizeof(FBox) + (mTriangleBVH != nullptr ? mTriangleBVH->GetAllocatedBytes() : 0);
    }

}
