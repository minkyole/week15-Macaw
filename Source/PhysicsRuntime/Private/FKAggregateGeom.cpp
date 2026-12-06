/**
 * @file FKAggregateGeom.cpp
 * @brief 하나의 바디를 구성하는 단순 충돌 형상 묶음입니다.
 * @ingroup PhysicsRuntime
 */

#include "Core/Types.h"
#include "Core/Math/FMatrix.h"
#include "PhysicsRuntime/FKAggregateGeom.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

namespace PhysicsRuntime {

    namespace {

        /**
         * @brief 광선 O + tD가 중심 C, 반지름 R인 구에 처음 들어가는 t를 구합니다. 시작점이 안이면 0입니다.
         */
        std::optional<float> RaySphere(const FVector& Origin, const FVector& Direction, const FVector& Center, float Radius) {
            const FVector Offset{Origin - Center};
            const float A{Direction.Dot(Direction)};
            const float B{Offset.Dot(Direction)};
            const float C{Offset.Dot(Offset) - Radius * Radius};

            if (C <= 0.0f) {
                return 0.0f;
            }

            const float Discriminant{B * B - A * C};

            if (B >= 0.0f || A <= 0.0f || Discriminant < 0.0f) {
                return {};
            }

            return (-B - std::sqrt(Discriminant)) / A;
        }

        /**
         * @brief 광선이 원점 중심, 반 크기 HalfExtent인 축 정렬 상자에 처음 들어가는 t를 구합니다. 시작점이 안이면 0입니다.
         */
        std::optional<float> RayBox(const FVector& Origin, const FVector& Direction, const FVector& HalfExtent) {
            float Near{0.0f};
            float Far{std::numeric_limits<float>::max()};
            const float Origins[3]{Origin.x, Origin.y, Origin.z};
            const float Directions[3]{Direction.x, Direction.y, Direction.z};
            const float Extents[3]{HalfExtent.x, HalfExtent.y, HalfExtent.z};

            for (int Axis{}; Axis < 3; ++Axis) {
                if (std::abs(Directions[Axis]) < 1.0e-12f) {
                    if (std::abs(Origins[Axis]) > Extents[Axis]) {
                        return {};
                    }

                    continue;
                }

                float Enter{(-Extents[Axis] - Origins[Axis]) / Directions[Axis]};
                float Exit{(Extents[Axis] - Origins[Axis]) / Directions[Axis]};

                if (Enter > Exit) {
                    std::swap(Enter, Exit);
                }

                Near = std::max(Near, Enter);
                Far = std::min(Far, Exit);

                if (Near > Far) {
                    return {};
                }
            }

            return Near;
        }

        /**
         * @brief 광선이 중심 Center, 단위 축 Axis, 반 길이 HalfLength, 반지름 Radius인 캡슐에 처음 들어가는 t를 구합니다.
         * @details 옆면 원기둥과 양 끝 반구를 따로 검사해 가장 작은 값을 고릅니다. 시작점이 안이면 0입니다.
         */
        std::optional<float> RayCapsule(const FVector& Origin, const FVector& Direction, const FVector& Center, const FVector& Axis, float HalfLength, float Radius) {
            const FVector Offset{Origin - Center};
            const float OriginAlong{Offset.Dot(Axis)};
            const float DirectionAlong{Direction.Dot(Axis)};
            const FVector OffsetSide{Offset - Axis * OriginAlong};
            const FVector DirectionSide{Direction - Axis * DirectionAlong};
            const float Clamped{std::clamp(OriginAlong, -HalfLength, HalfLength)};

            if ((Offset - Axis * Clamped).LengthSquared() <= Radius * Radius) {
                return 0.0f;
            }

            std::optional<float> Best{};
            const auto Keep{[&Best](std::optional<float> Candidate) {
                if (Candidate.has_value() && *Candidate >= 0.0f && (!Best.has_value() || *Candidate < *Best)) {
                    Best = Candidate;
                }
            }};

            const float A{DirectionSide.Dot(DirectionSide)};
            const float B{OffsetSide.Dot(DirectionSide)};
            const float C{OffsetSide.Dot(OffsetSide) - Radius * Radius};
            const float Discriminant{B * B - A * C};

            if (A > 1.0e-12f && Discriminant >= 0.0f) {
                const float T{(-B - std::sqrt(Discriminant)) / A};

                if (std::abs(OriginAlong + DirectionAlong * T) <= HalfLength) {
                    Keep(T);
                }
            }

            Keep(RaySphere(Origin, Direction, Center - Axis * HalfLength, Radius));
            Keep(RaySphere(Origin, Direction, Center + Axis * HalfLength, Radius));

            return Best;
        }

        /**
         * @brief 광선이 삼각형과 만나는 t를 양면으로 구합니다.
         */
        std::optional<float> RayTriangle(const FVector& Origin, const FVector& Direction, const FVector& A, const FVector& B, const FVector& C) {
            const FVector Edge1{B - A};
            const FVector Edge2{C - A};
            const FVector P{Direction.Cross(Edge2)};
            const float Determinant{Edge1.Dot(P)};

            if (std::abs(Determinant) < 1.0e-12f) {
                return {};
            }

            const float InverseDeterminant{1.0f / Determinant};
            const FVector ToOrigin{Origin - A};
            const float U{ToOrigin.Dot(P) * InverseDeterminant};

            if (U < 0.0f || U > 1.0f) {
                return {};
            }

            const FVector Q{ToOrigin.Cross(Edge1)};
            const float V{Direction.Dot(Q) * InverseDeterminant};

            if (V < 0.0f || U + V > 1.0f) {
                return {};
            }

            return Edge2.Dot(Q) * InverseDeterminant;
        }

    }

    /**
     * @brief 포함한 모든 형상의 개수를 반환합니다.
     */
    Index_t PhysicsRuntime::FKAggregateGeom::GetElementCount() const {
        return mSphereElems.size() + mBoxElems.size() + mSphylElems.size() + mConvexElems.size();
    }

    /**
     * @brief 포함한 형상이 없는지 검사합니다.
     */
    bool PhysicsRuntime::FKAggregateGeom::IsEmpty() const {
        return GetElementCount() == 0;
    }

    std::optional<FBox> FKAggregateGeom::CalcAABB(const FMatrix& LocalToWorld) const {
        if (IsEmpty() || !LocalToWorld.IsFinite()) {
            return {};
        }

        std::optional<FBox> Bounds{};
        const auto Include{[&Bounds](const FBox& ShapeBounds) {
            if (!ShapeBounds.mMinimum.IsFinite() || !ShapeBounds.mMaximum.IsFinite()) {
                return;
            }

            if (Bounds.has_value()) {
                Bounds->mMinimum = Bounds->mMinimum.Min(ShapeBounds.mMinimum);
                Bounds->mMaximum = Bounds->mMaximum.Max(ShapeBounds.mMaximum);
            } else {
                Bounds = ShapeBounds;
            }
        }};

        const FVector UnitSphereExtent{
            FVector{LocalToWorld(0, 0), LocalToWorld(1, 0), LocalToWorld(2, 0)}.Length(),
            FVector{LocalToWorld(0, 1), LocalToWorld(1, 1), LocalToWorld(2, 1)}.Length(),
            FVector{LocalToWorld(0, 2), LocalToWorld(1, 2), LocalToWorld(2, 2)}.Length()
        };

        for (const FKSphereElem& Sphere : mSphereElems) {
            if (!Sphere.mRadius.IsFinite() || Sphere.mRadius <= Core::FLength{}) {
                continue;
            }

            const FVector Center{LocalToWorld.TransformPosition(Sphere.mCenter)};
            const FVector Extent{UnitSphereExtent * Sphere.mRadius.GetBase()};
            Include(FBox{Center - Extent, Center + Extent});
        }

        for (const FKBoxElem& Box : mBoxElems) {
            if (!Box.mHalfExtent.IsFinite() || Box.mHalfExtent.x <= 0.0f || Box.mHalfExtent.y <= 0.0f || Box.mHalfExtent.z <= 0.0f || !Box.mRotation.IsFinite()) {
                continue;
            }

            const FMatrix ShapeToWorld{FMatrix::Rotation(Box.mRotation) * FMatrix::Translation(Box.mCenter) * LocalToWorld};
            Include(FBox{-Box.mHalfExtent, Box.mHalfExtent}.Transformed(ShapeToWorld));
        }

        for (const FKSphylElem& Capsule : mSphylElems) {
            if (!Capsule.mRadius.IsFinite() || Capsule.mRadius <= Core::FLength{} || !Capsule.mLength.IsFinite() || Capsule.mLength < Core::FLength{} || !Capsule.mRotation.IsFinite()) {
                continue;
            }

            const FVector Center{LocalToWorld.TransformPosition(Capsule.mCenter)};
            const FVector Axis{LocalToWorld.TransformVector(Capsule.mRotation.Quaternion().UpVector())};
            const FVector Extent{Axis.Abs() * (Capsule.mLength.GetBase() * 0.5f) + UnitSphereExtent * Capsule.mRadius.GetBase()};
            Include(FBox{Center - Extent, Center + Extent});
        }

        for (const FKConvexElem& Convex : mConvexElems) {
            if (!Convex.IsValid()) {
                continue;
            }

            for (const FVector& Vertex : Convex.mVertices) {
                const FVector Position{LocalToWorld.TransformPosition(Vertex)};
                Include(FBox{Position, Position});
            }
        }

        return Bounds;
    }

    /**
     * @brief 월드 광선이 형상 중 하나와 처음 만나는 거리를 찾습니다.
     */
    bool FKAggregateGeom::Raycast(const FMatrix& LocalToWorld, const FVector& Origin, const FVector& Direction, float& Distance, bool IncludeEnd) const {
        FMatrix WorldToLocal{};

        if (IsEmpty() || !LocalToWorld.IsFinite() || !LocalToWorld.TryInverse(WorldToLocal)) {
            return false;
        }

        // 방향을 정규화하지 않고 로컬로 옮기므로, 로컬에서 구한 t가 그대로 월드 거리입니다.
        const FVector LocalOrigin{WorldToLocal.TransformPosition(Origin)};
        const FVector LocalDirection{WorldToLocal.TransformVector(Direction)};

        if (!LocalOrigin.IsFinite() || !LocalDirection.IsFinite()) {
            return false;
        }

        bool Found{};
        const auto Keep{[&](std::optional<float> Candidate) {
            if (Candidate.has_value() && std::isfinite(*Candidate) && *Candidate >= 0.0f && (*Candidate < Distance || (IncludeEnd && *Candidate <= Distance))) {
                Distance = *Candidate;
                Found = true;
            }
        }};

        for (const FKSphereElem& Sphere : mSphereElems) {
            if (Sphere.mRadius.IsFinite() && Sphere.mRadius > Core::FLength{}) {
                Keep(RaySphere(LocalOrigin, LocalDirection, Sphere.mCenter, Sphere.mRadius.GetBase()));
            }
        }

        for (const FKBoxElem& Box : mBoxElems) {
            FMatrix LocalToBox{};

            if (!Box.mHalfExtent.IsFinite() || Box.mHalfExtent.x <= 0.0f || Box.mHalfExtent.y <= 0.0f || Box.mHalfExtent.z <= 0.0f || !Box.mRotation.IsFinite()
                || !(FMatrix::Rotation(Box.mRotation) * FMatrix::Translation(Box.mCenter)).TryInverse(LocalToBox)) {
                continue;
            }

            Keep(RayBox(LocalToBox.TransformPosition(LocalOrigin), LocalToBox.TransformVector(LocalDirection), Box.mHalfExtent));
        }

        for (const FKSphylElem& Capsule : mSphylElems) {
            if (!Capsule.mRadius.IsFinite() || Capsule.mRadius <= Core::FLength{} || !Capsule.mLength.IsFinite() || Capsule.mLength < Core::FLength{} || !Capsule.mRotation.IsFinite()) {
                continue;
            }

            Keep(RayCapsule(LocalOrigin, LocalDirection, Capsule.mCenter, Capsule.mRotation.Quaternion().UpVector(), Capsule.mLength.GetBase() * 0.5f, Capsule.mRadius.GetBase()));
        }

        for (const FKConvexElem& Convex : mConvexElems) {
            if (!Convex.IsValid()) {
                continue;
            }

            for (Index_t Index{}; Index + 2 < Convex.mIndices.size(); Index += 3) {
                Keep(RayTriangle(LocalOrigin, LocalDirection, Convex.mVertices[Convex.mIndices[Index]], Convex.mVertices[Convex.mIndices[Index + 1]], Convex.mVertices[Convex.mIndices[Index + 2]]));
            }
        }

        return Found;
    }

}
