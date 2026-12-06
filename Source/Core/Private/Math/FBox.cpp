/**
 * @file FBox.cpp
 * @brief 최솟값과 최댓값으로 정의하는 축 정렬 경계 상자입니다.
 * @ingroup Core
 */

#include "Core/Math/FBox.h"
#include "Core/Math/FMatrix.h"
#include "Core/Math/FRay.h"
#include "Math/SimdMath.h"

#include <algorithm>
#include <limits>

FRayBoxIntersection::FRayBoxIntersection(const FRay& Ray)
    : mOrigin(Ray.mOrigin.mValue),
      mDirection(Ray.mDirection.mValue),
      mParallel(_mm_cmpeq_ps(mDirection, _mm_setzero_ps())) {
    mDirection = _mm_or_ps(_mm_andnot_ps(mParallel, mDirection), _mm_and_ps(mParallel, _mm_set1_ps(1.0f)));
    const __m128 Magnitude{_mm_andnot_ps(_mm_set1_ps(-0.0f), mDirection)};
    mUseDivision = (_mm_movemask_ps(_mm_cmplt_ps(Magnitude, _mm_set1_ps(std::numeric_limits<float>::min()))) & 7) != 0;
    if (!mUseDivision) {
        mInverseDirection = _mm_div_ps(_mm_set1_ps(1.0f), mDirection);
    }
}

bool FRayBoxIntersection::Intersects(const FBox& Bounds, float MaximumDistance) const {
    float Entry{};
    return Intersects(Bounds.mMinimum, Bounds.mMaximum, MaximumDistance, Entry);
}

bool FRayBoxIntersection::Intersects(const FVector& Minimum, const FVector& Maximum, float MaximumDistance, float& Entry) const {
    const __m128 Sign{_mm_set1_ps(-0.0f)};
    const __m128 Magnitude{_mm_max_ps(_mm_andnot_ps(Sign, mOrigin), _mm_max_ps(_mm_andnot_ps(Sign, Minimum.mValue), _mm_andnot_ps(Sign, Maximum.mValue)))};
    const __m128 Padding{_mm_mul_ps(Magnitude, _mm_set1_ps(8.0f * std::numeric_limits<float>::epsilon()))};
    const __m128 Lower{_mm_sub_ps(_mm_sub_ps(Minimum.mValue, mOrigin), Padding)};
    const __m128 Upper{_mm_add_ps(_mm_sub_ps(Maximum.mValue, mOrigin), Padding)};
    const __m128 Outside{_mm_or_ps(_mm_cmpgt_ps(Lower, _mm_setzero_ps()), _mm_cmplt_ps(Upper, _mm_setzero_ps()))};
    if ((_mm_movemask_ps(_mm_and_ps(mParallel, Outside)) & 7) != 0) {
        return false;
    }

    const __m128 First{mUseDivision ? _mm_div_ps(Lower, mDirection) : _mm_mul_ps(Lower, mInverseDirection)};
    const __m128 Second{mUseDivision ? _mm_div_ps(Upper, mDirection) : _mm_mul_ps(Upper, mInverseDirection)};
    const __m128 Near{_mm_or_ps(_mm_andnot_ps(mParallel, _mm_min_ps(First, Second)), _mm_and_ps(mParallel, _mm_set1_ps(-std::numeric_limits<float>::infinity())))};
    const __m128 Far{_mm_or_ps(_mm_andnot_ps(mParallel, _mm_max_ps(First, Second)), _mm_and_ps(mParallel, _mm_set1_ps(std::numeric_limits<float>::infinity())))};

    Entry = std::max({0.0f, Core::Math::Simd::Extract<0>(Near), Core::Math::Simd::Extract<1>(Near), Core::Math::Simd::Extract<2>(Near)});
    const float Exit{std::min({MaximumDistance, Core::Math::Simd::Extract<0>(Far), Core::Math::Simd::Extract<1>(Far), Core::Math::Simd::Extract<2>(Far)})};
    return Entry <= Exit;
}

/**
 * @brief FBox의 초기 상태와 전달받은 의존성을 구성합니다.
 */
FBox::FBox(const FVector& Minimum, const FVector& Maximum)
	: mMinimum{Minimum},
	  mMaximum{Maximum} {
}

/**
 * @brief 광선이 최대 거리 이내에서 축 정렬 경계 상자와 교차하는지 검사합니다.
 */
bool FBox::Intersects(const FRay& Ray, float MaximumDistance) const {
    const __m128 Origin{Ray.mOrigin.mValue};
    const __m128 Direction{Ray.mDirection.mValue};
    const __m128 Minimum{mMinimum.mValue};
    const __m128 Maximum{mMaximum.mValue};
    const __m128 Magnitude{_mm_andnot_ps(_mm_set1_ps(-0.0f), Direction)};
    const __m128 Parallel{_mm_cmple_ps(Magnitude, _mm_set1_ps(0.0000001f))};
    const __m128 Outside{_mm_or_ps(_mm_cmplt_ps(Origin, Minimum), _mm_cmpgt_ps(Origin, Maximum))};

    if ((_mm_movemask_ps(_mm_and_ps(Parallel, Outside)) & 7) != 0) {
        return false;
    }

    const __m128 SafeDirection{_mm_or_ps(_mm_andnot_ps(Parallel, Direction), _mm_and_ps(Parallel, _mm_set1_ps(1.0f)))};
    const __m128 First{_mm_div_ps(_mm_sub_ps(Minimum, Origin), SafeDirection)};
    const __m128 Second{_mm_div_ps(_mm_sub_ps(Maximum, Origin), SafeDirection)};
    const __m128 Near{_mm_or_ps(_mm_andnot_ps(Parallel, _mm_min_ps(First, Second)), _mm_and_ps(Parallel, _mm_set1_ps(-std::numeric_limits<float>::max())))};
    const __m128 Far{_mm_or_ps(_mm_andnot_ps(Parallel, _mm_max_ps(First, Second)), _mm_and_ps(Parallel, _mm_set1_ps(std::numeric_limits<float>::max())))};

    const float Entry{std::max({0.0f, Core::Math::Simd::Extract<0>(Near), Core::Math::Simd::Extract<1>(Near), Core::Math::Simd::Extract<2>(Near)})};
    const float Exit{std::min({MaximumDistance, Core::Math::Simd::Extract<0>(Far), Core::Math::Simd::Extract<1>(Far), Core::Math::Simd::Extract<2>(Far)})};

    return Entry <= Exit;
}

/**
 * @brief 경계 상자의 모서리를 변환한 뒤 새 축 정렬 경계 상자를 계산합니다.
 */
FBox FBox::Transformed(const FMatrix& Matrix) const {
    const __m128 Minimum{mMinimum.mValue};
    const __m128 Maximum{mMaximum.mValue};
    const __m128 Center{_mm_mul_ps(_mm_add_ps(Minimum, Maximum), _mm_set1_ps(0.5f))};
    const __m128 Extent{_mm_mul_ps(_mm_sub_ps(Maximum, Minimum), _mm_set1_ps(0.5f))};
    const __m128 Homogeneous{_mm_add_ps(Center, _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f))};
    const __m128 TransformedCenter{Core::Math::Simd::Transform(Homogeneous, Matrix.mRows)};
    const __m128 ExtentX{_mm_mul_ps(_mm_andnot_ps(_mm_set1_ps(-0.0f), Matrix.mRows[0]), Core::Math::Simd::Splat<0>(Extent))};
    const __m128 ExtentY{_mm_mul_ps(_mm_andnot_ps(_mm_set1_ps(-0.0f), Matrix.mRows[1]), Core::Math::Simd::Splat<1>(Extent))};
    const __m128 ExtentZ{_mm_mul_ps(_mm_andnot_ps(_mm_set1_ps(-0.0f), Matrix.mRows[2]), Core::Math::Simd::Splat<2>(Extent))};
    const __m128 TransformedExtent{_mm_add_ps(_mm_add_ps(ExtentX, ExtentY), ExtentZ)};

    return {FVector{_mm_sub_ps(TransformedCenter, TransformedExtent)}, FVector{_mm_add_ps(TransformedCenter, TransformedExtent)}};
}
