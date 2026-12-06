/**
 * @file UStaticMesh.cpp
 * @brief CPU 메시 데이터와 Direct3D 정점·인덱스 버퍼 관리에 대한 구현입니다.
 * @ingroup Asset
 */

#include "Core/Types.h"
#include "Core/Literals/UnitLiterals.h"
#include "Asset/UStaticMesh.h"
#include "Core/FilePath.h"
#include "Asset/Import/IMeshImporter.h"
#include "Asset/Import/FMeshImportResult.h"
#include "PhysicsRuntime/UBodySetup.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Core/Stats.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

using namespace Core::Literals;

namespace Asset {

    namespace {
        std::atomic<Uint64> GStaticMeshGeometryRevision{};
    }

    /**
     * @brief 메시 충돌 형상을 만드는 고정 설정입니다.
     */
    namespace {
        /**
         * @brief 평면처럼 두께가 없는 메시의 충돌 상자가 가질 최소 절반 두께입니다.
         * @note 두께가 0인 상자는 PhysX 형상으로 만들 수 없으므로 얇은 상자로 근사합니다.
         */
        constexpr float MinimumBoxHalfExtent{(0.01_m).GetBase()};

        Core::FRevision LatestLodGroupRevision{};

        constexpr Asset::FMeshLodPreset MeshLodPresets[]{
            {Asset::EMeshLodGroup::Auto, "Auto", "Auto", 4, 0, 0.50f, 1.0f},
            {Asset::EMeshLodGroup::Architecture, "Architecture", "Architecture", 4, 384, 0.55f, 1.25f},
            {Asset::EMeshLodGroup::SmallProp, "SmallProp", "Small Prop", 3, 192, 0.50f, 1.5f},
            {Asset::EMeshLodGroup::LargeProp, "LargeProp", "Large Prop", 4, 384, 0.50f, 1.5f},
            {Asset::EMeshLodGroup::Decoration, "Decoration", "Decoration", 3, 128, 0.45f, 2.0f},
            {Asset::EMeshLodGroup::Foliage, "Foliage", "Foliage", 4, 96, 0.50f, 2.5f},
            {Asset::EMeshLodGroup::Vista, "Vista", "Vista", 6, 4500, 0.50f, 3.0f},
            {Asset::EMeshLodGroup::Character, "Character", "Character", 4, 1500, 0.60f, 1.25f},
            {Asset::EMeshLodGroup::NoReduction, "NoReduction", "LOD 0 Only", 1, 0, 1.0f, 1.0f}
        };
    }

    std::span<const Asset::FMeshLodPreset> GetMeshLodPresets() {
        return MeshLodPresets;
    }

    const Asset::FMeshLodPreset& GetMeshLodPreset(Asset::EMeshLodGroup Group) {
        return MeshLodPresets[static_cast<Index_t>(Group)];
    }

    std::optional<Asset::EMeshLodGroup> FindMeshLodGroup(std::string_view Name) {
        const auto Found{std::ranges::find_if(MeshLodPresets, [Name](const Asset::FMeshLodPreset& Preset) {
            return Name == Preset.mName;
        })};

        return Found == std::end(MeshLodPresets) ? std::nullopt : std::optional<Asset::EMeshLodGroup>{Found->mGroup};
    }

    /**
     * @brief UStaticMesh의 초기 상태를 구성합니다.
     */
    Asset::UStaticMesh::UStaticMesh() = default;

    /**
     * @brief 전달받은 설정과 의존성으로 UStaticMesh의 초기 상태를 구성합니다.
     */
    Asset::UStaticMesh::UStaticMesh(const std::filesystem::path& MeshPath) {
        LoadFromFile(MeshPath);
    }

    /**
     * @brief 객체의 수명을 끝내고 소유한 자원을 정리합니다.
     */
    Asset::UStaticMesh::~UStaticMesh() = default;

    /**
     * @brief 외부 메시 파일을 가져와 정점 속성과 인덱스 및 경계를 구성합니다.
     */
    bool Asset::UStaticMesh::LoadFromFile(const std::filesystem::path& MeshPath) {
        Core::FString Error{};

        return LoadFromFile(MeshPath, Error);
    }

    /**
     * @brief 메시 파일을 읽고 지정된 에셋 관리자로 재질과 텍스처를 해석합니다.
     */
    bool Asset::UStaticMesh::LoadFromFile(const std::filesystem::path& MeshPath, Core::FString& Error) {
        Asset::FMeshImportResult Imported{};

        {
            auto Importer{Asset::IMeshImporter::CreateForSource(MeshPath, Asset::FAssetImportOption{})};

            if (!Importer->Import(Imported, Error)) {
                return false;
            }
        }

        // 기본 옵션은 메시를 병합하므로 결과 메시는 항상 하나입니다.
        if (!SetMeshData(std::move(Imported.GetMeshes().front().GetMeshData()))) {
            Error = "The source contains invalid vertex attributes or mesh sections";

            return false;
        }

        return true;
    }

    /**
     * @brief CPU 메시 데이터의 유효성과 경계를 검사하여 교체하고 GPU 버퍼를 해제합니다.
     */
    bool Asset::UStaticMesh::SetMeshData(Asset::FMeshData MeshData) {
        // 파일 임포트 외에 에셋 로드와 직접 생성한 메시에도 동일한 데이터 규칙을 적용합니다.
        if (!Asset::IMeshImporter::ValidateMeshData(MeshData)) {
            return false;
        }

        ApplyMeshData(std::move(MeshData));
        return true;
    }

    void Asset::UStaticMesh::ApplyMeshData(Asset::FMeshData&& MeshData) {
        if (!std::as_const(mMeshData).GetIndices().empty()) {
            GStaticMeshGeometryRevision.fetch_add(1, std::memory_order_relaxed);
        }

        mMeshData = std::move(MeshData);
        mConvexElems.clear();
        mSimpleShapes = PhysicsRuntime::FKAggregateGeom{};
        mWeldAttributes.clear();
        mWeldAttributeStride = 0;
        mLodInfluences.clear();

        ReleaseResources();
        RebuildBodySetup();
    }

    Uint64 Asset::UStaticMesh::GetGeometryRevision() {
        return GStaticMeshGeometryRevision.load(std::memory_order_relaxed);
    }

    /**
     * @brief 이 메시로 물리 바디를 만들 때 사용할 충돌 형상을 반환합니다.
     */
    const PhysicsRuntime::UBodySetup* Asset::UStaticMesh::GetBodySetup() const {
        return mBodySetup.get();
    }

    /**
     * @brief 임포트할 때 만든 볼록 충돌 형상 목록을 반환합니다.
     */
    const Core::TArray<PhysicsRuntime::FKConvexElem>& Asset::UStaticMesh::GetConvexElems() const {
        return mConvexElems;
    }

    /**
     * @brief 볼록 충돌 형상 목록을 바꾸고 바디 셋업을 다시 만듭니다.
     */
    bool Asset::UStaticMesh::SetConvexElems(Core::TArray<PhysicsRuntime::FKConvexElem> ConvexElems) {
        if (!std::all_of(ConvexElems.begin(), ConvexElems.end(), [](const PhysicsRuntime::FKConvexElem& Element) {
            return Element.IsValid();
        })) {
            return false;
        }

        mConvexElems = std::move(ConvexElems);

        RebuildBodySetup();

        return true;
    }

    /**
     * @brief 사용자가 편집한 단순 충돌 형상을 반환합니다.
     */
    const PhysicsRuntime::FKAggregateGeom& Asset::UStaticMesh::GetSimpleShapes() const {
        return mSimpleShapes;
    }

    /**
     * @brief 단순 충돌 형상을 바꾸고 바디 셋업을 다시 만듭니다.
     */
    bool Asset::UStaticMesh::SetSimpleShapes(PhysicsRuntime::FKAggregateGeom Shapes) {
        Shapes.mConvexElems.clear();

        // 값이 NaN이거나 크기가 0 이하이면 PhysX 형상을 만들 수 없으므로 거부한다.
        const bool Valid{std::all_of(Shapes.mSphereElems.begin(), Shapes.mSphereElems.end(), [](const PhysicsRuntime::FKSphereElem& Elem) {
                             return Elem.mCenter.IsFinite() && Elem.mRadius.IsFinite() && Elem.mRadius > Core::FLength{};
                         }) &&
                         std::all_of(Shapes.mBoxElems.begin(), Shapes.mBoxElems.end(), [](const PhysicsRuntime::FKBoxElem& Elem) {
                             return Elem.mCenter.IsFinite() && Elem.mRotation.IsFinite() && Elem.mHalfExtent.IsFinite() && Elem.mHalfExtent.x > 0.0f && Elem.mHalfExtent.y > 0.0f && Elem.mHalfExtent.z > 0.0f;
                         }) &&
                         std::all_of(Shapes.mSphylElems.begin(), Shapes.mSphylElems.end(), [](const PhysicsRuntime::FKSphylElem& Elem) {
                             return Elem.mCenter.IsFinite() && Elem.mRotation.IsFinite() && Elem.mRadius.IsFinite() && Elem.mRadius > Core::FLength{} && Elem.mLength.IsFinite() && Elem.mLength >= Core::FLength{};
                         })};

        if (!Valid) {
            return false;
        }

        mSimpleShapes = std::move(Shapes);

        RebuildBodySetup();

        return true;
    }

    /**
     * @brief 단순 형상이 있으면 그것으로, 없으면 볼록 형상, 그것도 없으면 메시 경계 상자로 바디 셋업을 다시 만듭니다.
     */
    void Asset::UStaticMesh::RebuildBodySetup() {
        if (!IsValid()) {
            mBodySetup.reset();

            return;
        }

        if (mBodySetup == nullptr) {
            mBodySetup = CoreUObject::NewObject<PhysicsRuntime::UBodySetup>();
            mBodySetup->SetName("BodySetup");
            mBodySetup->SetOuter(this);
        }

        PhysicsRuntime::FKAggregateGeom& Geometry{mBodySetup->GetAggGeom()};
        Geometry = PhysicsRuntime::FKAggregateGeom{};

        if (!mSimpleShapes.IsEmpty()) {
            Geometry.mSphereElems = mSimpleShapes.mSphereElems;
            Geometry.mBoxElems = mSimpleShapes.mBoxElems;
            Geometry.mSphylElems = mSimpleShapes.mSphylElems;

            return;
        }

        if (!mConvexElems.empty()) {
            Geometry.mConvexElems = mConvexElems;

            return;
        }

        // 볼록 형상이 없으면 메시 경계를 감싸는 상자 하나를 단순 충돌 형상으로 사용합니다.

        const FBox& Bounds{GetBounds()};
        const FVector HalfExtent{(Bounds.mMaximum - Bounds.mMinimum) * 0.5f};
        PhysicsRuntime::FKBoxElem& Box{Geometry.mBoxElems.emplace_back()};
        Box.mCenter = (Bounds.mMinimum + Bounds.mMaximum) * 0.5f;
        Box.mHalfExtent = FVector{std::max(HalfExtent.x, MinimumBoxHalfExtent), std::max(HalfExtent.y, MinimumBoxHalfExtent), std::max(HalfExtent.z, MinimumBoxHalfExtent)};
    }

    /**
     * @brief 메시의 CPU 정점 속성·인덱스 데이터 참조를 반환합니다.
     */
    const Asset::FMeshData& Asset::UStaticMesh::GetMeshData() const {
        return mMeshData;
    }

    /**
     * @brief 메시의 로컬 공간 경계 상자를 반환합니다.
     */
    const FBox& Asset::UStaticMesh::GetBounds() const {
        return mMeshData.GetBounds();
    }

    /**
     * @brief 메시의 정점 개수를 반환합니다.
     */
    Uint32 Asset::UStaticMesh::GetVertexCount() const {
        return static_cast<Uint32>(mMeshData.GetPositions().size());
    }

    /**
     * @brief 메시의 인덱스 개수를 반환합니다.
     */
    Uint32 Asset::UStaticMesh::GetIndexCount() const {
        return static_cast<Uint32>(mMeshData.GetIndices().size());
    }

    /**
     * @brief GPU 정점 버퍼의 정점 수를 반환합니다.
     */
    Uint32 Asset::UStaticMesh::GetGpuVertexCount() const {
        return static_cast<Uint32>(mGpuVertexSources.size());
    }

    /**
     * @brief GPU 정점마다 그 정점을 만든 CPU 정점 번호를 반환합니다.
     */
    std::span<const Uint32> Asset::UStaticMesh::GetGpuVertexSources() const {
        return mGpuVertexSources;
    }

    /**
     * @brief 정점을 합칠 때 함께 비교할 정점별 추가 속성을 지정합니다.
     */
    bool Asset::UStaticMesh::SetVertexWeldAttributes(Core::TArray<std::byte> Attributes, Uint32 Stride) {
        if (Stride == mWeldAttributeStride && Attributes == mWeldAttributes) {
            return false;
        }

        mWeldAttributes = std::move(Attributes);
        mWeldAttributeStride = Stride;
        ReleaseResources();

        return true;
    }

    /**
     * @brief 정점을 합칠 때 비교할 추가 속성이 지정되어 있는지 반환합니다.
     */
    bool Asset::UStaticMesh::HasVertexWeldAttributes() const {
        return mWeldAttributeStride > 0;
    }

    /**
     * @brief GPU 인덱스 버퍼에 들어 있는 LOD 수를 반환합니다.
     */
    Uint32 Asset::UStaticMesh::GetLodCount() const {
        return static_cast<Uint32>(std::max<std::size_t>(1, mLods.size()));
    }

    Uint32 Asset::UStaticMesh::GetLodTriangleCount(Index_t Lod) const {
        if (Lod >= mLods.size()) {
            return GetIndexCount() / 3;
        }

        Uint32 IndexCount{};
        for (const Asset::FStaticMeshLodSection& Section : mLods[Lod].mSections) {
            IndexCount += Section.mIndexCount;
        }

        return IndexCount / 3;
    }

    Asset::EMeshLodGroup Asset::UStaticMesh::GetLodGroup() const {
        return mLodGroupOverride.value_or(mDefaultLodGroup);
    }

    Core::FRevision Asset::UStaticMesh::GetLodGroupRevision() const {
        return mLodGroupRevision;
    }

    Core::FRevision Asset::UStaticMesh::GetLatestLodGroupRevision() {
        return LatestLodGroupRevision;
    }

    std::optional<Asset::EMeshLodGroup> Asset::UStaticMesh::GetLodGroupOverride() const {
        return mLodGroupOverride;
    }

    void Asset::UStaticMesh::ConfigureLodGroup(Asset::EMeshLodGroup DefaultGroup, std::optional<Asset::EMeshLodGroup> Override) {
        const Asset::EMeshLodGroup Previous{GetLodGroup()};
        mDefaultLodGroup = DefaultGroup;
        mLodGroupOverride = Override;

        if (GetLodGroup() != Previous) {
            ReleaseResources();
        }
    }

    void Asset::UStaticMesh::SetLodGroupOverride(std::optional<Asset::EMeshLodGroup> Override) {
        const Asset::EMeshLodGroup Previous{GetLodGroup()};
        ConfigureLodGroup(mDefaultLodGroup, Override);

        if (GetLodGroup() != Previous) {
            mLodGroupRevision = Core::FRevision::Next();
            LatestLodGroupRevision = mLodGroupRevision;
        }
    }

    const Asset::FMeshFoliageDensity& Asset::UStaticMesh::GetFoliageDensity() const {
        return mFoliageDensity;
    }

    void Asset::UStaticMesh::SetFoliageDensity(const Asset::FMeshFoliageDensity& Density) {
        mFoliageDensity = Density;
    }

    /**
     * @brief LOD가 원래 표면에서 가장 멀리 벗어난 거리를 반환합니다.
     */
    float Asset::UStaticMesh::GetLodError(Index_t Lod) const {
        return Lod < mLods.size() ? mLods[Lod].mError : 0.0f;
    }

    /**
     * @brief LOD에서 서브메시가 그릴 인덱스 구간을 반환합니다.
     */
    Core::TStaticArray<Uint32, 2> Asset::UStaticMesh::GetLodSubMeshRange(Index_t Lod, Index_t SubMeshIndex) const {
        const std::span<const Asset::FStaticMeshLodSection> Sections{GetLodSections(Lod)};
        if (SubMeshIndex < Sections.size()) {
            const Asset::FStaticMeshLodSection& Section{Sections[SubMeshIndex]};
            return {Section.mFirstIndex, Section.mIndexCount};
        }

        const Asset::FSubMesh& SubMesh{mMeshData.GetSubMeshes()[SubMeshIndex]};

        return {static_cast<Uint32>(SubMesh.GetFirstIndex()), SubMesh.GetIndexCount()};
    }

    std::span<const Asset::FStaticMeshLodSection> Asset::UStaticMesh::GetLodSections(Index_t Lod) const {
        return Lod < mLods.size() ? std::span<const Asset::FStaticMeshLodSection>{mLods[Lod].mSections} : std::span<const Asset::FStaticMeshLodSection>{};
    }

    Core::FRevision Asset::UStaticMesh::GetLodLayoutRevision() const {
        return mLodLayoutRevision;
    }

    /**
     * @brief 단순화로 LOD를 만들지 정합니다.
     */
    void Asset::UStaticMesh::SetGeneratedLodsEnabled(bool Enabled) {
        if (mGeneratedLodsEnabled != Enabled) {
            mGeneratedLodsEnabled = Enabled;
            ReleaseResources();
        }
    }

    /**
     * @brief 단순화할 때 서로 합쳐도 되는지 비교할 CPU 정점별 본 영향을 지정합니다.
     */
    void Asset::UStaticMesh::SetLodInfluences(Core::TArray<Asset::FVertexInfluence> Influences) {
        mLodInfluences = std::move(Influences);
        mLods.clear();
        ReleaseResources();
    }

    /**
     * @brief 원본(LOD 0) 인덱스 뒤에 단순화한 LOD 인덱스를 이어 붙입니다.
     */
    Core::TArray<Asset::UStaticMesh::FMeshLod> Asset::UStaticMesh::BuildLods(std::span<const Core::TStaticArray<float, 3>> Positions, std::span<const Uint32> Sources, Core::TArray<Uint32>& Indices) const {
        // 이보다 삼각형이 적은 메시는 정점 처리 비용이 작아 LOD를 만들지 않습니다.
        constexpr std::size_t MinLodTriangles{2048};
        // 서브메시가 이보다 작으면 줄이지 않고 그대로 씁니다.
        constexpr std::size_t MinSubMeshTriangles{64};
        const Asset::FMeshLodPreset& Preset{Asset::GetMeshLodPreset(GetLodGroup())};
        // 메시 반지름의 이 비율보다 표면이 더 벗어나는 단순화는 하지 않습니다.
        constexpr float MaxErrorFraction{0.05f};

        static Core::FStat BuildTime{"assets", "Mesh LOD build CPU (total)", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        static double TotalBuildMilliseconds{};
        const auto Start{std::chrono::steady_clock::now()};

        const auto& SubMeshes{mMeshData.GetSubMeshes()};
        Core::TArray<FMeshLod> Lods{};
        Lods.emplace_back();
        Lods.front().mSections.reserve(SubMeshes.size());

        for (const Asset::FSubMesh& SubMesh : SubMeshes) {
            Lods.front().mSections.push_back({SubMesh.GetMaterialIndex(), static_cast<Uint32>(SubMesh.GetFirstIndex()), SubMesh.GetIndexCount()});
        }

        const std::size_t OriginalTriangles{mMeshData.GetIndices().size() / 3};
        if (!mGeneratedLodsEnabled || Preset.mMaxLevels <= 1 || (Preset.mGroup == Asset::EMeshLodGroup::Auto && OriginalTriangles < MinLodTriangles) || OriginalTriangles <= Preset.mTargetTriangles) {
            return Lods;
        }

        // 스켈레탈 메시는 본 영향이 다른 정점끼리 합치지 않도록 GPU 정점 순서로 모읍니다.
        Core::TArray<Asset::FVertexInfluence> Influences{};

        if (mLodInfluences.size() == mMeshData.GetPositions().size()) {
            Influences.resize(Sources.size());

            for (Index_t Index{}; Index < Sources.size(); ++Index) {
                Influences[Index] = mLodInfluences[Sources[Index]];
            }
        }

        const FBox& Bounds{mMeshData.GetBounds()};
        const float MaxError{(Bounds.mMaximum - Bounds.mMinimum).Length() * 0.5f * MaxErrorFraction};

        std::size_t LevelTriangles{OriginalTriangles};
        for (Index_t Level{1}; Level < Preset.mMaxLevels && LevelTriangles > Preset.mTargetTriangles; ++Level) {
            const FMeshLod& Previous{Lods.back()};
            const std::size_t LevelStart{Indices.size()};
            const std::size_t TargetTriangles{std::max<std::size_t>(Preset.mTargetTriangles, static_cast<std::size_t>(static_cast<double>(LevelTriangles) * Preset.mTriangleRatio))};
            const double LevelRatio{static_cast<double>(TargetTriangles) / LevelTriangles};
            FMeshLod Lod{};
            float LevelError{};
            std::size_t PreviousIndices{};
            Lod.mSections.reserve(Previous.mSections.size());

            for (const Asset::FStaticMeshLodSection& Section : Previous.mSections) {
                const Core::TArray<Uint32> Source{Indices.begin() + Section.mFirstIndex, Indices.begin() + Section.mFirstIndex + Section.mIndexCount};
                PreviousIndices += Source.size();

                Asset::FMeshSimplifyResult Simplified{};

                if (Source.size() / 3 >= MinSubMeshTriangles) {
                    const std::size_t TargetIndices{Preset.mGroup == Asset::EMeshLodGroup::Auto ? Source.size() / 6 * 3 : static_cast<std::size_t>(static_cast<double>(Source.size() / 3) * LevelRatio) * 3};
                    Simplified = Asset::SimplifyMesh(Positions, Source, Influences, TargetIndices, MaxError);
                } else {
                    Simplified.mIndices = Source;
                }

                Lod.mSections.push_back({Section.mMaterialIndex, static_cast<Uint32>(Indices.size()), static_cast<Uint32>(Simplified.mIndices.size())});
                Indices.insert(Indices.end(), Simplified.mIndices.begin(), Simplified.mIndices.end());
                LevelError = std::max(LevelError, Simplified.mError);
            }

            // 줄어든 양이 작으면(고정 정점이 많은 메시) 이 단계와 이후 단계는 만들지 않습니다.
            const std::size_t LevelIndices{Indices.size() - LevelStart};
            if (LevelIndices > PreviousIndices * 4 / 5) {
                Indices.resize(LevelStart);

                break;
            }

            // 단계마다 직전 LOD를 기준으로 줄이므로 원본 대비 오차는 단계 오차의 합으로 잡습니다.
            Lod.mError = Previous.mError + LevelError;
            Lods.push_back(std::move(Lod));
            LevelTriangles = LevelIndices / 3;
        }

        TotalBuildMilliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - Start).count();
        BuildTime.Set(TotalBuildMilliseconds);

        return Lods;
    }

    /**
     * @brief 메시에 포함된 UV 채널 수를 반환합니다.
     */
    Uint32 Asset::UStaticMesh::GetUVChannelCount() const {
        return static_cast<Uint32>(mMeshData.GetUVChannels().size());
    }

    /**
     * @brief CPU 메시의 정점·인덱스·속성 배열이 렌더링 조건을 만족하는지 검사합니다.
     */
    bool Asset::UStaticMesh::IsValid() const {
        return !mMeshData.GetPositions().empty() && !mMeshData.GetIndices().empty();
    }

    /**
     * @brief 현재 CPU 데이터를 사용하여 Direct3D 리소스를 생성합니다.
     */
    bool Asset::UStaticMesh::CreateResources(ID3D11Device* Device) {
        if (Device == nullptr || !IsValid()) {
            return false;
        }

        if (HasResources() && mPositionBuffer.IsCreatedOn(Device)) {
            return true;
        }

        const auto& MeshData{std::as_const(mMeshData)};
        const std::size_t VertexCount{MeshData.GetPositions().size()};
        const std::size_t ChannelCount{std::max<std::size_t>(2, GetUVChannelCount())};
        Core::TArray<Core::TStaticArray<float, 3>> Positions{};
        Core::TArray<Core::TStaticArray<float, 7>> Tangents{};
        Core::TArray<Core::TStaticArray<float, 2>> UVs{};
        Core::TArray<Core::TStaticArray<float, 4>> Colors{};

        Positions.reserve(VertexCount);
        Tangents.reserve(VertexCount);
        UVs.reserve(VertexCount * ChannelCount);
        Colors.reserve(VertexCount);

        for (Index_t Index{}; Index < VertexCount; ++Index) {
            Positions.push_back(MeshData.GetPositions()[Index].ToArray());

            const FVector Normal{mMeshData.GetNormals().empty() ? FVector{0.0f, 0.0f, 1.0f} : mMeshData.GetNormals()[Index]};
            const FVector Axis{std::abs(Normal.z) < 0.99f ? FVector{0.0f, 0.0f, 1.0f} : FVector{0.0f, 1.0f, 0.0f}};
            const FVector DefaultTangent{Axis.Cross(Normal).Normalized()};
            const FVector4 Tangent{mMeshData.GetTangents().empty() ? FVector4{DefaultTangent, 1.0f} : mMeshData.GetTangents()[Index]};

            Tangents.push_back({Normal.x, Normal.y, Normal.z, Tangent.x, Tangent.y, Tangent.z, Tangent.w});

            const FVector4 Color{mMeshData.GetColors().empty() ? FVector4{1.0f, 1.0f, 1.0f, 1.0f} : mMeshData.GetColors()[Index]};

            Colors.push_back({Color.x, Color.y, Color.z, Color.w});

            for (Index_t Channel{}; Channel < ChannelCount; ++Channel) {
                const FVector2 UV{Channel < GetUVChannelCount() ? mMeshData.GetUVChannels()[Channel][Index] : FVector2{}};

                UVs.push_back({UV.x, UV.y});
            }
        }

        // FBX 임포터는 삼각형 꼭짓점마다 정점을 따로 만들어(FFBXImporter.cpp:256) 정점 셰이더가 삼각형당 세 번 돌고 정점 재사용 캐시가 듣지 않습니다.
        // GPU 버퍼만 모든 속성이 비트 단위로 같은 정점을 합쳐 만들고, CPU 데이터의 정점 번호는 피킹·천·물리가 쓰므로 그대로 둡니다.
        const std::size_t UVStride{sizeof(Core::TStaticArray<float, 2>) * ChannelCount};
        const bool HasWeldAttributes{mWeldAttributeStride > 0 && mWeldAttributes.size() == VertexCount * mWeldAttributeStride};
        const std::size_t KeySize{sizeof(Positions[0]) + sizeof(Tangents[0]) + UVStride + sizeof(Colors[0]) + (HasWeldAttributes ? mWeldAttributeStride : 0)};
        Core::TArray<char> Keys(VertexCount * KeySize);

        for (Index_t Index{}; Index < VertexCount; ++Index) {
            char* Key{Keys.data() + Index * KeySize};
            std::memcpy(Key, Positions[Index].data(), sizeof(Positions[0]));
            Key += sizeof(Positions[0]);
            std::memcpy(Key, Tangents[Index].data(), sizeof(Tangents[0]));
            Key += sizeof(Tangents[0]);
            std::memcpy(Key, UVs[Index * ChannelCount].data(), UVStride);
            Key += UVStride;
            std::memcpy(Key, Colors[Index].data(), sizeof(Colors[0]));
            Key += sizeof(Colors[0]);

            if (HasWeldAttributes) {
                std::memcpy(Key, mWeldAttributes.data() + Index * mWeldAttributeStride, mWeldAttributeStride);
            }
        }

        Core::TArray<Uint32> Sources{};
        Core::TArray<Uint32> Remap(VertexCount);
        std::unordered_map<std::string_view, Uint32> FirstVertex{};
        Sources.reserve(VertexCount);
        FirstVertex.reserve(VertexCount);

        for (Index_t Index{}; Index < VertexCount; ++Index) {
            const std::string_view Key{Keys.data() + Index * KeySize, KeySize};
            const auto [Found, Inserted]{FirstVertex.try_emplace(Key, static_cast<Uint32>(Sources.size()))};

            if (Inserted) {
                Sources.push_back(static_cast<Uint32>(Index));
            }

            Remap[Index] = Found->second;
        }

        // 처음 나온 순서로 번호를 매겨 인접 삼각형이 가까운 정점을 가리키게 합니다.
        if (Sources.size() < VertexCount) {
            Core::TArray<Core::TStaticArray<float, 3>> WeldedPositions(Sources.size());
            Core::TArray<Core::TStaticArray<float, 7>> WeldedTangents(Sources.size());
            Core::TArray<Core::TStaticArray<float, 2>> WeldedUVs(Sources.size() * ChannelCount);
            Core::TArray<Core::TStaticArray<float, 4>> WeldedColors(Sources.size());

            for (Index_t Welded{}; Welded < Sources.size(); ++Welded) {
                const Index_t Source{Sources[Welded]};
                WeldedPositions[Welded] = Positions[Source];
                WeldedTangents[Welded] = Tangents[Source];
                WeldedColors[Welded] = Colors[Source];
                std::copy_n(UVs.begin() + Source * ChannelCount, ChannelCount, WeldedUVs.begin() + Welded * ChannelCount);
            }

            Positions = std::move(WeldedPositions);
            Tangents = std::move(WeldedTangents);
            UVs = std::move(WeldedUVs);
            Colors = std::move(WeldedColors);
        }

        Core::TArray<Uint32> Indices{MeshData.GetIndices()};

        for (Uint32& Index : Indices) {
            Index = Index < VertexCount ? Remap[Index] : Index;
        }

        // 단순화한 LOD 인덱스를 원본 인덱스 뒤에 붙여 한 인덱스 버퍼에 담습니다. 그리기는 시작 인덱스만 바꾸면 됩니다.
        Core::TArray<FMeshLod> Lods{BuildLods(Positions, Sources, Indices)};

        // 다섯 버퍼를 모두 만든 뒤에 교체하여 실패해도 기존 자원을 유지합니다.
        TMeshShaderVertexBuffer<Core::TStaticArray<float, 3>> PositionBuffer{};
        TMeshShaderVertexBuffer<Core::TStaticArray<float, 7>> TangentBuffer{};
        TMeshVertexBuffer<Core::TStaticArray<float, 2>> UVBuffer{};
        TMeshVertexBuffer<Core::TStaticArray<float, 4>> ColorBuffer{};
        RenderCore::TIndexBuffer<Uint32> IndexBuffer{};
        Core::FString Error{};

        if (!PositionBuffer.Create(Device, Positions, Error) || !TangentBuffer.Create(Device, Tangents, Error) || !UVBuffer.Create(Device, UVs, Error) || !ColorBuffer.Create(Device, Colors, Error) || !IndexBuffer.Create(Device, Indices, Error)) {
            return false;
        }

        mPositionBuffer = std::move(PositionBuffer);
        mTangentBuffer = std::move(TangentBuffer);
        mUVBuffer = std::move(UVBuffer);
        mColorBuffer = std::move(ColorBuffer);
        mIndexBuffer = std::move(IndexBuffer);
        mGpuVertexSources = std::move(Sources);
        mLods = std::move(Lods);
        mLodLayoutRevision = Core::FRevision::Next();

        return true;
    }

    /**
     * @brief 소유한 GPU 리소스와 뷰를 해제하고 메모리 집계를 초기화합니다.
     */
    void Asset::UStaticMesh::ReleaseResources() {
        mGpuVertexSources.clear();
        mLods.clear();
        mLodLayoutRevision = {};
        mPositionBuffer.Reset();
        mTangentBuffer.Reset();
        mUVBuffer.Reset();
        mColorBuffer.Reset();
        mIndexBuffer.Reset();
    }

    /**
     * @brief 사용할 수 있는 GPU 리소스를 보유하는지 검사합니다.
     */
    bool Asset::UStaticMesh::HasResources() const {
        return mPositionBuffer.IsCreated() && mTangentBuffer.IsCreated() && mUVBuffer.IsCreated() && mColorBuffer.IsCreated() && mIndexBuffer.IsCreated();
    }

    /**
     * @brief 위치·법선·UV·색상 버퍼를 입력 슬롯 0~3에, 인덱스 버퍼를 함께 연결합니다.
     */
    void Asset::UStaticMesh::Bind(ID3D11DeviceContext* Context) const {
        mPositionBuffer.Bind(Context, 0);
        mTangentBuffer.Bind(Context, 1);
        mUVBuffer.Bind(Context, 2, std::max<Uint32>(2, GetUVChannelCount()));
        mColorBuffer.Bind(Context, 3);
        mIndexBuffer.Bind(Context);
    }

    /**
     * @brief 위치 버퍼만 입력 슬롯 0에, 인덱스 버퍼를 함께 연결합니다.
     */
    void Asset::UStaticMesh::BindPositions(ID3D11DeviceContext* Context) const {
        mPositionBuffer.Bind(Context, 0);
        mIndexBuffer.Bind(Context);
    }

    /**
     * @brief 현재 보유한 GPU 리소스의 추정 바이트 수를 반환합니다.
     */
    std::size_t Asset::UStaticMesh::GetResourceBytes() const {
        return mPositionBuffer.GetResourceBytes() + mTangentBuffer.GetResourceBytes() + mUVBuffer.GetResourceBytes() + mColorBuffer.GetResourceBytes() + mIndexBuffer.GetResourceBytes();
    }

    /**
     * @brief 위치 버퍼(정점당 float3)를 컴퓨트 셰이더가 읽는 raw 뷰를 반환합니다.
     */
    ID3D11ShaderResourceView* Asset::UStaticMesh::GetPositionShaderResourceView() const {
        return mPositionBuffer.GetShaderResourceView();
    }

    /**
     * @brief 법선·탄젠트 버퍼(정점당 float3 + float4)를 컴퓨트 셰이더가 읽는 raw 뷰를 반환합니다.
     */
    ID3D11ShaderResourceView* Asset::UStaticMesh::GetTangentShaderResourceView() const {
        return mTangentBuffer.GetShaderResourceView();
    }

    /**
     * @brief UV·색상 버퍼를 입력 슬롯 2~3에, 인덱스 버퍼를 함께 연결합니다.
     */
    void Asset::UStaticMesh::BindAttributes(ID3D11DeviceContext* Context) const {
        mUVBuffer.Bind(Context, 2, std::max<Uint32>(2, GetUVChannelCount()));
        mColorBuffer.Bind(Context, 3);
        mIndexBuffer.Bind(Context);
    }

}
