/**
 * @file UMaterial.h
 * @brief 셰이더 참조·기본색·텍스처·양면 정책과 GPU 상수를 관리합니다.
 * @ingroup Asset
 */

#pragma once

#include "CoreUObject/TObjectRef.h"
#include "RenderCore/Shader/UShader.h"

#include "Core/Types.h"
#include "Core/FName.h"
#include "Core/FRevision.h"
#include "Asset/EBlendMode.h"
#include "Asset/MaterialGraph/FMaterialGraph.h"
#include "CoreUObject/UObject.h"
#include "Core/Math/FVector4.h"
#include "RenderCore/TConstantBuffer.h"

#include <d3d11.h>
#include <memory>
#include <optional>
#include <span>
#include <wrl/client.h>
#include "UMaterial.generated.h"

namespace Asset {

    class FAssetManager;
    class FAssetLoadHandle;
    class UMaterialInstance;
    class UTexture2D;

    /** @brief 이름으로 연결하는 지형 레이어의 표면 텍스처와 반복 배율입니다. */
    struct FLandscapeMaterialLayer {
        Core::FName mLayerName{};
        Core::FString mAlbedoTexturePath{};
        Core::FString mNormalTexturePath{};
        float mTilesPerMeter{1.0f}; ///< 월드 공간 1미터당 텍스처 반복 횟수입니다.
    };

    struct FWorldAlignedMaterialLayer {
        bool operator==(const FWorldAlignedMaterialLayer& Other) const = default;

        FVector4 mColor{1.0f, 1.0f, 1.0f, 1.0f};
        float mRoughnessScale{1.0f};
        float mTilesPerMeter{1.0f};
        float mMaskStrength{1.0f};
        Uint32 mMaskChannel{};
        bool mConstantColor{};
        Core::FString mMaskTexturePath{};
        Core::FString mColorTexturePath{};
    };

    struct FPhysicallyBasedSurface {
        bool operator==(const FPhysicallyBasedSurface& Other) const = default;

        bool mEnabled{};
        float mRoughness{0.5f};
        float mMetallic{};
        float mOcclusionStrength{1.0f};
        float mUVScale{1.0f};
        Core::FString mORMTexturePath{};
        FWorldAlignedMaterialLayer mLayer{};
    };

    /**
     * @brief 셰이더 참조·기본색·텍스처·양면 정책과 GPU 상수를 관리합니다.
     */
    UCLASS()
    class UMaterial : public CoreUObject::UObject {
        GENERATED_BODY()

    private:
        friend class Asset::FAssetManager;
        friend class Asset::UMaterialInstance;

        struct FTextureReference {
            Core::FGuid mGuid{Core::FGuid::Null()};
            mutable CoreUObject::TObjectRef<Asset::UTexture2D> mObject{};
            mutable Core::FRevision mLastAttempt{};
            mutable std::shared_ptr<Asset::FAssetLoadHandle> mPending{};
        };

    public:
        /**
         * @brief 전달된 설정과 기본값으로 UMaterial 객체를 생성합니다.
         */
        UMaterial();

        /**
         * @brief 기본 소멸자이며, GPU 상수 버퍼는 ComPtr 멤버가 해제합니다.
         */
        ~UMaterial() override;

    public:
        static constexpr Index_t LandscapeLayerCount{4};
        using FLandscapeLayerTextures = Core::TStaticArray<CoreUObject::TObjectRef<Asset::UTexture2D>, LandscapeLayerCount * 2>;

        const Core::TArray<Asset::FLandscapeMaterialLayer>& GetLandscapeLayers() const;
        bool SetLandscapeLayers(Core::TArray<Asset::FLandscapeMaterialLayer> Layers);
        const FLandscapeLayerTextures& GetLandscapeLayerTextures() const;

        const Asset::FPhysicallyBasedSurface& GetPhysicallyBasedSurface() const;
        bool SetPhysicallyBasedSurface(Asset::FPhysicallyBasedSurface Surface);
        Asset::UTexture2D* GetORMTexture() const;
        Asset::UTexture2D* GetLayerMaskTexture() const;
        Asset::UTexture2D* GetLayerColorTexture() const;

        const std::optional<Asset::FMaterialGraph>& GetMaterialGraph() const;
        const Asset::FMaterialGraphProgram& GetMaterialGraphProgram() const;
        Core::TStaticArray<FVector4, Asset::FMaterialGraph::MaxParameters> GetEffectiveGraphParameters() const;
        Asset::UTexture2D* GetEffectiveGraphTexture(Index_t Slot, bool LoadNow = false) const;
        bool SetMaterialGraph(const std::optional<Asset::FMaterialGraph>& Graph, Asset::FAssetManager& Assets, Core::FString& Error, Uint32& ErrorExpression, bool DeferTextures = false);
        void BindMaterialGraph(ID3D11DeviceContext* Context, ID3D11ShaderResourceView* DefaultTexture, ID3D11SamplerState* DefaultSampler, ID3D11SamplerState* ClampSampler) const;

        /**
         * @brief 머티리얼의 셰이더 객체 참조를 반환합니다.
         * @return 이 객체가 보관하는 값의 참조입니다.
         */
        const CoreUObject::TObjectRef<RenderCore::UShader>& GetShader() const;

        /**
         * @brief 머티리얼의 셰이더 객체 참조를 설정합니다.
         * @param[in] Shader 적용할 셰이더 객체 참조입니다.
         * @return 값이 유효해 적용했으면 true, 거부했으면 false입니다.
         */
        bool SetShader(const CoreUObject::TObjectRef<RenderCore::UShader>& Shader);

        bool ResolveShader(Asset::FAssetManager& Assets, Core::FString& Error);

        /**
         * @brief 머티리얼 기본 RGBA 색상을 반환합니다.
         * @return 이 객체가 보관하는 값의 참조입니다.
         */
        const FVector4& GetBaseColor() const;

        /**
         * @brief 머티리얼 기본 RGBA 색상을 설정합니다.
         * @param[in] Color 적용할 색상입니다.
         * @return 값이 유효해 적용했으면 true, 거부했으면 false입니다.
         */
        bool SetBaseColor(const FVector4& Color);

        /**
         * @brief 머티리얼의 표면 블렌드 방식을 반환합니다.
         * @return 현재 블렌드 모드입니다.
         */
        Asset::EBlendMode GetBlendMode() const;

        /**
         * @brief 블렌드 방식을 설정하고 변경 리비전을 갱신합니다. 기본 색상 알파가 1이 아니면 반투명으로 유지합니다.
         * @param[in] BlendMode 적용할 표면 블렌드 방식입니다.
         * @return 지원하는 블렌드 모드를 적용했으면 true입니다.
         */
        bool SetBlendMode(Asset::EBlendMode BlendMode);

        /**
         * @brief 블렌드 방식 변경을 추적하는 리비전을 반환합니다.
         * @return 현재 블렌드 모드 리비전입니다.
         */
        Core::FRevision GetBlendModeRevision() const;

        /**
         * @brief 어느 머티리얼이든 블렌드 방식이 마지막으로 바뀐 리비전을 반환합니다.
         * @details 그림자 캐시가 캐스터 머티리얼을 매 프레임 하나씩 훑지 않고 이 값 하나로 블렌드 변경을 감지합니다. 관계없는 머티리얼의 변경에도 캐시를 버리지만, 블렌드 변경은 편집 중에만 드뭅니다.
         * @return 마지막 블렌드 변경 리비전이며, 변경이 없었으면 무효 번호입니다.
         */
        static Core::FRevision GetLatestBlendModeRevision();

        /**
         * @brief Content 기준 기본색 텍스처 경로를 반환합니다.
         * @return 이 객체가 보관하는 값의 참조입니다.
         */
        const Core::FString& GetBaseColorTexturePath() const;

        /**
         * @brief Content 기준 기본색 텍스처 경로를 설정합니다.
         * @param[in] Path Content 기준 텍스처 경로이며 비우면 텍스처를 사용하지 않습니다.
         * @return 값이 유효해 적용했으면 true, 거부했으면 false입니다.
         */
        bool SetBaseColorTexturePath(const Core::FString& Path);

        /**
         * @brief Content 상대 노멀 맵 텍스처 경로를 반환합니다.
         * @return 머티리얼이 소유한 경로 문자열의 참조입니다.
         */
        const Core::FString& GetNormalMapTexturePath() const;

        /**
         * @brief Content 상대 노멀 맵 경로를 변경하고 해석된 참조를 초기화합니다.
         * @param[in] Path Content 기준 노멀 맵 텍스처 경로이며, 비우면 노멀 맵을 사용하지 않습니다.
         * @return 경로 변경을 수락하면 true입니다.
         */
        bool SetNormalMapTexturePath(const Core::FString& Path);

        /**
         * @brief 해석된 노멀 맵 텍스처를 조회합니다.
         * @return 에셋 캐시가 소유한 텍스처의 비소유 주소이며 미해석 상태면 nullptr입니다.
         */
        Asset::UTexture2D* GetNormalMapTexture() const;

        /**
         * @brief 정반사 성분의 밝기 배율을 반환합니다.
         * @return 정반사 성분의 밝기 배율입니다.
         */
        float GetSpecularStrength() const;

        /**
         * @brief 정반사 성분의 밝기 배율을 검증하고 변경합니다.
         * @param[in] Strength 0 이상 1 이하인 유한한 정반사 강도입니다.
         * @return 입력값을 수락하고 상태를 갱신하면 true이며 잘못된 값이면 false입니다.
         */
        bool SetSpecularStrength(float Strength);

        /**
         * @brief 정반사 하이라이트의 지수를 반환합니다.
         * @return 정반사 하이라이트의 지수입니다.
         */
        float GetShininess() const;

        /**
         * @brief 정반사 하이라이트의 지수를 검증하고 변경합니다.
         * @param[in] Shininess 1 이상 1024 이하인 유한한 정반사 지수입니다.
         * @return 입력값을 수락하고 상태를 갱신하면 true이며 잘못된 값이면 false입니다.
         */
        bool SetShininess(float Shininess);

        /**
         * @brief 노멀 맵의 접선 공간 XY 성분 배율을 반환합니다.
         * @return 노멀 맵의 접선 공간 XY 성분 배율입니다.
         */
        float GetNormalStrength() const;

        /**
         * @brief 노멀 맵의 접선 공간 XY 성분 배율을 검증하고 변경합니다.
         * @param[in] Strength 0 이상 8 이하인 유한한 노멀 맵 강도입니다.
         * @return 입력값을 수락하고 상태를 갱신하면 true이며 잘못된 값이면 false입니다.
         */
        bool SetNormalStrength(float Strength);

        /**
         * @brief 머티리얼이 양면 렌더링을 사용하는지 반환합니다.
         * @return 양면 렌더링을 사용하면 true입니다.
         */
        bool IsTwoSided() const;

        /**
         * @brief 메시 양면 렌더링 여부를 설정합니다.
         * @param[in] TwoSided 양면 렌더링을 사용할지 지정합니다.
         * @return 값이 유효해 적용했으면 true, 거부했으면 false입니다.
         */
        bool SetTwoSided(bool TwoSided);

        /**
         * @brief 기본색 텍스처의 비소유 주소를 반환합니다.
         * @return 대상의 비소유 주소이며, 없거나 유효하지 않으면 nullptr입니다.
         */
        Asset::UTexture2D* GetBaseColorTexture() const;

        /**
         * @brief 슬롯 텍스처 읽기를 요청하고, 모두 읽혔는지 반환합니다(시네마틱 로딩 화면용).
         * @return 읽을 텍스처가 없거나 모두 읽혔으면 true입니다.
         */
        bool AreTexturesReady() const;

        /**
         * @brief 저장된 텍스처 경로를 에셋 관리자에서 해석하고 렌더 상태를 갱신합니다.
         * @param[in] Assets 텍스처를 해석할 프로젝트 에셋 관리자입니다.
         * @param[out] Error 실패 시 원인을 받을 문자열입니다.
         * @return 경로가 비어 있거나 에셋을 찾았으면 true, 로드에 실패하면 false입니다.
         */
        bool ResolveTexture(Asset::FAssetManager& Assets, Core::FString& Error) const;

        /**
         * @brief 필요한 GPU 자원을 생성하거나 변경된 상수를 업로드합니다.
         * @param[in] Device 자원 생성에 사용할 Direct3D 장치의 비소유 주소입니다.
         * @param[in] Context 상수 버퍼를 갱신할 Direct3D 11 장치 컨텍스트입니다.
         * @return 성공하면 true, 실패하면 false입니다.
         */
        bool CreateResources(ID3D11Device* Device, ID3D11DeviceContext* Context, float RequestedTexturePixels = 0.0f);

        /**
         * @brief 소유한 GPU 자원을 해제합니다.
         */
        void ReleaseResources();

        /**
         * @brief GPU 상수 버퍼를 지정한 셰이더 단계에 연결합니다.
         * @param[in] Context 바인딩할 장치 컨텍스트입니다.
         * @param[in] Stages 연결할 셰이더 단계입니다.
         * @param[in] Slot 상수 버퍼 슬롯(b 레지스터)입니다.
         */
        void BindConstants(ID3D11DeviceContext* Context, RenderCore::EShaderStage Stages, Index_t Slot) const;

        /**
         * @brief 정반사 색상 값을 반환합니다.
         * @return 저장한 정반사 색상 값 또는 참조입니다.
         */
        const FVector4& GetSpecularColor() const;

        /**
         * @brief 정반사 색상 값을 검증해 적용하고 렌더 상태를 갱신합니다.
         * @param[in] Color 적용하거나 변환할 색상입니다.
         * @return 값이 유효해 반영되면 true, 유효하지 않으면 false입니다.
         */
        bool SetSpecularColor(const FVector4& Color);

        /**
         * @brief 주변광 색상 값을 반환합니다.
         * @return 저장한 주변광 색상 값 또는 참조입니다.
         */
        const FVector4& GetAmbientColor() const;

        /**
         * @brief 주변광 색상 값을 검증해 적용하고 렌더 상태를 갱신합니다.
         * @param[in] Color 적용하거나 변환할 색상입니다.
         * @return 값이 유효해 반영되면 true, 유효하지 않으면 false입니다.
         */
        bool SetAmbientColor(const FVector4& Color);

        /**
         * @brief 자체 발광 색상 값을 반환합니다.
         * @return 저장한 자체 발광 색상 값 또는 참조입니다.
         */
        const FVector4& GetEmissiveColor() const;

        /**
         * @brief 자체 발광 색상 값을 검증해 적용하고 렌더 상태를 갱신합니다.
         * @param[in] Color 적용하거나 변환할 색상입니다.
         * @return 값이 유효해 반영되면 true, 유효하지 않으면 false입니다.
         */
        bool SetEmissiveColor(const FVector4& Color);

        /**
         * @brief 환경 반사 색상 값을 반환합니다.
         * @return 저장한 환경 반사 색상 값 또는 참조입니다.
         */
        const FVector4& GetReflectionColor() const;

        /**
         * @brief 환경 반사 색상 값을 검증해 적용하고 렌더 상태를 갱신합니다.
         * @param[in] Color 적용하거나 변환할 색상입니다.
         * @return 값이 유효해 반영되면 true, 유효하지 않으면 false입니다.
         */
        bool SetReflectionColor(const FVector4& Color);

        /**
         * @brief 환경 반사 세기 값을 반환합니다.
         * @return 저장한 환경 반사 세기 값 또는 참조입니다.
         */
        float GetReflectionStrength() const;

        /**
         * @brief 환경 반사 세기 값을 검증해 적용하고 렌더 상태를 갱신합니다.
         * @param[in] Strength 새로 적용할 반사 세기입니다.
         * @return 값이 유효해 반영되면 true, 유효하지 않으면 false입니다.
         */
        bool SetReflectionStrength(float Strength);

        /**
         * @brief 정반사 텍스처의 프로젝트 상대 경로 값을 반환합니다.
         * @return 저장한 정반사 텍스처의 프로젝트 상대 경로 값 또는 참조입니다.
         */
        const Core::FString& GetSpecularTexturePath() const;

        /**
         * @brief 정반사 텍스처의 프로젝트 상대 경로 값을 검증해 적용하고 렌더 상태를 갱신합니다.
         * @param[in] Path 작업에 사용할 파일 또는 프로젝트 상대 에셋 경로입니다.
         * @return 값이 유효해 반영되면 true, 유효하지 않으면 false입니다.
         */
        bool SetSpecularTexturePath(const Core::FString& Path);

        /**
         * @brief 정반사 텍스처 값을 반환합니다.
         * @return 저장한 정반사 텍스처 값 또는 참조입니다.
         */
        Asset::UTexture2D* GetSpecularTexture() const;

        /**
         * @brief 자체 발광 텍스처의 프로젝트 상대 경로 값을 반환합니다.
         * @return 저장한 자체 발광 텍스처의 프로젝트 상대 경로 값 또는 참조입니다.
         */
        const Core::FString& GetEmissiveTexturePath() const;

        /**
         * @brief 자체 발광 텍스처의 프로젝트 상대 경로 값을 검증해 적용하고 렌더 상태를 갱신합니다.
         * @param[in] Path 작업에 사용할 파일 또는 프로젝트 상대 에셋 경로입니다.
         * @return 값이 유효해 반영되면 true, 유효하지 않으면 false입니다.
         */
        bool SetEmissiveTexturePath(const Core::FString& Path);

        /**
         * @brief 자체 발광 텍스처 값을 반환합니다.
         * @return 저장한 자체 발광 텍스처 값 또는 참조입니다.
         */
        Asset::UTexture2D* GetEmissiveTexture() const;

        /**
         * @brief 환경 반사 텍스처의 프로젝트 상대 경로 값을 반환합니다.
         * @return 저장한 환경 반사 텍스처의 프로젝트 상대 경로 값 또는 참조입니다.
         */
        const Core::FString& GetReflectionTexturePath() const;

        /**
         * @brief 환경 반사 텍스처의 프로젝트 상대 경로 값을 검증해 적용하고 렌더 상태를 갱신합니다.
         * @param[in] Path 작업에 사용할 파일 또는 프로젝트 상대 에셋 경로입니다.
         * @return 값이 유효해 반영되면 true, 유효하지 않으면 false입니다.
         */
        bool SetReflectionTexturePath(const Core::FString& Path);

        /**
         * @brief 환경 반사 텍스처 값을 반환합니다.
         * @return 저장한 환경 반사 텍스처 값 또는 참조입니다.
         */
        Asset::UTexture2D* GetReflectionTexture() const;

    private:
        /**
         * @brief 이 머티리얼과 전역 블렌드 변경 리비전을 새 번호로 올립니다.
         */
        void MarkBlendModeChanged();

        void DeferTextureResolution(Asset::FAssetManager& Assets);
        void InvalidateTextureResolution();
        void CancelTextureRequests() const;
        void ResolveDeferredTextures() const;
        Asset::UTexture2D* ResolveEffectiveGraphTexture(Index_t Slot, bool LoadNow, bool& Pending) const;
        Asset::UTexture2D* ResolveGraphTexture(const Asset::UMaterial::FTextureReference& Reference, bool LoadNow, bool& Pending) const;
        virtual const Asset::UMaterial* GetGraphSource() const;
        virtual Core::FRevision GetGraphOverridesRevision() const;
        virtual void ApplyGraphParameterOverrides(const Asset::FMaterialGraphProgram& Program, std::span<FVector4> Values) const;
        virtual Asset::UTexture2D* GetGraphTextureOverride(const Core::FGuid& ParameterId, bool LoadNow, bool& Pending) const;

    private:
        Core::TArray<Asset::FLandscapeMaterialLayer> mLandscapeLayers{};
        mutable FLandscapeLayerTextures mLandscapeLayerTextures{}; ///< 머티리얼 순서의 알베도 네 장과 노멀 네 장입니다.
        std::weak_ptr<Asset::FAssetManager> mTextureAssets{};
        mutable Core::FRevision mTextureLoadAttempt{};
        mutable bool mTextureDependenciesResolved{true};
        mutable bool mTextureResolutionFailed{};
        mutable Core::TStaticArray<std::shared_ptr<Asset::FAssetLoadHandle>, 8 + LandscapeLayerCount * 2> mPendingTextures{};

        /**
         * @brief 머티리얼이 사용하는 셰이더 객체 참조입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Name = "Shader", Getter = GetShader, Setter = SetShader)
        CoreUObject::TObjectRef<RenderCore::UShader> mShader{};

        /**
         * @brief 머티리얼의 기본 RGBA 색상입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Getter = GetBaseColor, Setter = SetBaseColor)
        FVector4 mBaseColor{1.0f, 1.0f, 1.0f, 1.0f};

        /**
         * @brief 머티리얼 표면의 불투명·반투명 블렌드 방식입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Getter = GetBlendMode, Setter = SetBlendMode)
        Asset::EBlendMode mBlendMode{Asset::EBlendMode::Opaque};

        /**
         * @brief 블렌드 방식 변경을 추적하는 리비전입니다.
         */
        Core::FRevision mBlendModeRevision{};

        /**
         * @brief Content 기준 기본색 텍스처 경로입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Name = "BaseColorTexture", Getter = GetBaseColorTexturePath, Setter = SetBaseColorTexturePath)
        Core::FString mBaseColorTexturePath{};

        /**
         * @brief Content 상대 노멀 맵 텍스처 경로입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Name = "NormalMap", Meta = (AssetType = "Texture"), Getter = GetNormalMapTexturePath, Setter = SetNormalMapTexturePath)
        Core::FString mNormalMapTexturePath{};

        /**
         * @brief 로드한 노멀 맵 텍스처의 비소유 주소입니다.
         */
        mutable CoreUObject::TObjectRef<Asset::UTexture2D> mNormalMapTexture{};

        /**
         * @brief 정반사 성분의 밝기 배율입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Getter = GetSpecularStrength, Setter = SetSpecularStrength)
        float mSpecularStrength{0.35f};

        /**
         * @brief 정반사 하이라이트의 지수입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Getter = GetShininess, Setter = SetShininess)
        float mShininess{32.0f};

        /**
         * @brief 노멀 맵의 접선 공간 XY 성분 배율입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Getter = GetNormalStrength, Setter = SetNormalStrength)
        float mNormalStrength{1.0f};

        /**
         * @brief 메시의 양면 렌더링 여부입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Getter = IsTwoSided, Setter = SetTwoSided)
        bool mTwoSided{};

        /**
         * @brief 기본색 텍스처의 비소유 주소입니다.
         */
        mutable CoreUObject::TObjectRef<Asset::UTexture2D> mBaseColorTexture{};

        /**
         * @brief 정반사 색상 값 또는 참조입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Getter = GetSpecularColor, Setter = SetSpecularColor)
        FVector4 mSpecularColor{1.0f, 1.0f, 1.0f, 1.0f};

        /**
         * @brief 주변광 색상 값 또는 참조입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Getter = GetAmbientColor, Setter = SetAmbientColor)
        FVector4 mAmbientColor{1.0f, 1.0f, 1.0f, 1.0f};

        /**
         * @brief 자체 발광 색상 값 또는 참조입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Getter = GetEmissiveColor, Setter = SetEmissiveColor)
        FVector4 mEmissiveColor{0.0f, 0.0f, 0.0f, 1.0f};

        /**
         * @brief 환경 반사 색상 값 또는 참조입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Getter = GetReflectionColor, Setter = SetReflectionColor)
        FVector4 mReflectionColor{1.0f, 1.0f, 1.0f, 1.0f};

        /**
         * @brief 환경 반사 세기 값 또는 참조입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Getter = GetReflectionStrength, Setter = SetReflectionStrength)
        float mReflectionStrength{};

        /**
         * @brief 정반사 텍스처의 프로젝트 상대 경로 값 또는 참조입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Name = "SpecularTexture", Getter = GetSpecularTexturePath, Setter = SetSpecularTexturePath)
        Core::FString mSpecularTexturePath{};

        /**
         * @brief 정반사 텍스처 값 또는 참조입니다.
         */
        mutable CoreUObject::TObjectRef<Asset::UTexture2D> mSpecularTexture{};

        /**
         * @brief 자체 발광 텍스처의 프로젝트 상대 경로 값 또는 참조입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Name = "EmissiveTexture", Getter = GetEmissiveTexturePath, Setter = SetEmissiveTexturePath)
        Core::FString mEmissiveTexturePath{};

        /**
         * @brief 자체 발광 텍스처 값 또는 참조입니다.
         */
        mutable CoreUObject::TObjectRef<Asset::UTexture2D> mEmissiveTexture{};

        /**
         * @brief 환경 반사 텍스처의 프로젝트 상대 경로 값 또는 참조입니다.
         */
        UPROPERTY(Edit, Serialize, Category = "Settings", Name = "ReflectionTexture", Getter = GetReflectionTexturePath, Setter = SetReflectionTexturePath)
        Core::FString mReflectionTexturePath{};

        /**
         * @brief 환경 반사 텍스처 값 또는 참조입니다.
         */
        mutable CoreUObject::TObjectRef<Asset::UTexture2D> mReflectionTexture{};

        /**
         * @brief GPU 상수 버퍼입니다.
         */
        Asset::FPhysicallyBasedSurface mPhysicallyBasedSurface{};
        mutable CoreUObject::TObjectRef<Asset::UTexture2D> mORMTexture{};
        mutable CoreUObject::TObjectRef<Asset::UTexture2D> mLayerMaskTexture{};
        mutable CoreUObject::TObjectRef<Asset::UTexture2D> mLayerColorTexture{};
        RenderCore::TConstantBuffer<Core::TStaticArray<float, 40>> mConstantBuffer{};

        /**
         * @brief GPU 상수 버퍼 갱신 필요 여부입니다.
         */
        mutable bool mConstantsDirty{true};
        std::optional<Asset::FMaterialGraph> mMaterialGraph{};
        Asset::FMaterialGraphProgram mMaterialGraphProgram{};
        Core::TStaticArray<Asset::UMaterial::FTextureReference, Asset::FMaterialGraph::MaxTextures> mGraphTextures{};
        RenderCore::TConstantBuffer<Core::TStaticArray<float, Asset::FMaterialGraph::MaxParameters * 4>> mGraphParameters{};
        Core::FRevision mGraphRevision{};
        Core::FRevision mUploadedGraphRevision{};
        Core::FRevision mUploadedOverridesRevision{};
    };

}
