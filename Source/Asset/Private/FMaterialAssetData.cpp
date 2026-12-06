/**
 * @file FMaterialAssetData.cpp
 * @brief 재질의 저장 가능한 설정을 보관하고 직렬화·참조 검증·런타임 재질 적용을 처리합니다.
 * @ingroup Asset
 */

#include "FMaterialAssetData.h"
#include "Core/FilePath.h"
#include "Asset/FAssetManager.h"
#include "Asset/UMaterial.h"
#include "CoreUObject/FObjectReference.h"
#include "Serialization/MemoryArchive.h"

#include <algorithm>

namespace Asset {

    namespace {
        constexpr Uint32 ShaderSettingsVersion{4};
        constexpr Uint32 InitialGraphVersion{5};
        constexpr Uint32 TextureSamplingGraphVersion{6};
        constexpr Uint32 TextureObjectGraphVersion{7};
        constexpr Uint32 TaggedMaterialVersion{8};
        constexpr Uint32 GraphParameterIdVersion{9};
        constexpr Uint32 TextureParameterGraphVersion{10};
        constexpr Uint32 NormalOutputGraphVersion{11};
        constexpr Uint32 PhysicallyBasedSurfaceVersion{12};
        constexpr Uint32 WorldAlignedLayerVersion{13};

        void SerializeInput(Serialization::FMemoryArchive& Archive, Asset::FMaterialExpressionInput& Input) {
            Archive.Serialize("Expression", Input.mExpression);
            Archive.Serialize("Output", Input.mOutput);
        }

        void SerializeGraph(Serialization::FMemoryArchive& Archive, Asset::FMaterialGraph& Graph, Uint32 Version) {
            Archive.Serialize("OutputX", Graph.mOutputX);
            Archive.Serialize("OutputY", Graph.mOutputY);
            Archive.Serialize("TwoSided", Graph.mTwoSided);
            SerializeInput(Archive, Graph.mBaseColor);
            SerializeInput(Archive, Graph.mEmissive);
            if (Version >= NormalOutputGraphVersion) {
                SerializeInput(Archive, Graph.mNormal);
            }

            Uint32 Count{static_cast<Uint32>(Graph.mExpressions.size())};
            Archive.Serialize("ExpressionCount", Count);

            if (Archive.HasError() || Count > Asset::FMaterialGraph::MaxExpressions) {
                Archive.SetError("Invalid material expression count");

                return;
            }

            if (Archive.IsLoading()) {
                Graph.mExpressions.resize(Count);
            }

            for (Asset::FMaterialExpression& Expression : Graph.mExpressions) {
                Archive.Serialize("Id", Expression.mId);
                Uint32 Type{static_cast<Uint32>(Expression.mType)};
                Archive.Serialize("Type", Type);
                Expression.mType = static_cast<Asset::EMaterialExpression>(Type);
                if (Expression.mType == Asset::EMaterialExpression::TextureObjectParameter && Version < TextureParameterGraphVersion) {
                    Archive.SetError("Texture Object Parameter requires a newer material graph version.");

                    return;
                }
                Archive.Serialize("X", Expression.mX);
                Archive.Serialize("Y", Expression.mY);
                Archive.Serialize("Value", Expression.mValue);
                Archive.Serialize("Components", Expression.mComponents);
                Archive.Serialize("Mask", Expression.mMask);
                Archive.Serialize("ParameterName", Expression.mName);
                if (Version >= GraphParameterIdVersion && Expression.IsParameter()) {
                    Core::FGuid ParameterId{Expression.GetParameterId()};
                    Archive.Serialize("ParameterId", ParameterId);
                    Expression.mParameterId = ParameterId;
                }

                bool HasTexture{Expression.mTexture.IsValid()};
                Archive.Serialize("HasTexture", HasTexture);

                if (HasTexture) {
                    Archive.Serialize("Texture", Expression.mTexture);
                }

                const Uint32 InputCount{Version >= TextureObjectGraphVersion ? Asset::FMaterialExpression::MaxInputs
                    : Version == TextureSamplingGraphVersion ? 4u : 2u};
                for (Uint32 Index{}; Index < InputCount; ++Index) {
                    SerializeInput(Archive, Expression.mInputs[Index]);
                }

                if (Version >= TextureSamplingGraphVersion && Expression.mType == Asset::EMaterialExpression::TextureSample) {
                    Uint32 MipMode{static_cast<Uint32>(Expression.mMipMode)};
                    Uint32 SamplerSource{static_cast<Uint32>(Expression.mSamplerSource)};
                    Uint32 SamplerType{static_cast<Uint32>(Expression.mSamplerType)};
                    Archive.Serialize("MipMode", MipMode);
                    Archive.Serialize("SamplerSource", SamplerSource);
                    Archive.Serialize("SamplerType", SamplerType);
                    Archive.Serialize("MipValue", Expression.mMipValue);
                    Expression.mMipMode = static_cast<Asset::EMaterialMipMode>(MipMode);
                    Expression.mSamplerSource = static_cast<Asset::EMaterialSamplerSource>(SamplerSource);
                    Expression.mSamplerType = static_cast<Asset::EMaterialSamplerType>(SamplerType);
                } else if (Version >= TextureObjectGraphVersion && Expression.IsTextureObject()) {
                    Uint32 SamplerType{static_cast<Uint32>(Expression.mSamplerType)};
                    Archive.Serialize("SamplerType", SamplerType);
                    Expression.mSamplerType = static_cast<Asset::EMaterialSamplerType>(SamplerType);
                }
            }
        }

        bool CanReadStandaloneGraph(const Serialization::FMemoryArchive& Archive, Uint32 Version) {
            auto Probe{Archive};
            Probe.SetStringReader({});
            Asset::FMaterialGraph Graph{};
            SerializeGraph(Probe, Graph, Version);

            Asset::FMaterialGraphProgram Program{};
            Core::FString Error{};
            Uint32 ErrorExpression{};
            return !Probe.HasError() && Probe.GetRemainingBytes() == 0 &&
                Graph.Build(Program, Error, ErrorExpression);
        }
    }

    /**
     * @brief 기본 설정으로 FMaterialAssetData 객체를 초기화합니다.
     */
    Asset::FMaterialAssetData::FMaterialAssetData() = default;

    /**
     * @brief 전달받은 설정을 보관하도록 FMaterialAssetData 객체를 초기화합니다.
     */
    Asset::FMaterialAssetData::FMaterialAssetData(const Asset::UMaterial& Material)
		: mSpecularColor{Material.GetSpecularColor()},
		  mAmbientColor{Material.GetAmbientColor()},
		  mEmissiveColor{Material.GetEmissiveColor()},
		  mReflectionColor{Material.GetReflectionColor()},
		  mReflectionStrength{Material.GetReflectionStrength()},
		  mSpecularTexturePath{Material.GetSpecularTexturePath()},
		  mEmissiveTexturePath{Material.GetEmissiveTexturePath()},
		  mReflectionTexturePath{Material.GetReflectionTexturePath()},
		  mName{Material.GetName()},
		  mShaderGuid{Material.GetShader().GetGuid()},
		  mBaseColor{Material.GetBaseColor()},
		  mBaseColorTexturePath{Material.GetBaseColorTexturePath()},
		  mNormalMapTexturePath{Material.GetNormalMapTexturePath()},
		  mSpecularStrength{Material.GetSpecularStrength()},
		  mShininess{Material.GetShininess()},
		  mNormalStrength{Material.GetNormalStrength()},
		  mTwoSided{Material.IsTwoSided()},
		  mBlendMode{Material.GetBlendMode()},
		  mPhysicallyBasedSurface{Material.GetPhysicallyBasedSurface()},
		  mLandscapeLayers{Material.GetLandscapeLayers()},
		  mMaterialGraph{Material.GetMaterialGraph()} {
    }

    /**
     * @brief 재질 설정을 바이너리 아카이브에 기록하거나 읽고 지원하지 않는 버전을 거부합니다.
     */
    void Asset::FMaterialAssetData::Serialize(Serialization::FMemoryArchive& Archive) {
        Uint32 Version{mMaterialGraph ? GraphParameterIdVersion : !mLandscapeLayers.empty() ? TaggedMaterialVersion : ShaderSettingsVersion};
        if (!Archive.IsLoading() && mMaterialGraph) {
            if (mMaterialGraph->mNormal.mExpression != 0) {
                Version = NormalOutputGraphVersion;
            } else if (std::ranges::find(mMaterialGraph->mExpressions, Asset::EMaterialExpression::TextureObjectParameter, &Asset::FMaterialExpression::mType) != mMaterialGraph->mExpressions.end()) {
                Version = TextureParameterGraphVersion;
            }
        } else if (!Archive.IsLoading() && mPhysicallyBasedSurface != Asset::FPhysicallyBasedSurface{}) {
            Version = mPhysicallyBasedSurface.mLayer == Asset::FWorldAlignedMaterialLayer{} ? PhysicallyBasedSurfaceVersion : WorldAlignedLayerVersion;
        }

        Archive.Serialize("Version", Version);

        if (Archive.HasError() || Version < 1 || Version > WorldAlignedLayerVersion) {
            Archive.SetError("Unsupported material asset version");

            return;
        }

        Archive.Serialize("Name", mName);
        if (Archive.HasError()) {
            return;
        }

        bool HasGraph{Version == TextureObjectGraphVersion};
        bool HasLandscapeSection{Version >= TaggedMaterialVersion};
        Uint32 GraphVersion{Version};
        if (Version == InitialGraphVersion || Version == TextureSamplingGraphVersion) {
            // 이전 브랜치에서 5와 6은 그래프 전용 형식과 지형 레이어 형식에 모두 사용했습니다.
            HasGraph = CanReadStandaloneGraph(Archive, Version);
            HasLandscapeSection = !HasGraph;
            if (HasLandscapeSection && Version == TextureSamplingGraphVersion) {
                // 이전 병합의 버전 6은 태그 뒤에 버전 5 그래프를 저장했습니다.
                Archive.Serialize("HasGraph", HasGraph);
                GraphVersion = InitialGraphVersion;
            }
        } else if (HasLandscapeSection) {
            HasGraph = !Archive.IsLoading() && mMaterialGraph.has_value();
            Archive.Serialize("HasGraph", HasGraph);
            if (Version >= PhysicallyBasedSurfaceVersion && HasGraph) {
                Archive.SetError("Invalid physically based material format");
            }
        }

        if (Archive.HasError()) {
            return;
        }

        if (Archive.IsLoading()) {
            mMaterialGraph.reset();
            mLandscapeLayers.clear();
            if (HasGraph) {
                mMaterialGraph.emplace();
            }
        }

        if (HasGraph) {
            SerializeGraph(Archive, *mMaterialGraph, GraphVersion);
        } else {
            SerializeShaderSettings(Archive, Version);
        }

        if (Version >= PhysicallyBasedSurfaceVersion && !Archive.HasError()) {
            Archive.Serialize("PhysicallyBased", mPhysicallyBasedSurface.mEnabled);
            Archive.Serialize("Roughness", mPhysicallyBasedSurface.mRoughness);
            Archive.Serialize("Metallic", mPhysicallyBasedSurface.mMetallic);
            Archive.Serialize("OcclusionStrength", mPhysicallyBasedSurface.mOcclusionStrength);
            Archive.Serialize("UVScale", mPhysicallyBasedSurface.mUVScale);
            Archive.Serialize("ORMTexture", mPhysicallyBasedSurface.mORMTexturePath);
        }

        if (Version >= WorldAlignedLayerVersion && !Archive.HasError()) {
            auto& Layer{mPhysicallyBasedSurface.mLayer};
            Archive.Serialize("LayerColor", Layer.mColor);
            Archive.Serialize("LayerRoughnessScale", Layer.mRoughnessScale);
            Archive.Serialize("LayerTilesPerMeter", Layer.mTilesPerMeter);
            Archive.Serialize("LayerMaskStrength", Layer.mMaskStrength);
            Archive.Serialize("LayerMaskChannel", Layer.mMaskChannel);
            Archive.Serialize("LayerConstantColor", Layer.mConstantColor);
            Archive.Serialize("LayerMaskTexture", Layer.mMaskTexturePath);
            Archive.Serialize("LayerColorTexture", Layer.mColorTexturePath);
        }

        if (!Archive.HasError() && HasLandscapeSection) {
            SerializeLandscapeLayers(Archive);
        }
    }

    void Asset::FMaterialAssetData::SerializeShaderSettings(Serialization::FMemoryArchive& Archive, Uint32 Version) {
        if (Version >= ShaderSettingsVersion) {
            Archive.Serialize("Shader", mShaderGuid);

            if (!mShaderGuid.IsValid()) {
                Archive.SetError("Invalid shader asset GUID");

                return;
            }
        } else {
            Archive.Serialize("Shader", mLegacyShaderPath);
        }

        Archive.Serialize("BaseColor", mBaseColor);
        Archive.Serialize("BaseColorTexture", mBaseColorTexturePath);
        Archive.Serialize("NormalMap", mNormalMapTexturePath);
        Archive.Serialize("SpecularStrength", mSpecularStrength);
        Archive.Serialize("Shininess", mShininess);
        Archive.Serialize("NormalStrength", mNormalStrength);
        Archive.Serialize("TwoSided", mTwoSided);

        if (Version >= 2) {
            Archive.Serialize("SpecularColor", mSpecularColor);
            Archive.Serialize("AmbientColor", mAmbientColor);
            Archive.Serialize("EmissiveColor", mEmissiveColor);
            Archive.Serialize("ReflectionColor", mReflectionColor);
            Archive.Serialize("ReflectionStrength", mReflectionStrength);
            Archive.Serialize("SpecularTexture", mSpecularTexturePath);
            Archive.Serialize("EmissiveTexture", mEmissiveTexturePath);
            Archive.Serialize("ReflectionTexture", mReflectionTexturePath);
        }

        if (Version >= 3) {
            Uint32 BlendMode{static_cast<Uint32>(mBlendMode)};
            Archive.Serialize("BlendMode", BlendMode);

            if (Archive.IsLoading()) {
                if (BlendMode > static_cast<Uint32>(Asset::EBlendMode::Additive)) {
                    Archive.SetError("Invalid material blend mode");

                    return;
                }

                mBlendMode = static_cast<Asset::EBlendMode>(BlendMode);
            }
        }
    }

    void Asset::FMaterialAssetData::SerializeLandscapeLayers(Serialization::FMemoryArchive& Archive) {
        Uint32 LayerCount{static_cast<Uint32>(mLandscapeLayers.size())};
        if (!Archive.BeginArray("LandscapeLayers", LayerCount)) {
            return;
        }
        if (LayerCount != 0 && LayerCount != Asset::UMaterial::LandscapeLayerCount) {
            Archive.SetError("Invalid landscape material layer count");
            return;
        }
        if (Archive.IsLoading()) {
            mLandscapeLayers.resize(LayerCount);
        }

        for (auto& Layer : mLandscapeLayers) {
            Core::FString LayerName{Layer.mLayerName.ToString()};
            Archive.Serialize("LandscapeLayerName", LayerName);
            // 기존 키를 사용해 콘텐츠 이동 시 레이어의 텍스처 참조도 함께 갱신합니다.
            Archive.Serialize("BaseColorTexture", Layer.mAlbedoTexturePath);
            Archive.Serialize("NormalMap", Layer.mNormalTexturePath);
            Archive.Serialize("TilesPerMeter", Layer.mTilesPerMeter);

            if (Archive.IsLoading() && !Archive.HasError()) {
                Layer.mLayerName = Core::FName{LayerName};
            }
        }
        Archive.EndArray();
    }

    /**
     * @brief 저장한 재질 설정을 각 Setter의 검증을 거쳐 런타임 재질에 적용합니다.
     */
    bool Asset::FMaterialAssetData::ApplyTo(Asset::UMaterial& Material, Core::FString& Error, Asset::FAssetManager* Assets, bool DeferTextures) const {
        if (!Material.SetLandscapeLayers(mLandscapeLayers)) {
            Error = "Invalid landscape material layers";
            return false;
        }

        if (mMaterialGraph) {
            Uint32 ErrorExpression{};

            return Assets != nullptr && Material.SetName(mName) && Material.SetMaterialGraph(mMaterialGraph, *Assets, Error, ErrorExpression, DeferTextures);
        }

        CoreUObject::TObjectRef<RenderCore::UShader> Shader{};

        if (mShaderGuid.IsValid()) {
            Shader = RenderCore::UShader::FindBuiltin(mShaderGuid);

            if (Shader == nullptr) {
                Shader = *CoreUObject::FObjectReference{mShaderGuid}.ToObjectRef<RenderCore::UShader>();
            }
        } else {
            Shader = Assets != nullptr ? Assets->LoadShaderSource(mLegacyShaderPath, Error) : RenderCore::UShader::FindBuiltin(mLegacyShaderPath);
        }

        if (Assets != nullptr && !Assets->ResolveReference(Shader, Error)) {
            return false;
        }

        if (!Material.SetName(mName) || !Material.SetShader(Shader) || !Material.SetBaseColor(mBaseColor) || !Material.SetBlendMode(mBlendMode) || !Material.SetBaseColorTexturePath(mBaseColorTexturePath) || !Material.SetNormalMapTexturePath(mNormalMapTexturePath) || !Material.SetSpecularStrength(mSpecularStrength) || !Material.SetShininess(mShininess) || !Material.SetNormalStrength(mNormalStrength) || !Material.SetTwoSided(mTwoSided) || !Material.SetSpecularColor(mSpecularColor) || !Material.SetAmbientColor(mAmbientColor) || !Material.SetEmissiveColor(mEmissiveColor) || !Material.SetReflectionColor(mReflectionColor) || !Material.SetReflectionStrength(mReflectionStrength) || !Material.SetSpecularTexturePath(mSpecularTexturePath) || !Material.SetEmissiveTexturePath(mEmissiveTexturePath) || !Material.SetReflectionTexturePath(mReflectionTexturePath) || !Material.SetPhysicallyBasedSurface(mPhysicallyBasedSurface)) {
            Error = "Invalid material asset settings";

            return false;
        }

        return true;
    }

    /**
     * @brief 재질 이름과 비어 있지 않은 셰이더·텍스처 경로가 프로젝트 경계 안에 있는지 검증합니다.
     */
    bool Asset::FMaterialAssetData::ValidateReferences(const Asset::FAssetManager& Assets, Core::FString& Error) const {
        if (mName.empty() || mName.size() > 255 || mName.find('\0') != Core::FString::npos) {
            Error = "Invalid material asset name";

            return false;
        }

        for (const auto& Layer : mLandscapeLayers) {
            for (const Core::FString* Path : {&Layer.mAlbedoTexturePath, &Layer.mNormalTexturePath}) {
                if (Assets.ResolvePath(Core::FilePath::FromUtf8(*Path), Error).empty()) {
                    return false;
                }
            }
        }

        if (mMaterialGraph) {
            Asset::FMaterialGraphProgram Program{};
            Uint32 ErrorExpression{};

            return mMaterialGraph->Build(Program, Error, ErrorExpression);
        }

        for (const Core::FString* Reference : {&mLegacyShaderPath, &mBaseColorTexturePath, &mNormalMapTexturePath, &mSpecularTexturePath, &mEmissiveTexturePath, &mReflectionTexturePath, &mPhysicallyBasedSurface.mORMTexturePath, &mPhysicallyBasedSurface.mLayer.mMaskTexturePath, &mPhysicallyBasedSurface.mLayer.mColorTexturePath}) {
            if (!Reference->empty() && Assets.ResolvePath(Core::FilePath::FromUtf8(*Reference), Error).empty()) {
                return false;
            }
        }

        return true;
    }

}
