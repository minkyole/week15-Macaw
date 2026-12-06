/**
 * @file UStaticMesh.h
 * @brief CPU 메시 데이터와 Direct3D 정점·인덱스 버퍼 관리에 대한 선언입니다.
 * @ingroup Asset
 */

#pragma once

#include "Core/Types.h"
#include "Core/FRevision.h"
#include "CoreUObject/UObject.h"
#include "Asset/FMeshData.h"
#include "Asset/FMeshFoliageDensity.h"
#include "Asset/FMeshSimplifier.h"
#include "RenderCore/TIndexBuffer.h"
#include "RenderCore/TShaderVertexBuffer.h"
#include "RenderCore/TVertexBuffer.h"
#include "PhysicsRuntime/FKAggregateGeom.h"
#include "PhysicsRuntime/FKConvexElem.h"

#include <d3d11.h>
#include <filesystem>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include "UStaticMesh.generated.h"

namespace PhysicsRuntime {
    class UBodySetup;
}

namespace Asset {

    enum class EMeshLodGroup {
        Auto,
        Architecture,
        SmallProp,
        LargeProp,
        Decoration,
        Foliage,
        Vista,
        Character,
        NoReduction
    };

    struct FMeshLodPreset {
        Asset::EMeshLodGroup mGroup{};
        const char* mName{};
        const char* mLabel{};
        Uint32 mMaxLevels{};
        Uint32 mTargetTriangles{};
        float mTriangleRatio{};
        float mPixelError{};
    };

    struct FStaticMeshLodSection {
        Index_t mMaterialIndex{};
        Uint32 mFirstIndex{};
        Uint32 mIndexCount{};
    };

    std::span<const Asset::FMeshLodPreset> GetMeshLodPresets();
    const Asset::FMeshLodPreset& GetMeshLodPreset(Asset::EMeshLodGroup Group);
    std::optional<Asset::EMeshLodGroup> FindMeshLodGroup(std::string_view Name);

    /**
     * @brief CPU 메시 데이터와 Direct3D 정점·인덱스 버퍼 관리를 담당합니다.
     * @details 물리 바디의 충돌 형상(바디 셋업)도 함께 보관합니다. 임포트할 때 만든 볼록 외곽이 있으면 그것을, 없으면 메시 경계를 감싸는 상자를 사용합니다.
     */
    UCLASS()
    class UStaticMesh final : public CoreUObject::UObject {
        GENERATED_BODY()

    private:
        /**
         * @brief 원소 타입 T를 담는 불변 정점 버퍼입니다.
         */
        template <typename T>
        using TMeshVertexBuffer = RenderCore::TVertexBuffer<T, RenderCore::EBufferUpdate::Immutable>;

        /**
         * @brief 컴퓨트 셰이더도 읽을 수 있는 불변 정점 버퍼입니다.
         */
        template <typename T>
        using TMeshShaderVertexBuffer = RenderCore::TShaderVertexBuffer<T, RenderCore::EBufferUpdate::Immutable>;

        friend class FAssetManager;

    public:
        /**
         * @brief UStaticMesh의 초기 상태를 구성합니다.
         */
        UStaticMesh();

        /**
         * @brief 전달받은 설정과 의존성으로 UStaticMesh의 초기 상태를 구성합니다.
         * @param[in] MeshPath 읽을 메시 파일의 경로입니다.
         */
        explicit UStaticMesh(const std::filesystem::path& MeshPath);

        /**
         * @brief 객체의 수명을 끝내고 소유한 자원을 정리합니다.
         */
        ~UStaticMesh() override;

    public:
        /**
         * @brief 외부 메시 파일을 가져와 정점 속성과 인덱스 및 경계를 구성합니다.
         * @param[in] MeshPath 읽을 메시 파일의 경로입니다.
         * @return 요청한 처리를 완료하면 true, 실패하면 false입니다.
         */
        bool LoadFromFile(const std::filesystem::path& MeshPath);

        /**
         * @brief 메시 파일을 읽고 지정된 에셋 관리자로 재질과 텍스처를 해석합니다.
         * @param[in] MeshPath 읽을 메시 파일의 경로입니다.
         * @param[out] Error 실패 원인을 받을 문자열입니다.
         * @return 메시 데이터와 필요한 참조를 구성하면 true이며 실패하면 Error에 원인을 기록합니다.
         */
        bool LoadFromFile(const std::filesystem::path& MeshPath, Core::FString& Error);

        /**
         * @brief CPU 메시 데이터의 유효성과 경계를 검사하여 교체하고 GPU 버퍼를 해제합니다.
         * @param[in] MeshData 검증 후 소유할 새 CPU 메시 데이터입니다.
         * @return 요청한 처리를 완료하면 true, 실패하면 false입니다.
         * @note 이전 메시의 볼록 충돌 형상은 지우고 바디 셋업을 새 경계 상자로 다시 만듭니다.
         *       이미 만든 물리 바디는 컴포넌트가 물리 상태를 다시 만들 때 반영됩니다.
         */
        bool SetMeshData(Asset::FMeshData MeshData);
        static Uint64 GetGeometryRevision();

        /**
         * @brief 이 메시로 물리 바디를 만들 때 사용할 충돌 형상을 반환합니다.
         * @return 메시가 소유한 바디 셋업의 비소유 주소이며, 메시 데이터가 없으면 nullptr입니다.
         */
        const PhysicsRuntime::UBodySetup* GetBodySetup() const;

        /**
         * @brief 임포트할 때 만든 볼록 충돌 형상 목록을 반환합니다.
         * @return 객체가 보유한 데이터의 참조이며, 비어 있으면 바디 셋업은 경계 상자를 사용합니다.
         */
        const Core::TArray<PhysicsRuntime::FKConvexElem>& GetConvexElems() const;

        /**
         * @brief 볼록 충돌 형상 목록을 바꾸고 바디 셋업을 다시 만듭니다.
         * @param[in] ConvexElems 메시 로컬 공간의 볼록 충돌 형상 목록이며, 비우면 경계 상자로 되돌립니다.
         * @return 모든 형상이 유효하여 적용했으면 true입니다.
         */
        bool SetConvexElems(Core::TArray<PhysicsRuntime::FKConvexElem> ConvexElems);

        /**
         * @brief 사용자가 편집한 단순 충돌 형상(구, 상자, 캡슐)을 반환합니다.
         * @return 객체가 보유한 데이터의 참조이며, 비어 있으면 바디 셋업은 볼록 형상이나 경계 상자를 사용합니다.
         */
        const PhysicsRuntime::FKAggregateGeom& GetSimpleShapes() const;

        /**
         * @brief 단순 충돌 형상을 바꾸고 바디 셋업을 다시 만듭니다.
         * @param[in] Shapes 메시 로컬 공간의 구, 상자, 캡슐 목록입니다. 볼록 형상은 무시합니다. 비우면 볼록 형상이나 경계 상자로 되돌립니다.
         * @return 모든 형상의 값이 유한하고 크기가 0보다 커서 적용했으면 true입니다.
         * @note 단순 형상이 하나라도 있으면 임포트한 볼록 형상 대신 이 형상만 충돌에 씁니다.
         */
        bool SetSimpleShapes(PhysicsRuntime::FKAggregateGeom Shapes);

        /**
         * @brief 메시의 CPU 정점 속성·인덱스 데이터 참조를 반환합니다.
         * @return 객체가 보유한 데이터의 참조이며 소유 객체의 수명 동안 유효합니다.
         */
        const Asset::FMeshData& GetMeshData() const;

        /**
         * @brief 메시의 로컬 공간 경계 상자를 반환합니다.
         * @return 객체가 보유한 데이터의 참조이며 소유 객체의 수명 동안 유효합니다.
         */
        const FBox& GetBounds() const;

        /**
         * @brief 메시의 정점 개수를 반환합니다.
         * @return 메시의 정점 개수를 나타내는 정수 값입니다.
         */
        Uint32 GetVertexCount() const;

        /**
         * @brief 메시의 인덱스 개수를 반환합니다.
         * @return 메시의 인덱스 개수를 나타내는 정수 값입니다.
         */
        Uint32 GetIndexCount() const;

        /**
         * @brief GPU 정점 버퍼의 정점 수를 반환합니다.
         * @details 모든 속성이 같은 정점을 합쳐서 만들므로 CPU 정점 수(GetVertexCount)보다 작을 수 있습니다. CreateResources 이후에 유효합니다.
         * @return GPU 정점 수입니다.
         */
        Uint32 GetGpuVertexCount() const;

        /**
         * @brief GPU 정점마다 그 정점을 만든 CPU 정점 번호를 반환합니다.
         * @details 메시 밖에서 정점별 GPU 데이터(스킨 가중치, 천 매핑)를 만들 때 같은 순서로 모으는 데 씁니다. CreateResources 이후에 유효합니다.
         * @return 길이가 GetGpuVertexCount()인 CPU 정점 번호 배열입니다.
         */
        std::span<const Uint32> GetGpuVertexSources() const;

        /**
         * @brief 정점을 합칠 때 함께 비교할 정점별 추가 속성을 지정합니다.
         * @details 스켈레탈 메시는 위치·법선·UV가 같아도 본 가중치가 다르면 합치면 안 되므로 가중치 바이트를 넘깁니다.
         *          값이 바뀌면 GPU 자원을 해제해 다음 CreateResources에서 다시 만듭니다.
         * @param[in] Attributes 정점 수 × Stride 바이트의 추가 속성입니다.
         * @param[in] Stride 정점 하나의 추가 속성 바이트 수입니다.
         * @return 값이 바뀌어 GPU 자원을 해제했으면 true입니다.
         */
        bool SetVertexWeldAttributes(Core::TArray<std::byte> Attributes, Uint32 Stride);

        /**
         * @brief 정점을 합칠 때 비교할 추가 속성이 지정되어 있는지 반환합니다.
         * @return SetMeshData 이후 SetVertexWeldAttributes를 호출했으면 true입니다.
         */
        bool HasVertexWeldAttributes() const;

        /**
         * @brief GPU 인덱스 버퍼에 들어 있는 LOD 수를 반환합니다.
         * @details LOD 0은 원본이고, 1부터는 같은 정점 버퍼를 쓰며 삼각형을 대략 절반씩 줄인 인덱스 구간입니다. CreateResources 이후에 유효합니다.
         * @return 1 이상의 LOD 수입니다.
         */
        Uint32 GetLodCount() const;

        Uint32 GetLodTriangleCount(Index_t Lod) const;
        Asset::EMeshLodGroup GetLodGroup() const;
        Core::FRevision GetLodGroupRevision() const;
        static Core::FRevision GetLatestLodGroupRevision();
        std::optional<Asset::EMeshLodGroup> GetLodGroupOverride() const;
        void ConfigureLodGroup(Asset::EMeshLodGroup DefaultGroup, std::optional<Asset::EMeshLodGroup> Override);
        void SetLodGroupOverride(std::optional<Asset::EMeshLodGroup> Override);

        const Asset::FMeshFoliageDensity& GetFoliageDensity() const;
        void SetFoliageDensity(const Asset::FMeshFoliageDensity& Density);

        /**
         * @brief LOD가 원래 표면에서 가장 멀리 벗어난 거리를 반환합니다.
         * @details 렌더러는 이 거리가 화면에서 몇 픽셀인지로 LOD를 고릅니다(언리얼 StaticMesh.cpp:3064의 MaxDeviation과 같은 역할).
         * @param[in] Lod LOD 번호입니다.
         * @return 메시 로컬 단위 거리이며 LOD 0은 0입니다.
         */
        float GetLodError(Index_t Lod) const;

        /**
         * @brief LOD에서 서브메시가 그릴 인덱스 구간을 반환합니다.
         * @param[in] Lod LOD 번호입니다.
         * @param[in] SubMeshIndex 서브메시 번호입니다.
         * @return 시작 인덱스와 인덱스 수입니다.
         */
        Core::TStaticArray<Uint32, 2> GetLodSubMeshRange(Index_t Lod, Index_t SubMeshIndex) const;
        std::span<const Asset::FStaticMeshLodSection> GetLodSections(Index_t Lod) const;
        Core::FRevision GetLodLayoutRevision() const;

        /**
         * @brief 단순화로 LOD를 만들지 정합니다. 지형처럼 자체 LOD가 있는 메시는 끕니다.
         * @param[in] Enabled LOD를 만들면 true입니다.
         */
        void SetGeneratedLodsEnabled(bool Enabled);

        /**
         * @brief 단순화할 때 서로 합쳐도 되는지 비교할 CPU 정점별 본 영향을 지정합니다.
         * @param[in] Influences CPU 정점 수만큼의 본 영향이며, 비우면 위치만 봅니다.
         */
        void SetLodInfluences(Core::TArray<Asset::FVertexInfluence> Influences);

        /**
         * @brief 메시에 포함된 UV 채널 수를 반환합니다.
         * @return 메시에 포함된 UV 채널 수를 나타내는 정수 값입니다.
         */
        Uint32 GetUVChannelCount() const;

        /**
         * @brief CPU 메시의 정점·인덱스·속성 배열이 렌더링 조건을 만족하는지 검사합니다.
         * @return 검사 조건을 만족하면 true, 그렇지 않으면 false입니다.
         */
        bool IsValid() const;

        /**
         * @brief 현재 CPU 데이터를 사용하여 Direct3D 리소스를 생성합니다.
         * @param[in] Device GPU 리소스를 생성할 Direct3D 장치의 비소유 주소입니다.
         * @return 요청한 처리를 완료하면 true, 실패하면 false입니다.
         */
        bool CreateResources(ID3D11Device* Device);

        /**
         * @brief 소유한 GPU 리소스와 뷰를 해제하고 메모리 집계를 초기화합니다.
         */
        void ReleaseResources();

        /**
         * @brief 사용할 수 있는 GPU 리소스를 보유하는지 검사합니다.
         * @return 검사 조건을 만족하면 true, 그렇지 않으면 false입니다.
         */
        bool HasResources() const;

        /**
         * @brief 위치·법선·UV·색상 버퍼를 입력 슬롯 0~3에, 인덱스 버퍼를 함께 연결합니다.
         * @param[in] Context 바인딩할 장치 컨텍스트입니다.
         */
        void Bind(ID3D11DeviceContext* Context) const;

        /**
         * @brief 위치 버퍼만 입력 슬롯 0에, 인덱스 버퍼를 함께 연결합니다.
         * @param[in] Context 바인딩할 장치 컨텍스트입니다.
         */
        void BindPositions(ID3D11DeviceContext* Context) const;

        /**
         * @brief 현재 보유한 GPU 리소스의 추정 바이트 수를 반환합니다.
         * @return 현재 보유한 GPU 리소스의 추정 바이트 수를 나타내는 정수 값입니다.
         */
        std::size_t GetResourceBytes() const;

        /**
         * @brief 위치 버퍼(정점당 float3)를 컴퓨트 셰이더가 읽는 raw 뷰를 반환합니다.
         * @return 버퍼가 없으면 nullptr입니다.
         */
        ID3D11ShaderResourceView* GetPositionShaderResourceView() const;

        /**
         * @brief 법선·탄젠트 버퍼(정점당 float3 + float4)를 컴퓨트 셰이더가 읽는 raw 뷰를 반환합니다.
         * @return 버퍼가 없으면 nullptr입니다.
         */
        ID3D11ShaderResourceView* GetTangentShaderResourceView() const;

        /**
         * @brief UV·색상 버퍼를 입력 슬롯 2~3에, 인덱스 버퍼를 함께 연결합니다.
         * @details 위치·법선 슬롯을 스킨 캐시 출력으로 채울 때 사용합니다.
         * @param[in] Context 바인딩할 장치 컨텍스트입니다.
         */
        void BindAttributes(ID3D11DeviceContext* Context) const;

    private:
        void ApplyMeshData(Asset::FMeshData&& MeshData);

        /**
         * @brief 볼록 충돌 형상이 있으면 그것으로, 없으면 메시 경계 상자로 바디 셋업을 다시 만듭니다.
         */
        void RebuildBodySetup();

    private:
        /**
         * @brief 메시의 CPU 정점 속성·인덱스·경계 데이터입니다.
         */
        Asset::FMeshData mMeshData{};

        /**
         * @brief 임포트할 때 메시 형태로 만든 볼록 충돌 형상 목록이며, 메시 에셋 파일에 함께 저장합니다.
         */
        Core::TArray<PhysicsRuntime::FKConvexElem> mConvexElems{};

        /**
         * @brief 에디터에서 편집한 단순 충돌 형상이며 메시 에셋 파일에 함께 저장합니다. 볼록 형상 목록은 쓰지 않습니다.
         */
        PhysicsRuntime::FKAggregateGeom mSimpleShapes{};

        /**
         * @brief 물리 바디를 만들 때 쓰는 충돌 형상이며, 메시 데이터나 볼록 형상을 바꿀 때마다 다시 만듭니다.
         * @note 저장한 볼록 형상이나 메시 경계에서 만들 수 있으므로 바디 셋업 자체는 저장하지 않습니다.
         */
        std::unique_ptr<PhysicsRuntime::UBodySetup> mBodySetup{};

        /**
         * @brief 정점 위치를 보관하는 소유 GPU 버퍼입니다.
         */
        TMeshShaderVertexBuffer<Core::TStaticArray<float, 3>> mPositionBuffer{};

        /**
         * @brief 정점 법선과 탄젠트를 보관하는 소유 GPU 버퍼입니다.
         */
        TMeshShaderVertexBuffer<Core::TStaticArray<float, 7>> mTangentBuffer{};

        /**
         * @brief 정점별 UV 채널을 보관하는 소유 GPU 버퍼이며 정점 하나가 채널 수만큼의 원소를 차지합니다.
         */
        TMeshVertexBuffer<Core::TStaticArray<float, 2>> mUVBuffer{};

        /**
         * @brief 정점 색상을 보관하는 소유 GPU 버퍼입니다.
         */
        TMeshVertexBuffer<Core::TStaticArray<float, 4>> mColorBuffer{};

        /**
         * @brief 삼각형 인덱스를 보관하는 소유 GPU 버퍼입니다.
         */
        RenderCore::TIndexBuffer<Uint32> mIndexBuffer{};

        /**
         * @brief 한 LOD의 오차와 서브메시별 인덱스 구간입니다.
         */
        struct FMeshLod {
            float mError{}; ///< 원래 표면에서 벗어난 최대 거리이며 메시 로컬 단위입니다.

            Core::TArray<Asset::FStaticMeshLodSection> mSections{}; ///< 서브메시 순서의 시작 인덱스와 인덱스 수입니다.
        };

        /**
         * @brief 원본(LOD 0) 인덱스 뒤에 단순화한 LOD 인덱스를 이어 붙입니다.
         * @param[in] Positions 합친 GPU 정점 위치입니다.
         * @param[in] Sources GPU 정점마다 그 정점을 만든 CPU 정점 번호입니다.
         * @param[in,out] Indices 합친 GPU 정점 번호의 원본 인덱스이며 LOD 인덱스가 뒤에 추가됩니다.
         * @return LOD 0을 포함한 LOD 목록입니다.
         */
        Core::TArray<FMeshLod> BuildLods(std::span<const Core::TStaticArray<float, 3>> Positions, std::span<const Uint32> Sources, Core::TArray<Uint32>& Indices) const;

        /**
         * @brief GPU 정점마다 그 정점을 만든 CPU 정점 번호입니다.
         */
        Core::TArray<Uint32> mGpuVertexSources{};

        /**
         * @brief GPU 인덱스 버퍼에 들어 있는 LOD이며 0번이 원본입니다.
         */
        Core::TArray<FMeshLod> mLods{};
        Core::FRevision mLodLayoutRevision{};

        /**
         * @brief 단순화할 때 비교할 CPU 정점별 본 영향입니다.
         */
        Core::TArray<Asset::FVertexInfluence> mLodInfluences{};

        /**
         * @brief 단순화로 LOD를 만들지 여부입니다.
         */
        bool mGeneratedLodsEnabled{true};
        Asset::EMeshLodGroup mDefaultLodGroup{Asset::EMeshLodGroup::Auto};
        std::optional<Asset::EMeshLodGroup> mLodGroupOverride{};
        Asset::FMeshFoliageDensity mFoliageDensity{};
        Core::FRevision mLodGroupRevision{};

        /**
         * @brief 정점을 합칠 때 함께 비교할 정점별 추가 속성 바이트입니다.
         */
        Core::TArray<std::byte> mWeldAttributes{};

        /**
         * @brief mWeldAttributes에서 정점 하나가 차지하는 바이트 수입니다.
         */
        Uint32 mWeldAttributeStride{};
    };

}
