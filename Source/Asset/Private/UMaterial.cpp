/**
 * @file UMaterial.cpp
 * @brief 셰이더 참조·기본색·텍스처·양면 정책과 GPU 상수를 관리합니다.
 * @ingroup Asset
 */

#include "Core/Types.h"
#include "Asset/UMaterial.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/FilePath.h"
#include "Asset/FAssetManager.h"
#include "Asset/UTexture2D.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <unordered_set>
#include <utility>

namespace Asset {

    /**
     * @brief 머티리얼 경로 검증과 GPU 상수 표현의 내부 구현입니다.
     */
    namespace {
        /**
         * @brief 절대 경로와 상위 폴더 이동을 제외한 Content 상대 경로인지 검사합니다.
         * @param[in] Path 검사할 경로 문자열입니다.
         * @return 조건을 만족하면 true입니다.
         */
        bool IsContentPath(const Core::FString& Path) {
            if (Path.empty() || Path.find('\0') != Core::FString::npos || Path.find_first_of("\r\n#\"") != Core::FString::npos) {
                return false;
            }

            const std::filesystem::path File{Core::FilePath::FromUtf8(Path)};

            return Core::FilePath::GetContentMount(File) != Core::FilePath::EContentMount::Invalid;
        }
    }

    /**
     * @brief 전달된 설정과 기본값으로 UMaterial 객체를 생성합니다.
     */
    Asset::UMaterial::UMaterial()
		: mShader{RenderCore::UShader::GetDefault()} {
    }

    const Core::TArray<Asset::FLandscapeMaterialLayer>& Asset::UMaterial::GetLandscapeLayers() const {
        return mLandscapeLayers;
    }

    bool Asset::UMaterial::SetLandscapeLayers(Core::TArray<Asset::FLandscapeMaterialLayer> Layers) {
        // 일반 머티리얼은 목록이 비어 있고 Splat 머티리얼은 RGBA 네 레이어를 정의합니다.
        if (!Layers.empty() && Layers.size() != LandscapeLayerCount) {
            return false;
        }

        std::unordered_set<Core::FName, Core::FNameHash> LayerNames{};
        for (const auto& Layer : Layers) {
            if (Layer.mLayerName.IsNone() ||
                Layer.mLayerName.ToString().find('\0') != Core::FString::npos ||
                !IsContentPath(Layer.mAlbedoTexturePath) ||
                !IsContentPath(Layer.mNormalTexturePath) ||
                !std::isfinite(Layer.mTilesPerMeter) || Layer.mTilesPerMeter <= 0.0f ||
                !LayerNames.insert(Layer.mLayerName).second) {
                return false;
            }
        }

        mLandscapeLayers = std::move(Layers);
        mLandscapeLayerTextures = {};
        InvalidateTextureResolution();

        return true;
    }

    const Asset::UMaterial::FLandscapeLayerTextures& Asset::UMaterial::GetLandscapeLayerTextures() const {
        ResolveDeferredTextures();

        return mLandscapeLayerTextures;
    }

    /**
     * @brief 기본 소멸자이며, GPU 상수 버퍼는 ComPtr 멤버가 해제합니다.
     */
    Asset::UMaterial::~UMaterial() = default;

    const std::optional<Asset::FMaterialGraph>& Asset::UMaterial::GetMaterialGraph() const {
        const Asset::UMaterial* Source{GetGraphSource()};

        return Source == nullptr ? mMaterialGraph : Source->mMaterialGraph;
    }

    const Asset::FMaterialGraphProgram& Asset::UMaterial::GetMaterialGraphProgram() const {
        const Asset::UMaterial* Source{GetGraphSource()};

        return Source == nullptr ? mMaterialGraphProgram : Source->mMaterialGraphProgram;
    }

    Core::TStaticArray<FVector4, Asset::FMaterialGraph::MaxParameters> Asset::UMaterial::GetEffectiveGraphParameters() const {
        const Asset::FMaterialGraphProgram& Program{GetMaterialGraphProgram()};
        Core::TStaticArray<FVector4, Asset::FMaterialGraph::MaxParameters> Values{};

        for (Index_t Index{}; Index < Program.mParameters.size(); ++Index) {
            Values[Index] = Program.mParameters[Index].mDefaultValue;
        }

        ApplyGraphParameterOverrides(Program, Values);

        return Values;
    }

    Asset::UTexture2D* Asset::UMaterial::GetEffectiveGraphTexture(Index_t Slot, bool LoadNow) const {
        bool Pending{};
        return ResolveEffectiveGraphTexture(Slot, LoadNow, Pending);
    }

    Asset::UTexture2D* Asset::UMaterial::ResolveEffectiveGraphTexture(Index_t Slot, bool LoadNow, bool& Pending) const {
        const Asset::UMaterial* Source{GetGraphSource()};
        if (Source == nullptr || Slot >= Source->mMaterialGraphProgram.mTextures.size()) {
            return nullptr;
        }

        const auto& Binding{Source->mMaterialGraphProgram.mTextures[Slot]};
        Asset::UTexture2D* Override{Binding.mParameterId.IsValid() ? GetGraphTextureOverride(Binding.mParameterId, LoadNow, Pending) : nullptr};

        if (Override != nullptr && Binding.SupportsColorSpace(Override->IsSRGB())) {
            return Override;
        }

        if (Pending) {
            return nullptr;
        }

        Asset::UTexture2D* Texture{Source->ResolveGraphTexture(Source->mGraphTextures[Slot], LoadNow, Pending)};

        return Texture != nullptr && Binding.SupportsColorSpace(Texture->IsSRGB()) ? Texture : nullptr;
    }

    const Asset::UMaterial* Asset::UMaterial::GetGraphSource() const {
        return this;
    }

    Core::FRevision Asset::UMaterial::GetGraphOverridesRevision() const {
        return {};
    }

    void Asset::UMaterial::ApplyGraphParameterOverrides(const Asset::FMaterialGraphProgram&, std::span<FVector4>) const {
    }

    Asset::UTexture2D* Asset::UMaterial::GetGraphTextureOverride(const Core::FGuid&, bool, bool&) const {
        return nullptr;
    }

    bool Asset::UMaterial::SetMaterialGraph(const std::optional<Asset::FMaterialGraph>& Graph, Asset::FAssetManager& Assets, Core::FString& Error, Uint32& ErrorExpression, bool DeferTextures) {
        Asset::FMaterialGraphProgram Program{};
        decltype(mGraphTextures) Textures{};
        Error.clear();
        ErrorExpression = Asset::FMaterialGraph::OutputId;

        if (GetGraphSource() != this) {
            Error = "A Material Instance uses its parent's graph.";

            return false;
        }

        if (Graph) {
            if (!Graph->Build(Program, Error, ErrorExpression)) {
                return false;
            }

            for (Index_t Index{}; Index < Program.mTextures.size(); ++Index) {
                const Asset::FMaterialGraphTexture& Sample{Program.mTextures[Index]};
                const Core::FGuid& Guid{Sample.mGuid};
                Textures[Index].mGuid = Guid;

                if (Sample.mRequiresTexture && !Guid.IsValid()) {
                    ErrorExpression = Sample.mExpression;
                    Error = "Assign a texture to this Texture Object.";

                    return false;
                }

                if (Guid.IsValid() && !DeferTextures) {
                    Asset::UTexture2D* Texture{Assets.LoadTextureByGuid(Guid, Error)};

                    if (Texture == nullptr) {
                        ErrorExpression = Sample.mExpression;
                        Error = "Cannot resolve graph texture " + Guid.ToString() + ": " + Error;

                        return false;
                    }

                    const bool NeedsSRGB{Sample.mSamplerType == Asset::EMaterialSamplerType::Color};
                    if (!Sample.SupportsColorSpace(Texture->IsSRGB())) {
                        ErrorExpression = Sample.mExpression;
                        Error = NeedsSRGB ? "The Color sampler requires an sRGB texture." : "This sampler type requires a linear texture.";

                        return false;
                    }

                    Textures[Index].mObject = Texture;
                }
            }
        }

        const Asset::EBlendMode PreviousBlendMode{GetBlendMode()};
        mMaterialGraph = Graph;
        mMaterialGraphProgram = std::move(Program);
        mGraphTextures = std::move(Textures);
        mGraphRevision = Core::FRevision::Next();

        if (PreviousBlendMode != GetBlendMode()) {
            MarkBlendModeChanged();
        }

        return true;
    }

    void Asset::UMaterial::BindMaterialGraph(ID3D11DeviceContext* Context, ID3D11ShaderResourceView* DefaultTexture, ID3D11SamplerState* DefaultSampler, ID3D11SamplerState* ClampSampler) const {
        const Asset::UMaterial* Source{GetGraphSource()};
        if (Source == nullptr) {
            return;
        }

        Core::TStaticArray<ID3D11ShaderResourceView*, Asset::FMaterialGraph::MaxTextures> Views{};
        Core::TStaticArray<ID3D11SamplerState*, Asset::FMaterialGraph::MaxTextures + 1> Samplers{};
        Samplers[0] = ClampSampler;

        for (Index_t Index{}; Index < Source->mMaterialGraphProgram.mTextures.size(); ++Index) {
            Asset::UTexture2D* Texture{GetEffectiveGraphTexture(Index)};
            Views[Index] = Texture != nullptr ? Texture->GetShaderResourceView() : DefaultTexture;
            ID3D11SamplerState* Sampler{Texture != nullptr ? Texture->GetMaterialSampler() : nullptr};
            Samplers[Index + 1] = Sampler != nullptr ? Sampler : DefaultSampler;
        }

        Context->PSSetShaderResources(Asset::FMaterialGraph::TextureSlot, static_cast<UINT>(Views.size()), Views.data());
        Context->PSSetSamplers(Asset::FMaterialGraph::ClampSamplerSlot, static_cast<UINT>(Samplers.size()), Samplers.data());

        if (Source->mMaterialGraphProgram.mParameters.empty()) {
            decltype(mGraphParameters)::Unbind(Context, RenderCore::EShaderStage::Pixel, Asset::FMaterialGraph::ParameterSlot);
        } else {
            mGraphParameters.Bind(Context, RenderCore::EShaderStage::Pixel, Asset::FMaterialGraph::ParameterSlot);
        }
    }

    /**
     * @brief 머티리얼의 셰이더 객체 참조를 반환합니다.
     */
    const CoreUObject::TObjectRef<RenderCore::UShader>& Asset::UMaterial::GetShader() const {
        return mShader;
    }

    /**
     * @brief 머티리얼의 셰이더 객체 참조를 설정합니다.
     */
    bool Asset::UMaterial::SetShader(const CoreUObject::TObjectRef<RenderCore::UShader>& Shader) {
        if (!Shader.GetGuid().IsValid()) {
            return false;
        }

        mShader = Shader;

        return true;
    }

    bool Asset::UMaterial::ResolveShader(Asset::FAssetManager& Assets, Core::FString& Error) {
        return Assets.ResolveReference(mShader, Error) && mShader != nullptr;
    }

    /**
     * @brief 머티리얼 기본 RGBA 색상을 반환합니다.
     */
    const FVector4& Asset::UMaterial::GetBaseColor() const {
        return mBaseColor;
    }

    /**
     * @brief 머티리얼 기본 RGBA 색상을 설정합니다.
     */
    bool Asset::UMaterial::SetBaseColor(const FVector4& Color) {
        const auto Values{Color.ToArray()};

        if (!std::all_of(Values.begin(), Values.end(), [](float Value) {
            return std::isfinite(Value) && Value >= 0.0f && Value <= 1.0f;
        })) {
            return false;
        }

        const Asset::EBlendMode PreviousBlendMode{GetBlendMode()};

        if (mBaseColor != Color) {
            if (mBaseColor.w != Color.w && mBlendMode != Asset::EBlendMode::Additive) {
                mBlendMode = Color.w == 1.0f ? Asset::EBlendMode::Opaque : Asset::EBlendMode::Translucent;
            }

            mBaseColor = Color;
            mConstantsDirty = true;
        }

        if (PreviousBlendMode != GetBlendMode()) {
            MarkBlendModeChanged();
        }

        return true;
    }

    Asset::EBlendMode Asset::UMaterial::GetBlendMode() const {
        if (GetMaterialGraph()) {
            return Asset::EBlendMode::Opaque;
        }

        return mBlendMode == Asset::EBlendMode::Opaque && mBaseColor.w != 1.0f ? Asset::EBlendMode::Translucent : mBlendMode;
    }

    bool Asset::UMaterial::SetBlendMode(Asset::EBlendMode BlendMode) {
        if (BlendMode != Asset::EBlendMode::Opaque && BlendMode != Asset::EBlendMode::Translucent && BlendMode != Asset::EBlendMode::Additive) {
            return false;
        }

        const Asset::EBlendMode PreviousBlendMode{GetBlendMode()};
        mBlendMode = BlendMode == Asset::EBlendMode::Opaque && mBaseColor.w != 1.0f ? Asset::EBlendMode::Translucent : BlendMode;

        if (PreviousBlendMode != GetBlendMode()) {
            MarkBlendModeChanged();
        }

        return true;
    }

    Core::FRevision Asset::UMaterial::GetBlendModeRevision() const {
        return mBlendModeRevision;
    }

    namespace {
        /**
         * @brief 어느 머티리얼이든 마지막으로 블렌드 방식이 바뀐 리비전입니다. 렌더링은 한 스레드에서만 읽고 씁니다.
         */
        Core::FRevision GLatestBlendModeRevision{};
    }

    Core::FRevision Asset::UMaterial::GetLatestBlendModeRevision() {
        return GLatestBlendModeRevision;
    }

    void Asset::UMaterial::MarkBlendModeChanged() {
        mBlendModeRevision = Core::FRevision::Next();
        GLatestBlendModeRevision = mBlendModeRevision;
    }

    /**
     * @brief Content 기준 기본색 텍스처 경로를 반환합니다.
     */
    const Core::FString& Asset::UMaterial::GetBaseColorTexturePath() const {
        return mBaseColorTexturePath;
    }

    /**
     * @brief Content 기준 기본색 텍스처 경로를 설정합니다.
     */
    bool Asset::UMaterial::SetBaseColorTexturePath(const Core::FString& Path) {
        if (!Path.empty() && !IsContentPath(Path)) {
            return false;
        }

        if (mBaseColorTexturePath != Path) {
            mBaseColorTexturePath = Path;
            mBaseColorTexture = nullptr;
            InvalidateTextureResolution();
        }

        return true;
    }

    /**
     * @brief 머티리얼이 양면 렌더링을 사용하는지 반환합니다.
     */
    bool Asset::UMaterial::IsTwoSided() const {
        const auto& Graph{GetMaterialGraph()};

        return Graph ? Graph->mTwoSided : mTwoSided;
    }

    /**
     * @brief 메시 양면 렌더링 여부를 설정합니다.
     */
    bool Asset::UMaterial::SetTwoSided(bool TwoSided) {
        mTwoSided = TwoSided;

        if (mMaterialGraph) {
            mMaterialGraph->mTwoSided = TwoSided;
        }

        return true;
    }

    /**
     * @brief 기본색 텍스처의 비소유 주소를 반환합니다.
     */
    Asset::UTexture2D* Asset::UMaterial::GetBaseColorTexture() const {
        ResolveDeferredTextures();

        return mBaseColorTexture;
    }

    bool Asset::UMaterial::AreTexturesReady() const {
        if (GetMaterialGraph()) {
            bool Ready{true};
            for (Index_t Slot{}; Slot < GetMaterialGraphProgram().mTextures.size(); ++Slot) {
                bool Pending{};
                ResolveEffectiveGraphTexture(Slot, false, Pending);
                Ready &= !Pending;
            }
            return Ready;
        }

        ResolveDeferredTextures();

        return mTextureDependenciesResolved;
    }

    void Asset::UMaterial::DeferTextureResolution(Asset::FAssetManager& Assets) {
        mTextureAssets = std::shared_ptr<Asset::FAssetManager>{Assets.mLifetime, &Assets};

        if (!GetMaterialGraph()) {
            InvalidateTextureResolution();
        }
    }

    void Asset::UMaterial::InvalidateTextureResolution() {
        CancelTextureRequests();
        mTextureDependenciesResolved = false;
        mTextureResolutionFailed = false;
        mTextureLoadAttempt = {};
    }

    void Asset::UMaterial::CancelTextureRequests() const {
        for (auto& Request : mPendingTextures) {
            if (Request != nullptr) {
                Request->Cancel();
                Request.reset();
            }
        }
    }

    void Asset::UMaterial::ResolveDeferredTextures() const {
        if (mTextureDependenciesResolved && !mTextureResolutionFailed) {
            return;
        }

        const auto Assets{mTextureAssets.lock()};

        if (Assets == nullptr) {
            return;
        }

        if (mTextureLoadAttempt != Assets->mAssetRevision) {
            CancelTextureRequests();
            mTextureLoadAttempt = Assets->mAssetRevision;
            mTextureDependenciesResolved = false;
            mTextureResolutionFailed = false;
        } else if (mTextureDependenciesResolved) {
            return;
        }

        const auto& Surface{mPhysicallyBasedSurface};
        const auto& WorldLayer{Surface.mLayer};
        const bool UseLayer{Surface.mEnabled && !WorldLayer.mMaskTexturePath.empty()};
        const Core::TStaticArray<const Core::FString*, 8> Paths{&mBaseColorTexturePath, &mNormalMapTexturePath, &mSpecularTexturePath, &mEmissiveTexturePath, &mReflectionTexturePath, Surface.mEnabled ? &Surface.mORMTexturePath : nullptr, UseLayer ? &WorldLayer.mMaskTexturePath : nullptr, UseLayer && !WorldLayer.mConstantColor ? &WorldLayer.mColorTexturePath : nullptr};
        const Core::TStaticArray<CoreUObject::TObjectRef<Asset::UTexture2D>*, 8> Textures{&mBaseColorTexture, &mNormalMapTexture, &mSpecularTexture, &mEmissiveTexture, &mReflectionTexture, &mORMTexture, &mLayerMaskTexture, &mLayerColorTexture};
        Core::FString Error{};
        bool Complete{true};

        const auto ResolveSlot{[&](Index_t Slot, const Core::FString& Path, bool Linear, CoreUObject::TObjectRef<Asset::UTexture2D>& Texture) {
            if (Path.empty() || Texture != nullptr) {
                return;
            }

            auto& Request{mPendingTextures[Slot]};

            if (Request == nullptr || Request->IsCanceled()) {
                Request = Assets->RequestAsyncAsset(Path, Asset::UTexture2D::StaticClass(), {}, Linear, true);
            }

            if (!Request->IsComplete()) {
                Complete = false;
            } else if (auto* Object{Request->GetAsset()}) {
                Texture = static_cast<Asset::UTexture2D*>(Object);
                mConstantsDirty = true;
                Request.reset();
            } else if (Error.empty()) {
                Error = "Cannot load '" + Path + "': " + Request->GetError();
            }
        }};

        for (Index_t Slot{}; Slot < Paths.size(); ++Slot) {
            if (Paths[Slot] != nullptr) {
                ResolveSlot(Slot, *Paths[Slot], Slot == 1 || Slot == 5 || Slot == 6, *Textures[Slot]);
            }
        }

        for (Index_t Index{}; Index < mLandscapeLayers.size(); ++Index) {
            const auto& Layer{mLandscapeLayers[Index]};
            ResolveSlot(Paths.size() + Index, Layer.mAlbedoTexturePath, false, mLandscapeLayerTextures[Index]);
            ResolveSlot(Paths.size() + LandscapeLayerCount + Index, Layer.mNormalTexturePath, true, mLandscapeLayerTextures[LandscapeLayerCount + Index]);
        }

        mTextureDependenciesResolved = Complete;
        mTextureResolutionFailed = Complete && !Error.empty();

        if (mTextureResolutionFailed) {
            Core::ErrorHandler::Report("Material", "Cannot load textures for '" + GetName() + "': " + Error, Core::ErrorHandler::EErrorLevel::Warning);
        }
    }

    Asset::UTexture2D* Asset::UMaterial::ResolveGraphTexture(const Asset::UMaterial::FTextureReference& Reference, bool LoadNow, bool& Pending) const {
        auto* Object{Reference.mObject.Get()};

        if (Object != nullptr && !LoadNow) {
            return Object;
        }

        if (!Reference.mGuid.IsValid()) {
            return Object;
        }

        const auto Assets{mTextureAssets.lock()};

        if (Assets == nullptr) {
            return Object;
        }

        if (Reference.mPending != nullptr && (LoadNow || Reference.mPending->IsCanceled() || Reference.mLastAttempt != Assets->mAssetRevision)) {
            Reference.mPending->Cancel();
            Reference.mPending.reset();
            Reference.mLastAttempt = {};
        }

        Core::FString Error{};
        Asset::UTexture2D* Texture{};

        if (LoadNow) {
            Texture = Assets->LoadTextureByGuid(Reference.mGuid, Error);
        } else {
            if (Reference.mPending == nullptr && Reference.mLastAttempt != Assets->mAssetRevision) {
                Reference.mLastAttempt = Assets->mAssetRevision;
                Reference.mPending = Assets->RequestAsyncTexture(Reference.mGuid);
            }

            if (Reference.mPending == nullptr) {
                return nullptr;
            }

            if (!Reference.mPending->IsComplete()) {
                Pending = true;

                return nullptr;
            }

            Texture = static_cast<Asset::UTexture2D*>(Reference.mPending->GetAsset());
            Error = Reference.mPending->GetError();
            Reference.mPending.reset();
        }

        if (Texture != nullptr && Texture->GetGuid() == Reference.mGuid) {
            Reference.mObject = Texture;

            return Texture;
        }

        Core::ErrorHandler::Report("Material", "Cannot load texture " + Reference.mGuid.ToString() + " for '" + GetName() + "': " + (Error.empty() ? "Asset identity does not match" : Error), Core::ErrorHandler::EErrorLevel::Warning);

        return nullptr;
    }

    /**
     * @brief 저장된 텍스처 경로를 에셋 관리자에서 해석하고 렌더 상태를 갱신합니다.
     */
    bool Asset::UMaterial::ResolveTexture(Asset::FAssetManager& Assets, Core::FString& Error) const {
        Error.clear();

        if (GetMaterialGraph()) {
            for (Index_t Slot{}; Slot < GetMaterialGraphProgram().mTextures.size(); ++Slot) {
                GetEffectiveGraphTexture(Slot, true);
            }

            mTextureDependenciesResolved = true;

            return true;
        }

        Asset::UTexture2D* BaseTexture{mBaseColorTexturePath.empty() ? nullptr : Assets.LoadTexture(Core::FilePath::FromUtf8(mBaseColorTexturePath), Error)};

        if (!mBaseColorTexturePath.empty() && BaseTexture == nullptr) {
            return false;
        }

        Asset::UTexture2D* NormalTexture{mNormalMapTexturePath.empty() ? nullptr : Assets.LoadNormalMap(Core::FilePath::FromUtf8(mNormalMapTexturePath), Error)};

        if (!mNormalMapTexturePath.empty() && NormalTexture == nullptr) {
            return false;
        }

        Asset::UTexture2D* SpecularTexture{mSpecularTexturePath.empty() ? nullptr : Assets.LoadTexture(Core::FilePath::FromUtf8(mSpecularTexturePath), Error)};

        if (!mSpecularTexturePath.empty() && SpecularTexture == nullptr) {
            return false;
        }

        Asset::UTexture2D* EmissiveTexture{mEmissiveTexturePath.empty() ? nullptr : Assets.LoadTexture(Core::FilePath::FromUtf8(mEmissiveTexturePath), Error)};

        if (!mEmissiveTexturePath.empty() && EmissiveTexture == nullptr) {
            return false;
        }

        Asset::UTexture2D* ReflectionTexture{mReflectionTexturePath.empty() ? nullptr : Assets.LoadTexture(Core::FilePath::FromUtf8(mReflectionTexturePath), Error)};

        if (!mReflectionTexturePath.empty() && ReflectionTexture == nullptr) {
            return false;
        }

        Asset::UTexture2D* ORMTexture{};
        if (mPhysicallyBasedSurface.mEnabled && !mPhysicallyBasedSurface.mORMTexturePath.empty()) {
            ORMTexture = Assets.LoadNormalMap(Core::FilePath::FromUtf8(mPhysicallyBasedSurface.mORMTexturePath), Error);
            if (ORMTexture == nullptr) {
                return false;
            }
        }

        Asset::UTexture2D* LayerMaskTexture{};
        Asset::UTexture2D* LayerColorTexture{};
        const auto& WorldLayer{mPhysicallyBasedSurface.mLayer};
        if (mPhysicallyBasedSurface.mEnabled && !WorldLayer.mMaskTexturePath.empty()) {
            LayerMaskTexture = Assets.LoadNormalMap(Core::FilePath::FromUtf8(WorldLayer.mMaskTexturePath), Error);
            if (LayerMaskTexture == nullptr) {
                return false;
            }

            if (!WorldLayer.mConstantColor && !WorldLayer.mColorTexturePath.empty()) {
                LayerColorTexture = Assets.LoadTexture(Core::FilePath::FromUtf8(WorldLayer.mColorTexturePath), Error);
                if (LayerColorTexture == nullptr) {
                    return false;
                }
            }
        }

        FLandscapeLayerTextures LandscapeTextures{};
        for (Index_t LayerIndex{}; LayerIndex < mLandscapeLayers.size(); ++LayerIndex) {
            const auto& Layer{mLandscapeLayers[LayerIndex]};
            auto* Albedo{Assets.LoadTexture(Core::FilePath::FromUtf8(Layer.mAlbedoTexturePath), Error)};
            if (Albedo == nullptr) {
                return false;
            }

            auto* Normal{Assets.LoadNormalMap(Core::FilePath::FromUtf8(Layer.mNormalTexturePath), Error)};
            if (Normal == nullptr) {
                return false;
            }

            LandscapeTextures[LayerIndex] = Albedo;
            LandscapeTextures[LandscapeLayerCount + LayerIndex] = Normal;
        }

        mSpecularTexture = SpecularTexture;
        mEmissiveTexture = EmissiveTexture;
        mReflectionTexture = ReflectionTexture;
        mORMTexture = ORMTexture;
        mLayerMaskTexture = LayerMaskTexture;
        mLayerColorTexture = LayerColorTexture;
        mConstantsDirty = true;

        mBaseColorTexture = BaseTexture;
        mNormalMapTexture = NormalTexture;
        mLandscapeLayerTextures = std::move(LandscapeTextures);
        CancelTextureRequests();
        mTextureDependenciesResolved = true;
        mTextureResolutionFailed = false;

        return true;
    }

    /**
     * @brief 필요한 GPU 자원을 생성하거나 변경된 상수를 업로드합니다.
     */
    bool Asset::UMaterial::CreateResources(ID3D11Device* Device, ID3D11DeviceContext* Context, float RequestedTexturePixels) {
        if (Device == nullptr || Context == nullptr) {
            return false;
        }

        const Asset::UMaterial* Source{GetGraphSource()};
        if (Source != this && (Source == nullptr || !Source->mMaterialGraph)) {
            return false;
        }

        if (Source->mMaterialGraph) {
            for (Index_t Slot{}; Slot < Source->mMaterialGraphProgram.mTextures.size(); ++Slot) {
                Asset::UTexture2D* Texture{GetEffectiveGraphTexture(Slot)};
                if (Texture != nullptr && (!Texture->CreateResources(Device, RequestedTexturePixels) || Texture->GetShaderResourceView() == nullptr || !Texture->CreateMaterialSampler(Device))) {
                    return false;
                }
            }

            if (!Source->mMaterialGraphProgram.mParameters.empty()) {
                const bool Created{mGraphParameters.IsCreated()};
                Core::FString Error{};

                if (!mGraphParameters.Create(Device, Error)) {
                    return false;
                }

                const Core::FRevision OverridesRevision{GetGraphOverridesRevision()};
                if (!Created || mUploadedGraphRevision != Source->mGraphRevision || mUploadedOverridesRevision != OverridesRevision) {
                    const auto Parameters{GetEffectiveGraphParameters()};
                    Core::TStaticArray<float, Asset::FMaterialGraph::MaxParameters * 4> Values{};
                    for (Index_t Index{}; Index < Source->mMaterialGraphProgram.mParameters.size(); ++Index) {
                        const auto Value{Parameters[Index].ToArray()};
                        std::copy(Value.begin(), Value.end(), Values.begin() + Index * 4);
                    }

                    mGraphParameters.Update(Context, Values);
                    mUploadedGraphRevision = Source->mGraphRevision;
                    mUploadedOverridesRevision = OverridesRevision;
                }
            }
        } else {
            ResolveDeferredTextures();

            if ((mBaseColorTexture != nullptr && !mBaseColorTexture->CreateResources(Device, RequestedTexturePixels)) || (mNormalMapTexture != nullptr && !mNormalMapTexture->CreateResources(Device, RequestedTexturePixels))) {
                return false;
            }

            const Core::TStaticArray<Asset::UTexture2D*, 6> Textures{mSpecularTexture, mEmissiveTexture, mReflectionTexture, mORMTexture, mLayerMaskTexture, mLayerColorTexture};
            for (auto* Texture : Textures) {
                if (Texture != nullptr && !Texture->CreateResources(Device, RequestedTexturePixels)) {
                    return false;
                }
            }
        }

        if (!mMaterialGraph && !mLandscapeLayers.empty()) {
            for (const auto& Texture : mLandscapeLayerTextures) {
                if (Texture == nullptr || !Texture->CreateResources(Device, RequestedTexturePixels) || Texture->GetShaderResourceView() == nullptr) {
                    return false;
                }
            }
        }

        const float ORMStatus{mORMTexture != nullptr ? 1.0f : mPhysicallyBasedSurface.mORMTexturePath.empty() ? 0.0f : -1.0f};
        const auto& Layer{mPhysicallyBasedSurface.mLayer};
        float LayerColorSource{};
        if (mLayerMaskTexture != nullptr) {
            if (Layer.mConstantColor) {
                LayerColorSource = 3.0f;
            } else if (mLayerColorTexture != nullptr) {
                LayerColorSource = 2.0f;
            } else if (Layer.mColorTexturePath.empty()) {
                LayerColorSource = 1.0f;
            }
        }

        const Core::TStaticArray<float, 40> Color{
            mBaseColor.x, mBaseColor.y, mBaseColor.z, mBaseColor.w,
            mSpecularStrength, mShininess, mNormalStrength, mReflectionStrength,
            mSpecularColor.x, mSpecularColor.y, mSpecularColor.z, mSpecularColor.w,
            mAmbientColor.x, mAmbientColor.y, mAmbientColor.z, mAmbientColor.w,
            mEmissiveColor.x, mEmissiveColor.y, mEmissiveColor.z, mEmissiveColor.w,
            mReflectionColor.x, mReflectionColor.y, mReflectionColor.z, mReflectionColor.w,
            mSpecularTexture != nullptr ? 1.0f : 0.0f, mEmissiveTexture != nullptr ? 1.0f : 0.0f, mReflectionTexture != nullptr ? 1.0f : 0.0f, ORMStatus,
            mPhysicallyBasedSurface.mRoughness, mPhysicallyBasedSurface.mMetallic, mPhysicallyBasedSurface.mOcclusionStrength, mPhysicallyBasedSurface.mUVScale,
            Layer.mColor.x, Layer.mColor.y, Layer.mColor.z, LayerColorSource,
            Layer.mTilesPerMeter, Layer.mMaskStrength, static_cast<float>(Layer.mMaskChannel), Layer.mRoughnessScale,
        };

        const bool Created{mConstantBuffer.IsCreated()};
        Core::FString Error{};

        if (!mConstantBuffer.Create(Device, Error)) {
            return false;
        }

        if (!Created || mConstantsDirty) {
            mConstantBuffer.Update(Context, Color);
        }

        mConstantsDirty = false;

        return true;
    }

    /**
     * @brief 소유한 GPU 자원을 해제합니다.
     */
    void Asset::UMaterial::ReleaseResources() {
        mConstantBuffer.Reset();
        mGraphParameters.Reset();
        mConstantsDirty = true;
    }

    /**
     * @brief GPU 상수 버퍼를 지정한 셰이더 단계에 연결합니다.
     */
    void Asset::UMaterial::BindConstants(ID3D11DeviceContext* Context, RenderCore::EShaderStage Stages, Index_t Slot) const {
        mConstantBuffer.Bind(Context, Stages, Slot);
    }

    /**
     * @brief Content 상대 노멀 맵 텍스처 경로를 반환합니다.
     */
    const Core::FString& Asset::UMaterial::GetNormalMapTexturePath() const {
        return mNormalMapTexturePath;
    }

    /**
     * @brief Content 상대 노멀 맵 경로를 변경하고 해석된 참조를 초기화합니다.
     */
    bool Asset::UMaterial::SetNormalMapTexturePath(const Core::FString& Path) {
        if (!Path.empty() && !IsContentPath(Path)) {
            return false;
        }

        if (mNormalMapTexturePath != Path) {
            mNormalMapTexturePath = Path;
            mNormalMapTexture = nullptr;
            InvalidateTextureResolution();
        }

        return true;
    }

    /**
     * @brief 해석된 노멀 맵 텍스처를 조회합니다.
     */
    Asset::UTexture2D* Asset::UMaterial::GetNormalMapTexture() const {
        ResolveDeferredTextures();

        return mNormalMapTexture;
    }

    /**
     * @brief 정반사 성분의 밝기 배율을 반환합니다.
     */
    float Asset::UMaterial::GetSpecularStrength() const {
        return mSpecularStrength;
    }

    /**
     * @brief 정반사 성분의 밝기 배율을 검증하고 변경합니다.
     */
    bool Asset::UMaterial::SetSpecularStrength(float Strength) {
        if (!std::isfinite(Strength) || Strength < 0.0f || Strength > 1.0f) {
            return false;
        }

        mSpecularStrength = Strength;
        mConstantsDirty = true;

        return true;
    }

    /**
     * @brief 정반사 하이라이트의 지수를 반환합니다.
     */
    float Asset::UMaterial::GetShininess() const {
        return mShininess;
    }

    /**
     * @brief 정반사 하이라이트의 지수를 검증하고 변경합니다.
     */
    bool Asset::UMaterial::SetShininess(float Shininess) {
        if (!std::isfinite(Shininess) || Shininess < 1.0f || Shininess > 1024.0f) {
            return false;
        }

        mShininess = Shininess;
        mConstantsDirty = true;

        return true;
    }

    /**
     * @brief 노멀 맵의 접선 공간 XY 성분 배율을 반환합니다.
     */
    float Asset::UMaterial::GetNormalStrength() const {
        return mNormalStrength;
    }

    /**
     * @brief 노멀 맵의 접선 공간 XY 성분 배율을 검증하고 변경합니다.
     */
    bool Asset::UMaterial::SetNormalStrength(float Strength) {
        if (!std::isfinite(Strength) || Strength < 0.0f || Strength > 8.0f) {
            return false;
        }

        mNormalStrength = Strength;
        mConstantsDirty = true;

        return true;
    }

    /**
     * @brief 정반사 색상 값을 반환합니다.
     */
    const FVector4& Asset::UMaterial::GetSpecularColor() const {
        return mSpecularColor;
    }

    /**
     * @brief 정반사 색상 값을 검증해 적용하고 렌더 상태를 갱신합니다.
     */
    bool Asset::UMaterial::SetSpecularColor(const FVector4& Color) {
        if (!Color.IsFinite() || Color.x < 0.0f || Color.y < 0.0f || Color.z < 0.0f || Color.w < 0.0f || Color.w > 1.0f) {
            return false;
        }

        mSpecularColor = Color;
        mConstantsDirty = true;

        return true;
    }

    /**
     * @brief 주변광 색상 값을 반환합니다.
     */
    const FVector4& Asset::UMaterial::GetAmbientColor() const {
        return mAmbientColor;
    }

    /**
     * @brief 주변광 색상 값을 검증해 적용하고 렌더 상태를 갱신합니다.
     */
    bool Asset::UMaterial::SetAmbientColor(const FVector4& Color) {
        if (!Color.IsFinite() || Color.x < 0.0f || Color.y < 0.0f || Color.z < 0.0f || Color.w < 0.0f || Color.w > 1.0f) {
            return false;
        }

        mAmbientColor = Color;
        mConstantsDirty = true;

        return true;
    }

    /**
     * @brief 자체 발광 색상 값을 반환합니다.
     */
    const FVector4& Asset::UMaterial::GetEmissiveColor() const {
        return mEmissiveColor;
    }

    /**
     * @brief 자체 발광 색상 값을 검증해 적용하고 렌더 상태를 갱신합니다.
     */
    bool Asset::UMaterial::SetEmissiveColor(const FVector4& Color) {
        if (!Color.IsFinite() || Color.x < 0.0f || Color.y < 0.0f || Color.z < 0.0f || Color.w < 0.0f || Color.w > 1.0f) {
            return false;
        }

        mEmissiveColor = Color;
        mConstantsDirty = true;

        return true;
    }

    /**
     * @brief 환경 반사 색상 값을 반환합니다.
     */
    const FVector4& Asset::UMaterial::GetReflectionColor() const {
        return mReflectionColor;
    }

    /**
     * @brief 환경 반사 색상 값을 검증해 적용하고 렌더 상태를 갱신합니다.
     */
    bool Asset::UMaterial::SetReflectionColor(const FVector4& Color) {
        if (!Color.IsFinite() || Color.x < 0.0f || Color.y < 0.0f || Color.z < 0.0f || Color.w < 0.0f || Color.w > 1.0f) {
            return false;
        }

        mReflectionColor = Color;
        mConstantsDirty = true;

        return true;
    }

    /**
     * @brief 환경 반사 세기 값을 반환합니다.
     */
    float Asset::UMaterial::GetReflectionStrength() const {
        return mReflectionStrength;
    }

    /**
     * @brief 환경 반사 세기 값을 검증해 적용하고 렌더 상태를 갱신합니다.
     */
    bool Asset::UMaterial::SetReflectionStrength(float Strength) {
        if (!std::isfinite(Strength) || Strength < 0.0f || Strength > 1.0f) {
            return false;
        }

        mReflectionStrength = Strength;
        mConstantsDirty = true;

        return true;
    }

    /**
     * @brief 정반사 텍스처의 프로젝트 상대 경로 값을 반환합니다.
     */
    const Core::FString& Asset::UMaterial::GetSpecularTexturePath() const {
        return mSpecularTexturePath;
    }

    /**
     * @brief 정반사 텍스처의 프로젝트 상대 경로 값을 검증해 적용하고 렌더 상태를 갱신합니다.
     */
    bool Asset::UMaterial::SetSpecularTexturePath(const Core::FString& Path) {
        if (!Path.empty() && !IsContentPath(Path)) {
            return false;
        }

        if (mSpecularTexturePath != Path) {
            mSpecularTexturePath = Path;
            mSpecularTexture = nullptr;
            mConstantsDirty = true;
            InvalidateTextureResolution();
        }

        return true;
    }

    /**
     * @brief 정반사 텍스처 값을 반환합니다.
     */
    Asset::UTexture2D* Asset::UMaterial::GetSpecularTexture() const {
        ResolveDeferredTextures();

        return mSpecularTexture;
    }

    /**
     * @brief 자체 발광 텍스처의 프로젝트 상대 경로 값을 반환합니다.
     */
    const Core::FString& Asset::UMaterial::GetEmissiveTexturePath() const {
        return mEmissiveTexturePath;
    }

    /**
     * @brief 자체 발광 텍스처의 프로젝트 상대 경로 값을 검증해 적용하고 렌더 상태를 갱신합니다.
     */
    bool Asset::UMaterial::SetEmissiveTexturePath(const Core::FString& Path) {
        if (!Path.empty() && !IsContentPath(Path)) {
            return false;
        }

        if (mEmissiveTexturePath != Path) {
            mEmissiveTexturePath = Path;
            mEmissiveTexture = nullptr;
            mConstantsDirty = true;
            InvalidateTextureResolution();
        }

        return true;
    }

    /**
     * @brief 자체 발광 텍스처 값을 반환합니다.
     */
    Asset::UTexture2D* Asset::UMaterial::GetEmissiveTexture() const {
        ResolveDeferredTextures();

        return mEmissiveTexture;
    }

    /**
     * @brief 환경 반사 텍스처의 프로젝트 상대 경로 값을 반환합니다.
     */
    const Core::FString& Asset::UMaterial::GetReflectionTexturePath() const {
        return mReflectionTexturePath;
    }

    /**
     * @brief 환경 반사 텍스처의 프로젝트 상대 경로 값을 검증해 적용하고 렌더 상태를 갱신합니다.
     */
    bool Asset::UMaterial::SetReflectionTexturePath(const Core::FString& Path) {
        if (!Path.empty() && !IsContentPath(Path)) {
            return false;
        }

        if (mReflectionTexturePath != Path) {
            mReflectionTexturePath = Path;
            mReflectionTexture = nullptr;
            mConstantsDirty = true;
            InvalidateTextureResolution();
        }

        return true;
    }

    /**
     * @brief 환경 반사 텍스처 값을 반환합니다.
     */
    Asset::UTexture2D* Asset::UMaterial::GetReflectionTexture() const {
        ResolveDeferredTextures();

        return mReflectionTexture;
    }

    const Asset::FPhysicallyBasedSurface& Asset::UMaterial::GetPhysicallyBasedSurface() const {
        return mPhysicallyBasedSurface;
    }

    bool Asset::UMaterial::SetPhysicallyBasedSurface(Asset::FPhysicallyBasedSurface Surface) {
        if (!std::isfinite(Surface.mRoughness) || Surface.mRoughness < 0.0f || Surface.mRoughness > 8.0f || !std::isfinite(Surface.mMetallic) || Surface.mMetallic < 0.0f || Surface.mMetallic > 8.0f || !std::isfinite(Surface.mOcclusionStrength) || Surface.mOcclusionStrength < 0.0f || Surface.mOcclusionStrength > 1.0f || !std::isfinite(Surface.mUVScale) || Surface.mUVScale <= 0.0f || (!Surface.mORMTexturePath.empty() && !IsContentPath(Surface.mORMTexturePath))) {
            return false;
        }

        const auto& Layer{Surface.mLayer};
        if (!Layer.mColor.IsFinite() || Layer.mColor.x < 0.0f || Layer.mColor.y < 0.0f || Layer.mColor.z < 0.0f || !std::isfinite(Layer.mRoughnessScale) || Layer.mRoughnessScale < 0.0f || Layer.mRoughnessScale > 8.0f || !std::isfinite(Layer.mTilesPerMeter) || Layer.mTilesPerMeter <= 0.0f || !std::isfinite(Layer.mMaskStrength) || Layer.mMaskStrength < 0.0f || Layer.mMaskChannel > 3 || (!Layer.mMaskTexturePath.empty() && !IsContentPath(Layer.mMaskTexturePath)) || (!Layer.mColorTexturePath.empty() && !IsContentPath(Layer.mColorTexturePath))) {
            return false;
        }

        if (mPhysicallyBasedSurface == Surface) {
            return true;
        }

        const auto& PreviousLayer{mPhysicallyBasedSurface.mLayer};
        const bool ModeChanged{mPhysicallyBasedSurface.mEnabled != Surface.mEnabled};
        const bool ORMChanged{ModeChanged || mPhysicallyBasedSurface.mORMTexturePath != Surface.mORMTexturePath};
        const bool LayerMaskChanged{ModeChanged || PreviousLayer.mMaskTexturePath != Layer.mMaskTexturePath};
        const bool LayerColorChanged{LayerMaskChanged || PreviousLayer.mColorTexturePath != Layer.mColorTexturePath || PreviousLayer.mConstantColor != Layer.mConstantColor};
        if (ORMChanged || LayerMaskChanged || LayerColorChanged) {
            if (ORMChanged) {
                mORMTexture = nullptr;
            }
            if (LayerMaskChanged) {
                mLayerMaskTexture = nullptr;
            }
            if (LayerColorChanged) {
                mLayerColorTexture = nullptr;
            }
            InvalidateTextureResolution();
        }

        mPhysicallyBasedSurface = std::move(Surface);
        mConstantsDirty = true;

        return true;
    }

    Asset::UTexture2D* Asset::UMaterial::GetORMTexture() const {
        ResolveDeferredTextures();

        return mORMTexture;
    }

    Asset::UTexture2D* Asset::UMaterial::GetLayerMaskTexture() const {
        ResolveDeferredTextures();

        return mLayerMaskTexture;
    }

    Asset::UTexture2D* Asset::UMaterial::GetLayerColorTexture() const {
        ResolveDeferredTextures();

        return mLayerColorTexture;
    }

}
