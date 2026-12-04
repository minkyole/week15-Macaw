/**
 * @file FMatrix.h
 * @brief 행 벡터 변환 규약을 사용하는 16바이트 정렬 4×4 행렬입니다.
 * @ingroup Core
 */

#pragma once

#include "Core/Literals/QuantityTypes.h"

#include "Core/Types.h"
#include "Core/ReflectionMacros.h"
#include "Core/Math/FVector.h"
#include "Core/Math/FRotator.h"
#include "Core/Math/FQuat.h"

struct FTransform;
struct FVector4;

/**
 * @brief 행 벡터 변환 규약을 사용하는 16바이트 정렬 4×4 행렬입니다.
 * @ingroup Core
 */
struct alignas(16) FMatrix {
private:
    /**
     * @brief FBox가 내부 SIMD 저장소에 직접 접근하도록 허용합니다.
     */
    friend struct FBox;

    /**
     * @brief FVector4가 내부 SIMD 저장소에 직접 접근하도록 허용합니다.
     */
    friend struct FVector4;

public:
    /**
     * @brief FMatrix의 초기 상태와 전달받은 의존성을 구성합니다.
     */
    FMatrix();

    /**
     * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
     */
    ~FMatrix() = default;

    /**
     * @brief 상대 값의 상태로 객체를 복사하거나 이동 생성합니다.
     * @param[in] Other 복사할 원본 값입니다.
     */
    FMatrix(const FMatrix& Other) = default;

    /**
     * @brief 상대 값의 상태를 대입합니다.
     * @param[in] Other 복사할 원본 값입니다.
     * @return 갱신된 자기 자신(*this)의 참조입니다.
     */
    FMatrix& operator=(const FMatrix& Other) = default;

    /**
     * @brief 상대 값의 상태로 객체를 복사하거나 이동 생성합니다.
     * @param[in] Other 이동할 원본 값입니다.
     */
    FMatrix(FMatrix&& Other) noexcept = default;

    /**
     * @brief 상대 값의 상태를 대입합니다.
     * @param[in] Other 이동할 원본 값입니다.
     * @return 갱신된 자기 자신(*this)의 참조입니다.
     */
    FMatrix& operator=(FMatrix&& Other) noexcept = default;

public:
    /**
     * @brief 항등행렬을 생성합니다.
     * @return 연산을 적용한 새 값입니다.
     */
    static FMatrix Identity();

    /**
     * @brief 이동 성분을 갖는 변환 행렬을 생성합니다.
     * @param[in] Value 입력 값입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    static FMatrix Translation(const FVector& Value);

    /**
     * @brief 축별 스케일 행렬을 생성합니다.
     * @param[in] Value 입력 값입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    static FMatrix Scale(const FVector& Value);

    /**
     * @brief 오일러 회전을 회전 행렬로 변환합니다.
     * @param[in] Value 입력 값입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    static FMatrix Rotation(const FRotator& Value);

    /**
     * @brief 쿼터니언 회전을 회전 행렬로 변환합니다.
     * @param[in] Value 입력 값입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    static FMatrix Rotation(const FQuat& Value);

    /**
     * @brief 지정한 축을 중심으로 라디안 단위 회전 행렬을 생성합니다.
     * @param[in] Axis 회전축입니다.
     * @param[in] Radians 라디안 단위 각도입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    static FMatrix RotationAxis(const FVector& Axis, float Radians);

    /**
     * @brief 위치, 회전과 스케일을 행 벡터 규약의 행렬로 합성합니다.
     * @param[in] Transform 적용할 위치, 회전과 스케일입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    static FMatrix FromTransform(const FTransform& Transform);

    /**
     * @brief 카메라 위치, 전방과 상방으로 뷰 행렬을 생성합니다.
     * @param[in] Position 변환하거나 투영할 위치입니다.
     * @param[in] Forward 카메라의 전방 방향입니다.
     * @param[in] Up 카메라의 상방 방향입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    static FMatrix LookTo(const FVector& Position, const FVector& Forward, const FVector& Up);

    /**
     * @brief 수직 시야각과 종횡비로 Direct3D 깊이 범위의 원근 투영 행렬을 생성합니다.
     * @param[in] FieldOfView 도 단위 수직 시야각입니다.
     * @param[in] Aspect 가로 크기를 세로 크기로 나눈 종횡비입니다.
     * @param[in] NearPlane 가까운 절단면까지의 거리입니다.
     * @param[in] FarPlane 먼 절단면까지의 거리입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    static FMatrix Perspective(float FieldOfView, float Aspect, float NearPlane, float FarPlane);
    static FMatrix Perspective(Core::FAngle FieldOfView, float Aspect, Core::FLength NearPlane, Core::FLength FarPlane);

    /**
     * @brief 지정한 가로·세로 범위와 깊이 구간의 정사영 행렬을 만듭니다.
     * @param[in] Width 뷰 볼륨의 가로 월드 길이입니다.
     * @param[in] Height 뷰 볼륨의 세로 월드 길이입니다.
     * @param[in] NearPlane 가까운 클리핑 평면 거리입니다.
     * @param[in] FarPlane 먼 클리핑 평면 거리입니다.
     * @return 계산하거나 조회한 값입니다.
     */
    static FMatrix Orthographic(float Width, float Height, float NearPlane, float FarPlane);
    static FMatrix Orthographic(Core::FLength Width, Core::FLength Height, Core::FLength NearPlane, Core::FLength FarPlane);

    /**
     * @brief 대응 성분을 더한 값을 반환합니다.
     * @param[in] Other 더할 값입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    FMatrix operator+(const FMatrix& Other) const;

    /**
     * @brief 대응 성분끼리 뺀 값을 반환합니다.
     * @param[in] Other 뺄 값입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    FMatrix operator-(const FMatrix& Other) const;

    /**
     * @brief 현재 행렬 뒤에 상대 행렬을 적용하는 행 벡터 규약의 곱을 계산합니다.
     * @param[in] Other 현재 행렬 다음에 적용할 오른쪽 행렬입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    FMatrix operator*(const FMatrix& Other) const;

    /**
     * @brief 각 성분에 스칼라 값을 곱합니다.
     * @param[in] Value 각 성분에 곱할 스칼라 값입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    FMatrix operator*(float Value) const;

    /**
     * @brief 각 성분을 스칼라 값으로 나눈 결과를 반환합니다.
     * @param[in] Value 각 성분을 나눌 스칼라 값입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    FMatrix operator/(float Value) const;

    /**
     * @brief 대응 성분을 현재 값에 더합니다.
     * @param[in] Other 더할 값입니다.
     * @return 갱신된 자기 자신(*this)의 참조입니다.
     */
    FMatrix& operator+=(const FMatrix& Other);

    /**
     * @brief 대응 성분을 현재 값에서 뺍니다.
     * @param[in] Other 뺄 값입니다.
     * @return 갱신된 자기 자신(*this)의 참조입니다.
     */
    FMatrix& operator-=(const FMatrix& Other);

    /**
     * @brief 현재 행렬 뒤에 상대 행렬을 적용하는 행 벡터 규약의 곱을 계산합니다.
     * @param[in] Other 현재 행렬 다음에 적용할 오른쪽 행렬입니다.
     * @return 갱신된 자기 자신(*this)의 참조입니다.
     */
    FMatrix& operator*=(const FMatrix& Other);

    /**
     * @brief 각 성분에 스칼라 값을 곱합니다.
     * @param[in] Value 각 성분에 곱할 스칼라 값입니다.
     * @return 갱신된 자기 자신(*this)의 참조입니다.
     */
    FMatrix& operator*=(float Value);

    /**
     * @brief 각 성분을 스칼라 값으로 나누어 현재 값에 반영합니다.
     * @param[in] Value 각 성분을 나눌 스칼라 값입니다.
     * @return 갱신된 자기 자신(*this)의 참조입니다.
     */
    FMatrix& operator/=(float Value);

    /**
     * @brief 모든 성분이 허용 오차 없이 정확히 같은지 검사합니다.
     * @param[in] Other 비교할 상대 값입니다.
     * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
     */
    bool operator==(const FMatrix& Other) const;

    /**
     * @brief 동차 W=1인 위치를 변환하고 결과 W로 나눕니다.
     * @param[in] Position 변환하거나 투영할 위치입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    FVector TransformPosition(const FVector& Position) const;

    /**
     * @brief 방향 벡터에 스케일과 회전을 적용합니다.
     * @param[in] Vector 연산에 사용할 벡터입니다.
     * @return 연산을 적용한 새 값입니다.
     */
    FVector TransformVector(const FVector& Vector) const;

    /**
     * @brief 행렬에서 지정한 행의 XYZ 축 성분을 반환합니다.
     * @param[in] Index 가져올 축의 인덱스(0=X, 1=Y, 2=Z)입니다.
     * @return 행렬에서 지정한 행의 XYZ 축 성분입니다.
     * @note Index는 0부터 3까지여야 합니다.
     */
    FVector GetAxis(Index_t Index) const;

    /**
     * @brief 회전 값을 반환합니다.
     * @return 회전 값입니다.
     */
    FRotator GetRotation() const;

    /**
     * @brief 행렬에서 추출한 쿼터니언 회전을 반환합니다.
     * @return 행렬에서 추출한 쿼터니언 회전입니다.
     */
    FQuat GetQuaternion() const;

    /**
     * @brief 아핀 행렬을 위치·회전·스케일로 분해합니다.
     * @details 행렬식이 음수이면 GetQuaternion과 같이 가장 큰 스케일 축의 부호를 뒤집습니다.
     * @param[out] Result 분해한 변환을 받을 출력 값입니다.
     * @return 전단·투영이 없고 모든 축의 크기가 유효해 분해했으면 true입니다.
     */
    bool TryGetTransform(FTransform& Result) const;

    /**
     * @brief 역행렬의 유효성을 검사하고 계산 가능한 경우 결과에 기록합니다.
     * @param[out] Result 역행렬을 받을 출력 값입니다.
     * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
     */
    bool TryInverse(FMatrix& Result) const;

    /**
     * @brief 법선 변환에 쓰는 위쪽 3×3 부분의 역전치 행렬을 구합니다.
     * @details 3×3 여인수 행렬을 행렬식으로 나누어 구하며, 4번째 행과 열은 항등 행렬 값으로 채웁니다.
     *          아핀 행렬이면 TryInverse 결과를 전치한 행렬의 위쪽 3×3과 같습니다.
     * @param[out] Result 역전치 행렬을 받을 출력 값입니다.
     * @return 3×3 부분이 유한하고 역행렬을 가지면 true입니다.
     */
    bool TryGetNormalTransform(FMatrix& Result) const;

    /**
     * @brief 행과 열을 교환한 전치행렬을 반환합니다.
     * @return 연산을 적용한 새 값입니다.
     */
    FMatrix Transposed() const;

    /**
     * @brief 4×4 행렬의 행렬식을 구합니다.
     * @return 연산을 적용한 새 값입니다.
     */
    float Determinant() const;

    /**
     * @brief 행렬의 이동 성분을 반환합니다.
     * @return 연산을 적용한 새 값입니다.
     */
    FVector Origin() const;

    /**
     * @brief 모든 유효 성분에 NaN이나 무한대가 없는지 검사합니다.
     * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
     */
    bool IsFinite() const;

    /**
     * @brief 현재 변환이 허용 오차 이내에서 항등 변환인지 검사합니다.
     * @param[in] Tolerance 항등 행렬과 비교할 성분별 허용 차이입니다.
     * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
     */
    bool IsIdentity(float Tolerance = 0.0001f) const;

    /**
     * @brief 각 성분의 차이가 지정한 허용 오차 이내인지 검사합니다.
     * @param[in] Other 비교할 상대 값입니다.
     * @param[in] Tolerance 같다고 볼 성분별 최대 차이입니다.
     * @return 조건을 만족하거나 작업이 성공하면 true, 그렇지 않으면 false입니다.
     */
    bool Equals(const FMatrix& Other, float Tolerance = 0.0001f) const;

    /**
     * @brief 지정한 행과 열의 행렬 성분을 참조합니다.
     * @param[in] Row 0부터 시작하는 행 인덱스입니다.
     * @param[in] Column 0부터 시작하는 열 인덱스입니다.
     * @return 소유 객체가 유지하는 값의 참조입니다.
     * @note Row와 Column은 각각 0부터 3까지여야 합니다.
     */
    float& operator()(Index_t Row, Index_t Column);

    /**
     * @brief 지정한 행과 열의 행렬 성분을 참조합니다.
     * @param[in] Row 0부터 시작하는 행 인덱스입니다.
     * @param[in] Column 0부터 시작하는 열 인덱스입니다.
     * @return 소유 객체가 유지하는 값의 참조입니다.
     * @note Row와 Column은 각각 0부터 3까지여야 합니다.
     */
    const float& operator()(Index_t Row, Index_t Column) const;

private:
    /**
     * @brief SIMD 행 벡터 네 개입니다.
     */
    __m128 mRows[4]{};
};

/**
 * @brief 각 성분에 스칼라 값을 곱합니다.
 * @param[in] Value 각 성분에 곱할 스칼라 값입니다.
 * @param[in] Matrix 적용할 변환 행렬입니다.
 * @return 연산을 적용한 새 값입니다.
 */
FMatrix operator*(float Value, const FMatrix& Matrix);
