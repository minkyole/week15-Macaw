/**
 * @file FMatrix.cpp
 * @brief 행 벡터 변환 규약을 사용하는 16바이트 정렬 4×4 행렬입니다.
 * @ingroup Core
 */

#include "Core/Types.h"
#include "Core/Literals/AngleFunctions.h"
#include "Core/Math/FMatrix.h"
#include "Core/Math/FVector.h"
#include "Core/Math/FRotator.h"
#include "Core/Math/FQuat.h"
#include "Core/Math/FTransform.h"
#include "Core/Math/MathUtility.h"
#include "Math/SimdMath.h"

#include <algorithm>
#include <cmath>
#include <limits>

using namespace Core::Literals;

/**
 * @brief FMatrix의 초기 상태와 전달받은 의존성을 구성합니다.
 */
FMatrix::FMatrix() {
    mRows[0] = _mm_set_ps(0.0f, 0.0f, 0.0f, 1.0f);
    mRows[1] = _mm_set_ps(0.0f, 0.0f, 1.0f, 0.0f);
    mRows[2] = _mm_set_ps(0.0f, 1.0f, 0.0f, 0.0f);
    mRows[3] = _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f);
}

/**
 * @brief 항등행렬을 생성합니다.
 */
FMatrix FMatrix::Identity() {
    return {};
}

/**
 * @brief 이동 성분을 갖는 변환 행렬을 생성합니다.
 */
FMatrix FMatrix::Translation(const FVector& Value) {
    FMatrix Result{};
    Result.mRows[3] = _mm_set_ps(1.0f, Value.z, Value.y, Value.x);

    return Result;
}

/**
 * @brief 축별 스케일 행렬을 생성합니다.
 */
FMatrix FMatrix::Scale(const FVector& Value) {
    FMatrix Result{};
    Result.mRows[0] = _mm_set_ps(0.0f, 0.0f, 0.0f, Value.x);
    Result.mRows[1] = _mm_set_ps(0.0f, 0.0f, Value.y, 0.0f);
    Result.mRows[2] = _mm_set_ps(0.0f, Value.z, 0.0f, 0.0f);

    return Result;
}

/**
 * @brief 오일러 회전을 회전 행렬로 변환합니다.
 */
FMatrix FMatrix::Rotation(const FRotator& Value) {
    return Rotation(Value.Quaternion());
}

/**
 * @brief 쿼터니언 회전을 회전 행렬로 변환합니다.
 */
FMatrix FMatrix::Rotation(const FQuat& Value) {
    const __m128 Quaternion{Value.mValue};
    const __m128 Twice{_mm_add_ps(Quaternion, Quaternion)};
    const __m128 ProductX{_mm_mul_ps(Core::Math::Simd::Splat<0>(Twice), Quaternion)};
    const __m128 ProductY{_mm_mul_ps(Core::Math::Simd::Splat<1>(Twice), Quaternion)};
    const __m128 ProductZ{_mm_mul_ps(Core::Math::Simd::Splat<2>(Twice), Quaternion)};

    const float Xx{Core::Math::Simd::Extract<0>(ProductX)};
    const float Xy{Core::Math::Simd::Extract<1>(ProductX)};
    const float Xz{Core::Math::Simd::Extract<2>(ProductX)};
    const float Xw{Core::Math::Simd::Extract<3>(ProductX)};
    const float Yy{Core::Math::Simd::Extract<1>(ProductY)};
    const float Yz{Core::Math::Simd::Extract<2>(ProductY)};
    const float Yw{Core::Math::Simd::Extract<3>(ProductY)};
    const float Zz{Core::Math::Simd::Extract<2>(ProductZ)};
    const float Zw{Core::Math::Simd::Extract<3>(ProductZ)};

    FMatrix Result{};
    Result.mRows[0] = _mm_set_ps(0.0f, Xz - Yw, Xy + Zw, 1.0f - Yy - Zz);
    Result.mRows[1] = _mm_set_ps(0.0f, Yz + Xw, 1.0f - Xx - Zz, Xy - Zw);
    Result.mRows[2] = _mm_set_ps(0.0f, 1.0f - Xx - Yy, Yz - Xw, Xz + Yw);

    return Result;
}

/**
 * @brief 지정한 축을 중심으로 라디안 단위 회전 행렬을 생성합니다.
 */
FMatrix FMatrix::RotationAxis(const FVector& Axis, float Radians) {
    return Rotation(FQuat{Axis, Radians});
}

/**
 * @brief 위치, 회전과 스케일을 행 벡터 규약의 행렬로 합성합니다.
 */
FMatrix FMatrix::FromTransform(const FTransform& Transform) {
    const __m128 Scale{Transform.mScale.mValue};
    FMatrix Result{Rotation(Transform.mRotation)};
    Result.mRows[0] = _mm_mul_ps(Result.mRows[0], Core::Math::Simd::Splat<0>(Scale));
    Result.mRows[1] = _mm_mul_ps(Result.mRows[1], Core::Math::Simd::Splat<1>(Scale));
    Result.mRows[2] = _mm_mul_ps(Result.mRows[2], Core::Math::Simd::Splat<2>(Scale));
    Result.mRows[3] = _mm_add_ps(Transform.mLocation.mValue, _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f));

    return Result;
}

/**
 * @brief 카메라 위치, 전방과 상방으로 뷰 행렬을 생성합니다.
 */
FMatrix FMatrix::LookTo(const FVector& Position, const FVector& Forward, const FVector& Up) {
    const FVector Direction{Forward.Normalized()};
    const FVector Right{Up.Cross(Direction).Normalized()};
    const FVector Vertical{Direction.Cross(Right)};

    FMatrix Result{};
    Result.mRows[0] = _mm_set_ps(0.0f, Direction.x, Vertical.x, Right.x);
    Result.mRows[1] = _mm_set_ps(0.0f, Direction.y, Vertical.y, Right.y);
    Result.mRows[2] = _mm_set_ps(0.0f, Direction.z, Vertical.z, Right.z);
    Result.mRows[3] = _mm_set_ps(1.0f, -Direction.Dot(Position), -Vertical.Dot(Position), -Right.Dot(Position));

    return Result;
}

/**
 * @brief 수직 시야각과 종횡비로 Direct3D 깊이 범위의 원근 투영 행렬을 생성합니다.
 */
FMatrix FMatrix::Perspective(float FieldOfView, float Aspect, float NearPlane, float FarPlane) {
    return Perspective(FieldOfView * 1_deg, Aspect, Core::FLength::FromBase(NearPlane), Core::FLength::FromBase(FarPlane));
}

FMatrix FMatrix::Perspective(Core::FAngle FieldOfView, float Aspect, Core::FLength NearPlane, Core::FLength FarPlane) {
    const float Height{1.0f / Core::Math::Tan(FieldOfView * 0.5f)};
    const float Width{Height / Aspect};
    const float Depth{FarPlane / (FarPlane - NearPlane)};

    FMatrix Result{};
    Result.mRows[0] = _mm_set_ps(0.0f, 0.0f, 0.0f, Width);
    Result.mRows[1] = _mm_set_ps(0.0f, 0.0f, Height, 0.0f);
    Result.mRows[2] = _mm_set_ps(1.0f, Depth, 0.0f, 0.0f);
    Result.mRows[3] = _mm_set_ps(0.0f, -NearPlane.GetBase() * Depth, 0.0f, 0.0f);

    return Result;
}

/**
 * @brief 지정한 가로·세로 범위와 깊이 구간의 정사영 행렬을 만듭니다.
 */
FMatrix FMatrix::Orthographic(float Width, float Height, float NearPlane, float FarPlane) {
    return Orthographic(Core::FLength::FromBase(Width), Core::FLength::FromBase(Height), Core::FLength::FromBase(NearPlane), Core::FLength::FromBase(FarPlane));
}

FMatrix FMatrix::Orthographic(Core::FLength Width, Core::FLength Height, Core::FLength NearPlane, Core::FLength FarPlane) {
    FMatrix Result{};

    Result(0, 0) = 2.0f / Width.GetBase();
    Result(1, 1) = 2.0f / Height.GetBase();
    Result(2, 2) = 1.0f / (FarPlane - NearPlane).GetBase();
    Result(3, 2) = -NearPlane / (FarPlane - NearPlane);

    return Result;
}

/**
 * @brief 대응 성분을 더한 값을 반환합니다.
 */
FMatrix FMatrix::operator+(const FMatrix& Other) const {
    FMatrix Result{};

    for (Index_t Row{}; Row < 4; ++Row) {
        Result.mRows[Row] = _mm_add_ps(mRows[Row], Other.mRows[Row]);
    }

    return Result;
}

/**
 * @brief 대응 성분끼리 뺀 값을 반환합니다.
 */
FMatrix FMatrix::operator-(const FMatrix& Other) const {
    FMatrix Result{};

    for (Index_t Row{}; Row < 4; ++Row) {
        Result.mRows[Row] = _mm_sub_ps(mRows[Row], Other.mRows[Row]);
    }

    return Result;
}

/**
 * @brief 현재 행렬 뒤에 상대 행렬을 적용하는 행 벡터 규약의 곱을 계산합니다.
 */
FMatrix FMatrix::operator*(const FMatrix& Other) const {
    const __m128 OtherX{Other.mRows[0]};
    const __m128 OtherY{Other.mRows[1]};
    const __m128 OtherZ{Other.mRows[2]};
    const __m128 OtherW{Other.mRows[3]};
    FMatrix Result{};

    for (Index_t Row{}; Row < 4; ++Row) {
        const __m128 Value{mRows[Row]};
        const __m128 X{_mm_mul_ps(Core::Math::Simd::Splat<0>(Value), OtherX)};
        const __m128 Y{_mm_mul_ps(Core::Math::Simd::Splat<1>(Value), OtherY)};
        const __m128 Z{_mm_mul_ps(Core::Math::Simd::Splat<2>(Value), OtherZ)};
        const __m128 W{_mm_mul_ps(Core::Math::Simd::Splat<3>(Value), OtherW)};

        Result.mRows[Row] = _mm_add_ps(_mm_add_ps(X, Y), _mm_add_ps(Z, W));
    }

    return Result;
}

/**
 * @brief 각 성분에 스칼라 값을 곱합니다.
 */
FMatrix FMatrix::operator*(float Value) const {
    const __m128 Scale{_mm_set1_ps(Value)};
    FMatrix Result{};

    for (Index_t Row{}; Row < 4; ++Row) {
        Result.mRows[Row] = _mm_mul_ps(mRows[Row], Scale);
    }

    return Result;
}

/**
 * @brief 각 성분을 스칼라 값으로 나눈 결과를 반환합니다.
 */
FMatrix FMatrix::operator/(float Value) const {
    return *this * (1.0f / Value);
}

/**
 * @brief 대응 성분을 현재 값에 더합니다.
 */
FMatrix& FMatrix::operator+=(const FMatrix& Other) {
    *this = *this + Other;

    return *this;
}

/**
 * @brief 대응 성분을 현재 값에서 뺍니다.
 */
FMatrix& FMatrix::operator-=(const FMatrix& Other) {
    *this = *this - Other;

    return *this;
}

/**
 * @brief 현재 행렬 뒤에 상대 행렬을 적용하는 행 벡터 규약의 곱을 계산합니다.
 */
FMatrix& FMatrix::operator*=(const FMatrix& Other) {
    *this = *this * Other;

    return *this;
}

/**
 * @brief 각 성분에 스칼라 값을 곱합니다.
 */
FMatrix& FMatrix::operator*=(float Value) {
    *this = *this * Value;

    return *this;
}

/**
 * @brief 각 성분을 스칼라 값으로 나누어 현재 값에 반영합니다.
 */
FMatrix& FMatrix::operator/=(float Value) {
    *this = *this / Value;

    return *this;
}

/**
 * @brief 모든 성분이 허용 오차 없이 정확히 같은지 검사합니다.
 */
bool FMatrix::operator==(const FMatrix& Other) const {
    for (Index_t Row{}; Row < 4; ++Row) {
        if (!Core::Math::Simd::Equal<4>(mRows[Row], Other.mRows[Row])) {
            return false;
        }
    }

    return true;
}

/**
 * @brief 동차 W=1인 위치를 변환하고 결과 W로 나눕니다.
 */
FVector FMatrix::TransformPosition(const FVector& Position) const {
    const __m128 Homogeneous{_mm_add_ps(Position.mValue, _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f))};
    const __m128 Result{Core::Math::Simd::Transform(Homogeneous, mRows)};

    return FVector{_mm_div_ps(Result, Core::Math::Simd::Splat<3>(Result))};
}

/**
 * @brief 방향 벡터에 스케일과 회전을 적용합니다.
 */
FVector FMatrix::TransformVector(const FVector& Vector) const {
    return FVector{Core::Math::Simd::Transform(Vector.mValue, mRows)};
}

/**
 * @brief 행렬에서 지정한 행의 XYZ 축 성분을 반환합니다.
 */
FVector FMatrix::GetAxis(Index_t Index) const {
    return FVector{mRows[Index]};
}

/**
 * @brief 회전 값을 반환합니다.
 */
FRotator FMatrix::GetRotation() const {
    return GetQuaternion().Rotator();
}

/**
 * @brief 행렬에서 추출한 쿼터니언 회전을 반환합니다.
 */
FQuat FMatrix::GetQuaternion() const {
    FMatrix Rotation{*this};
    Core::TStaticArray<float, 3> Scales{};

    for (Index_t Row{}; Row < 3; ++Row) {
        const __m128 Axis{mRows[Row]};
        const __m128 SizeSquared{Core::Math::Simd::Dot<3>(Axis, Axis)};

        if (!Core::Math::Simd::IsFinite<3>(Axis) || _mm_cvtss_f32(SizeSquared) <= std::numeric_limits<float>::min()) {
            return {};
        }

        const __m128 Size{_mm_sqrt_ps(SizeSquared)};

        Scales[Row] = _mm_cvtss_f32(Size);
        Rotation.mRows[Row] = _mm_div_ps(Axis, Size);
    }

    const float Determinant{_mm_cvtss_f32(Core::Math::Simd::Dot<3>(Core::Math::Simd::Cross3(Rotation.mRows[0], Rotation.mRows[1]), Rotation.mRows[2]))};

    if (!std::isfinite(Determinant) || std::abs(Determinant * Determinant - 1.0f) > 0.0001f) {
        return {};
    }

    if (Determinant < 0.0f) {
        const auto Largest{std::max_element(Scales.begin(), Scales.end())};
        const Index_t Row{static_cast<Index_t>(Largest - Scales.begin())};

        Rotation.mRows[Row] = _mm_xor_ps(Rotation.mRows[Row], _mm_set1_ps(-0.0f));
    }

    const float Trace{Rotation.mRows[0].m128_f32[0] + Rotation.mRows[1].m128_f32[1] + Rotation.mRows[2].m128_f32[2]};
    FQuat Result{};

    if (Trace > 0.0f) {
        const float Scale{2.0f * std::sqrt(Trace + 1.0f)};

        Result = {(Rotation.mRows[1].m128_f32[2] - Rotation.mRows[2].m128_f32[1]) / Scale, (Rotation.mRows[2].m128_f32[0] - Rotation.mRows[0].m128_f32[2]) / Scale, (Rotation.mRows[0].m128_f32[1] - Rotation.mRows[1].m128_f32[0]) / Scale, Scale * 0.25f};
    } else if (Rotation.mRows[0].m128_f32[0] > Rotation.mRows[1].m128_f32[1] && Rotation.mRows[0].m128_f32[0] > Rotation.mRows[2].m128_f32[2]) {
        const float Scale{2.0f * std::sqrt(1.0f + Rotation.mRows[0].m128_f32[0] - Rotation.mRows[1].m128_f32[1] - Rotation.mRows[2].m128_f32[2])};

        Result = {Scale * 0.25f, (Rotation.mRows[0].m128_f32[1] + Rotation.mRows[1].m128_f32[0]) / Scale, (Rotation.mRows[0].m128_f32[2] + Rotation.mRows[2].m128_f32[0]) / Scale, (Rotation.mRows[1].m128_f32[2] - Rotation.mRows[2].m128_f32[1]) / Scale};
    } else if (Rotation.mRows[1].m128_f32[1] > Rotation.mRows[2].m128_f32[2]) {
        const float Scale{2.0f * std::sqrt(1.0f + Rotation.mRows[1].m128_f32[1] - Rotation.mRows[0].m128_f32[0] - Rotation.mRows[2].m128_f32[2])};

        Result = {(Rotation.mRows[0].m128_f32[1] + Rotation.mRows[1].m128_f32[0]) / Scale, Scale * 0.25f, (Rotation.mRows[1].m128_f32[2] + Rotation.mRows[2].m128_f32[1]) / Scale, (Rotation.mRows[2].m128_f32[0] - Rotation.mRows[0].m128_f32[2]) / Scale};
    } else {
        const float Scale{2.0f * std::sqrt(1.0f + Rotation.mRows[2].m128_f32[2] - Rotation.mRows[0].m128_f32[0] - Rotation.mRows[1].m128_f32[1])};

        Result = {(Rotation.mRows[0].m128_f32[2] + Rotation.mRows[2].m128_f32[0]) / Scale, (Rotation.mRows[1].m128_f32[2] + Rotation.mRows[2].m128_f32[1]) / Scale, Scale * 0.25f, (Rotation.mRows[0].m128_f32[1] - Rotation.mRows[1].m128_f32[0]) / Scale};
    }

    return Result.Normalized();
}

bool FMatrix::TryGetTransform(FTransform& Result) const {
    if (!IsFinite() || std::abs(mRows[0].m128_f32[3]) > 0.0001f || std::abs(mRows[1].m128_f32[3]) > 0.0001f || std::abs(mRows[2].m128_f32[3]) > 0.0001f || std::abs(mRows[3].m128_f32[3] - 1.0f) > 0.0001f) {
        return false;
    }

    Core::TStaticArray<float, 3> Scales{};
    Core::TStaticArray<__m128, 3> Axes{};

    for (Index_t Row{}; Row < 3; ++Row) {
        const float Size{std::sqrt(_mm_cvtss_f32(Core::Math::Simd::Dot<3>(mRows[Row], mRows[Row])))};

        if (!std::isfinite(Size) || Size <= std::numeric_limits<float>::min()) {
            return false;
        }

        Scales[Row] = Size;
        Axes[Row] = _mm_div_ps(mRows[Row], _mm_set1_ps(Size));
    }

    // 축을 정규화한 3×3 행렬의 행렬식이 ±1이 아니면 전단이 있어 위치·회전·스케일로 나타낼 수 없습니다.
    const float Determinant{_mm_cvtss_f32(Core::Math::Simd::Dot<3>(Core::Math::Simd::Cross3(Axes[0], Axes[1]), Axes[2]))};

    if (!std::isfinite(Determinant) || std::abs(Determinant * Determinant - 1.0f) > 0.0001f) {
        return false;
    }

    // GetQuaternion이 같은 축을 뒤집어 회전을 구하므로, 스케일에도 같은 부호를 옮겨야 원래 행렬이 복원됩니다.
    if (Determinant < 0.0f) {
        const auto Largest{std::max_element(Scales.begin(), Scales.end())};

        *Largest = -*Largest;
    }

    Result = FTransform{Origin(), GetQuaternion(), FVector{Scales[0], Scales[1], Scales[2]}};

    return Result.IsValid();
}

/**
 * @brief 역행렬의 유효성을 검사하고 계산 가능한 경우 결과에 기록합니다.
 */
bool FMatrix::TryInverse(FMatrix& Result) const {
    FMatrix Working{*this};
    FMatrix Inverse{};

    if (!IsFinite()) {
        return false;
    }

    for (Index_t Column{}; Column < 4; ++Column) {
        Index_t Pivot{Column};

        for (Index_t Row{static_cast<Index_t>(Column + 1)}; Row < 4; ++Row) {
            if (std::abs(Working.mRows[Row].m128_f32[Column]) > std::abs(Working.mRows[Pivot].m128_f32[Column])) {
                Pivot = Row;
            }
        }

        const float Divisor{Working.mRows[Pivot].m128_f32[Column]};

        if (!std::isfinite(Divisor) || Divisor == 0.0f) {
            return false;
        }

        if (Pivot != Column) {
            const __m128 WorkingRow{Working.mRows[Column]};
            const __m128 InverseRow{Inverse.mRows[Column]};

            Working.mRows[Column] = Working.mRows[Pivot];
            Inverse.mRows[Column] = Inverse.mRows[Pivot];
            Working.mRows[Pivot] = WorkingRow;
            Inverse.mRows[Pivot] = InverseRow;
        }

        const __m128 Denominator{_mm_set1_ps(Divisor)};
        const __m128 WorkingPivot{_mm_div_ps(Working.mRows[Column], Denominator)};
        const __m128 InversePivot{_mm_div_ps(Inverse.mRows[Column], Denominator)};

        Working.mRows[Column] = WorkingPivot;
        Inverse.mRows[Column] = InversePivot;

        for (Index_t Row{}; Row < 4; ++Row) {
            if (Row != Column) {
                const __m128 Factor{_mm_set1_ps(Working.mRows[Row].m128_f32[Column])};

                Working.mRows[Row] = _mm_sub_ps(Working.mRows[Row], _mm_mul_ps(Factor, WorkingPivot));
                Inverse.mRows[Row] = _mm_sub_ps(Inverse.mRows[Row], _mm_mul_ps(Factor, InversePivot));
            }
        }

        if (!Working.IsFinite() || !Inverse.IsFinite()) {
            return false;
        }
    }

    Result = Inverse;

    return true;
}

/**
 * @brief 법선 변환에 쓰는 위쪽 3×3 부분의 역전치 행렬을 구합니다.
 */
bool FMatrix::TryGetNormalTransform(FMatrix& Result) const {
    // 행 r0, r1, r2인 3×3 행렬 A의 역전치는 (r1×r2, r2×r0, r0×r1) / det(A)이며 det(A) = r0·(r1×r2)입니다.
    const __m128 Mask{_mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1))};
    const __m128 Row0{_mm_and_ps(mRows[0], Mask)};
    const __m128 Row1{_mm_and_ps(mRows[1], Mask)};
    const __m128 Row2{_mm_and_ps(mRows[2], Mask)};
    const __m128 Cofactor0{Core::Math::Simd::Cross3(Row1, Row2)};
    const __m128 Cofactor1{Core::Math::Simd::Cross3(Row2, Row0)};
    const __m128 Cofactor2{Core::Math::Simd::Cross3(Row0, Row1)};
    const float Determinant{_mm_cvtss_f32(Core::Math::Simd::Dot<3>(Row0, Cofactor0))};

    if (!std::isfinite(Determinant) || Determinant == 0.0f) {
        return false;
    }

    const __m128 Scale{_mm_set1_ps(1.0f / Determinant)};
    FMatrix Normal{};

    Normal.mRows[0] = _mm_mul_ps(Cofactor0, Scale);
    Normal.mRows[1] = _mm_mul_ps(Cofactor1, Scale);
    Normal.mRows[2] = _mm_mul_ps(Cofactor2, Scale);

    if (!Normal.IsFinite()) {
        return false;
    }

    Result = Normal;

    return true;
}

/**
 * @brief 행과 열을 교환한 전치행렬을 반환합니다.
 */
FMatrix FMatrix::Transposed() const {
    FMatrix Result{*this};

    _MM_TRANSPOSE4_PS(Result.mRows[0], Result.mRows[1], Result.mRows[2], Result.mRows[3]);

    return Result;
}

/**
 * @brief 4×4 행렬의 행렬식을 구합니다.
 */
float FMatrix::Determinant() const {
    constexpr Core::TStaticArray<Core::TStaticArray<Int32, 2>, 6> Columns{{{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}}};
    Core::TStaticArray<double, 6> Upper{};
    Core::TStaticArray<double, 6> Lower{};

    for (Index_t Index{}; Index < Columns.size(); ++Index) {
        const Index_t A{static_cast<Index_t>(Columns[Index][0])};
        const Index_t B{static_cast<Index_t>(Columns[Index][1])};

        Upper[Index] = static_cast<double>(mRows[0].m128_f32[A]) * mRows[1].m128_f32[B] - static_cast<double>(mRows[0].m128_f32[B]) * mRows[1].m128_f32[A];
        Lower[Index] = static_cast<double>(mRows[2].m128_f32[A]) * mRows[3].m128_f32[B] - static_cast<double>(mRows[2].m128_f32[B]) * mRows[3].m128_f32[A];
    }

    return static_cast<float>(Upper[0] * Lower[5] - Upper[1] * Lower[4] + Upper[2] * Lower[3] + Upper[3] * Lower[2] - Upper[4] * Lower[1] + Upper[5] * Lower[0]);
}

/**
 * @brief 행렬의 이동 성분을 반환합니다.
 */
FVector FMatrix::Origin() const {
    return FVector{mRows[3]};
}

/**
 * @brief 모든 유효 성분에 NaN이나 무한대가 없는지 검사합니다.
 */
bool FMatrix::IsFinite() const {
    for (Index_t Row{}; Row < 4; ++Row) {
        if (!Core::Math::Simd::IsFinite<4>(mRows[Row])) {
            return false;
        }
    }

    return true;
}

/**
 * @brief 현재 변환이 허용 오차 이내에서 항등 변환인지 검사합니다.
 */
bool FMatrix::IsIdentity(float Tolerance) const {
    return Equals(FMatrix{}, Tolerance);
}

/**
 * @brief 각 성분의 차이가 지정한 허용 오차 이내인지 검사합니다.
 */
bool FMatrix::Equals(const FMatrix& Other, float Tolerance) const {
    for (Index_t Row{}; Row < 4; ++Row) {
        if (!Core::Math::Simd::NearEqual<4>(mRows[Row], Other.mRows[Row], Tolerance)) {
            return false;
        }
    }

    return true;
}

/**
 * @brief 각 성분에 스칼라 값을 곱합니다.
 */
FMatrix operator*(float Value, const FMatrix& Matrix) {
    return Matrix * Value;
}

/**
 * @brief 지정한 행과 열의 행렬 성분을 참조합니다.
 */
float& FMatrix::operator()(Index_t Row, Index_t Column) {
    return mRows[Row].m128_f32[Column];
}

/**
 * @brief 지정한 행과 열의 행렬 성분을 참조합니다.
 */
const float& FMatrix::operator()(Index_t Row, Index_t Column) const {
    return mRows[Row].m128_f32[Column];
}
