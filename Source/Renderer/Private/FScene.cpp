/**
 * @file FScene.cpp
 * @brief 프리미티브 프록시와 객체 상수 버퍼를 소유하는 Direct3D 11 렌더 장면입니다.
 * @ingroup Renderer
 */

#include "Core/Types.h"
#include "FScene.h"
#include "Core/Math/FMatrix.h"
#include "Core/Math/FBox.h"
#include "Engine/FSkeletalMeshSceneProxy.h"
#include "Engine/FStaticLightmap.h"
#include "Engine/EPrimitiveType.h"
#include "Asset/UStaticMesh.h"
#include "Asset/UMaterial.h"
#include "Asset/UTexture2D.h"
#include "Asset/USkeletalMesh.h"
#include "FObjectConstants.h"
#include "Engine/Landscape/FLandscapeComponentSceneProxy.h"
#include "Engine/Landscape/ULandscapeComponent.h"
#include "FScenePrimitive.h"
#include "Core/Base/ErrorHandler.h"

#include <algorithm>
#include <cmath>

namespace Renderer {

    FScene::FPrimitiveVisibilityData::FPrimitiveVisibilityData(const Engine::FPrimitiveSceneProxy& Proxy)
		: mBounds{Proxy.mBounds},
		  mMesh{!Proxy.mText.has_value() && !Proxy.mSprite.has_value()},
		  mParticles{Proxy.mParticles != nullptr},
		  mCastShadow{mMesh && Proxy.mCastShadow},
		  mReceiveShadow{mMesh && Proxy.mReceiveShadow} {
        if (Proxy.mMesh != nullptr && Proxy.GetVertexFactoryType() == Engine::EVertexFactoryType::Static) {
            const auto& Density{Proxy.mMesh->GetFoliageDensity()};
            if (Density.mCullDistance > 0.0f) {
                constexpr std::size_t Range{1u << 24};
                const float Rank{static_cast<float>(Core::FGuidHash{}(Proxy.mId) & (Range - 1)) / static_cast<float>(Range)};
                const float DrawDistance{Rank < 0.5f ? std::lerp(Density.mCullDistance, Density.mHalfDistance, Rank * 2.0f) : std::lerp(Density.mHalfDistance, Density.mFullDistance, Rank * 2.0f - 1.0f)};
                mDrawDistanceSquared = DrawDistance * DrawDistance;
            }
        }
    }

    const FBox& FScene::FPrimitiveVisibilityData::GetBounds() const {
        return mBounds;
    }

    void FScene::FPrimitiveVisibilityData::SetBounds(const FBox& Bounds) {
        mBounds = Bounds;
    }

    bool FScene::FPrimitiveVisibilityData::IsMeshPassCandidate() const {
        return mMesh;
    }

    bool FScene::FPrimitiveVisibilityData::HasParticles() const {
        return mParticles;
    }

    bool FScene::FPrimitiveVisibilityData::CastsShadow() const {
        return mCastShadow;
    }

    bool FScene::FPrimitiveVisibilityData::ReceivesShadow() const {
        return mReceiveShadow;
    }

    bool FScene::FPrimitiveVisibilityData::IsWithinDrawDistance(const FVector& ViewLocation) const {
        return mDrawDistanceSquared == 0.0f || ((mBounds.mMinimum + mBounds.mMaximum) * 0.5f).DistanceSquared(ViewLocation) < mDrawDistanceSquared;
    }

    /**
     * @brief FScene의 초기 상태와 전달받은 의존성을 구성합니다.
     */
    Renderer::FScene::FScene(ID3D11Device* Device, ID3D11DeviceContext* Context)
		: mDevice{Device},
		  mContext{Context} {
    }

    /**
     * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
     */
    Renderer::FScene::~FScene() = default;

    void Renderer::FScene::SetStaticLightmap(const std::shared_ptr<const Engine::FStaticLightmap>& Lightmap) {
        if (mStaticLightmap == Lightmap) {
            return;
        }

        mStaticLightmap = Lightmap;
        mStaticLightmapView.Reset();
        mStaticLocalShadowView.Reset();
        mStaticLocalShadowIndices.clear();
        if (Lightmap != nullptr) {
            D3D11_TEXTURE2D_DESC Description{};
            Description.Width = Lightmap->mWidth;
            Description.Height = Lightmap->mHeight;
            Description.MipLevels = 1;
            Description.ArraySize = 1;
            Description.Format = DXGI_FORMAT_R8_UNORM;
            Description.SampleDesc.Count = 1;
            Description.Usage = D3D11_USAGE_IMMUTABLE;
            Description.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            D3D11_SUBRESOURCE_DATA Data{};
            Data.pSysMem = Lightmap->mTexels->data();
            Data.SysMemPitch = Lightmap->mWidth;
            Microsoft::WRL::ComPtr<ID3D11Texture2D> Texture{};
            if (FAILED(mDevice->CreateTexture2D(&Description, &Data, Texture.GetAddressOf())) || FAILED(mDevice->CreateShaderResourceView(Texture.Get(), nullptr, mStaticLightmapView.GetAddressOf()))) {
                Core::ErrorHandler::Report("Static lighting", "Cannot create the static lightmap texture", Core::ErrorHandler::EErrorLevel::Warning);
            }
            if (!Lightmap->mLocalShadows.empty() && !CreateStaticLocalShadowView(*Lightmap)) {
                Core::ErrorHandler::Report("Static lighting", "Cannot create the baked local shadow texture", Core::ErrorHandler::EErrorLevel::Warning);
            }
        }

        for (auto& Primitive : mPrimitives) {
            if (Primitive.mObjectBuffer.IsCreated()) {
                UpdateLightmapTransform(Primitive);
                Primitive.mObjectBuffer.Update(mContext, Primitive.mObjectConstants);
            }
        }
    }

    const Engine::FStaticLightmap* Renderer::FScene::GetStaticLightmap() const {
        return mStaticLightmapView != nullptr ? mStaticLightmap.get() : nullptr;
    }

    ID3D11ShaderResourceView* Renderer::FScene::GetStaticLightmapView() const {
        return mStaticLightmapView.Get();
    }

    ID3D11ShaderResourceView* Renderer::FScene::GetStaticLocalShadowView() const {
        return mStaticLocalShadowView.Get();
    }

    Uint32 Renderer::FScene::GetStaticLocalShadowIndex(const Engine::FLightSceneProxy& Light) const {
        if (!Light.mCastShadows || Light.mMobility != Engine::EComponentMobility::Stationary || (Light.mType != Engine::ELightType::Point && Light.mType != Engine::ELightType::Rect)) {
            return 0;
        }
        const auto Found{mStaticLocalShadowIndices.find(Light.mId)};
        if (Found == mStaticLocalShadowIndices.end()) {
            return 0;
        }
        const auto& Baked{mStaticLightmap->mLocalShadows[Found->second]};
        return Baked.mPosition.DistanceSquared(Light.mPosition) <= 0.000001f && std::abs(Baked.mRadius - Light.mAttenuationRadius.GetBase()) <= 0.001f ? Found->second + 1 : 0;
    }

    std::size_t Renderer::FScene::GetLightmapResourceBytes() const {
        const std::size_t DirectionalBytes{mStaticLightmapView != nullptr ? mStaticLightmap->mTexels->size() : 0u};
        const std::size_t LocalBytes{mStaticLocalShadowView != nullptr ? mStaticLightmap->mLocalDepths->size() * sizeof(std::uint16_t) : 0u};
        return DirectionalBytes + LocalBytes;
    }

    bool Renderer::FScene::CreateStaticLocalShadowView(const Engine::FStaticLightmap& Lightmap) {
        const Uint32 Count{static_cast<Uint32>(Lightmap.mLocalShadows.size())};
        if (Lightmap.mLocalDepths == nullptr || Count > Engine::MaximumStaticLocalShadows || Lightmap.mLocalDepths->size() != static_cast<std::size_t>(Count) * Engine::StaticLocalShadowTexelCount) {
            return false;
        }

        constexpr Uint32 Size{Engine::StaticLocalShadowResolution};
        D3D11_TEXTURE2D_DESC Description{};
        Description.Width = Size;
        Description.Height = Size;
        Description.MipLevels = 1;
        Description.ArraySize = Count * Engine::StaticLocalShadowFaces;
        Description.Format = DXGI_FORMAT_R16_UNORM;
        Description.SampleDesc.Count = 1;
        Description.Usage = D3D11_USAGE_IMMUTABLE;
        Description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        Description.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;

        Core::TArray<D3D11_SUBRESOURCE_DATA> Faces{Description.ArraySize};
        for (Index_t Face{}; Face < Faces.size(); ++Face) {
            Faces[Face].pSysMem = Lightmap.mLocalDepths->data() + Face * Size * Size;
            Faces[Face].SysMemPitch = Size * sizeof(std::uint16_t);
        }

        Microsoft::WRL::ComPtr<ID3D11Texture2D> Texture{};
        D3D11_SHADER_RESOURCE_VIEW_DESC View{};
        View.Format = Description.Format;
        View.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY;
        View.TextureCubeArray.MipLevels = 1;
        View.TextureCubeArray.NumCubes = Count;
        if (FAILED(mDevice->CreateTexture2D(&Description, Faces.data(), Texture.GetAddressOf())) || FAILED(mDevice->CreateShaderResourceView(Texture.Get(), &View, mStaticLocalShadowView.GetAddressOf()))) {
            return false;
        }
        for (Uint32 Index{}; Index < Count; ++Index) {
            const auto& Id{Lightmap.mLocalShadows[Index].mLightId};
            if (Id.IsValid()) {
                mStaticLocalShadowIndices.emplace(Id, Index);
            }
        }
        return true;
    }

    void Renderer::FScene::UpdateLightmapTransform(Renderer::FScenePrimitive& Primitive) {
        auto& Transform{Primitive.mObjectConstants.mLightmapTransform};
        Transform = {};
        if (GetStaticLightmap() == nullptr || !Primitive.mProxy->mReceiveShadow || Primitive.mProxy->mMobility != Engine::EComponentMobility::Static) {
            return;
        }

        const auto Receiver{mStaticLightmap->mReceivers.find(Primitive.mProxy->mId)};
        if (Receiver == mStaticLightmap->mReceivers.end() || !Receiver->second.mWorld.Equals(Primitive.mProxy->mWorld, 0.001f)) {
            return;
        }

        const auto& Chart{Receiver->second};
        const auto Factory{Primitive.mProxy->GetVertexFactoryType()};
        const auto* Mesh{Primitive.mProxy->mMesh.Get()};
        if (Chart.mLandscape ? Factory != Engine::EVertexFactoryType::Landscape : Factory != Engine::EVertexFactoryType::Static || Mesh == nullptr || Mesh->GetUVChannelCount() < 2) {
            return;
        }

        const float Width{static_cast<float>(mStaticLightmap->mWidth)};
        const float Height{static_cast<float>(mStaticLightmap->mHeight)};
        const float Range{static_cast<float>(Chart.mSize - Engine::StaticLightmapChartBorder * 2 - 1)};
        const float Offset{static_cast<float>(Engine::StaticLightmapChartBorder) + 0.5f};
        Transform = {Range / Width, Range / Height, (static_cast<float>(Chart.mX) + Offset) / Width, (static_cast<float>(Chart.mY) + Offset) / Height};
    }

    /**
     * @brief 컴포넌트 GUID를 키로 높이 안개 프록시를 렌더 장면에 추가하거나 교체합니다.
     */
    void Renderer::FScene::AddHeightFog(const Engine::FHeightFogSceneProxy& Proxy) {
        const auto Existing{std::find_if(mHeightFogs.begin(), mHeightFogs.end(), [&Proxy](const Engine::FHeightFogSceneProxy& Fog) {
            return Fog.mId == Proxy.mId;
        })};

        if (Existing != mHeightFogs.end()) {
            *Existing = Proxy;
        } else {
            mHeightFogs.push_back(Proxy);
        }
    }

    /**
     * @brief 지정한 GUID의 높이 안개 프록시를 렌더 장면에서 제거합니다.
     */
    void Renderer::FScene::RemoveHeightFog(const Core::FGuid& Id) {
        std::erase_if(mHeightFogs, [&Id](const Engine::FHeightFogSceneProxy& Fog) {
            return Fog.mId == Id;
        });
    }

    /**
     * @brief 현재 렌더 장면에 등록된 높이 안개 프록시 목록을 조회합니다.
     */
    const Core::TArray<Engine::FHeightFogSceneProxy>& Renderer::FScene::GetHeightFogs() const {
        return mHeightFogs;
    }

    void Renderer::FScene::AddSkyAtmosphere(const Engine::FSkyAtmosphereSceneProxy& Proxy) {
        const auto Existing{std::find_if(mSkyAtmospheres.begin(), mSkyAtmospheres.end(), [&Proxy](const Engine::FSkyAtmosphereSceneProxy& Atmosphere) {
            return Atmosphere.mId == Proxy.mId;
        })};

        if (Existing != mSkyAtmospheres.end()) {
            *Existing = Proxy;
        } else {
            mSkyAtmospheres.push_back(Proxy);
        }
    }

    void Renderer::FScene::RemoveSkyAtmosphere(const Core::FGuid& Id) {
        std::erase_if(mSkyAtmospheres, [&Id](const Engine::FSkyAtmosphereSceneProxy& Atmosphere) {
            return Atmosphere.mId == Id;
        });
    }

    const Engine::FSkyAtmosphereSceneProxy* Renderer::FScene::GetSkyAtmosphere() const {
        const auto Active{std::find_if(mSkyAtmospheres.begin(), mSkyAtmospheres.end(), [](const Engine::FSkyAtmosphereSceneProxy& Atmosphere) {
            return Atmosphere.mVisible;
        })};

        return Active != mSkyAtmospheres.end() ? &*Active : nullptr;
    }

    const Engine::FLightSceneProxy* Renderer::FScene::GetAtmosphereSunLight() const {
        const auto Sun{std::find_if(mLights.begin(), mLights.end(), [](const Engine::FLightSceneProxy& Light) {
            return Light.mType == Engine::ELightType::Directional && Light.mAtmosphereSunLight && Light.mVisible;
        })};

        return Sun != mLights.end() ? &*Sun : nullptr;
    }

    void Renderer::FScene::AddSkyDome(const Engine::FSkyDomeSceneProxy& Proxy) {
        const auto Existing{std::find_if(mSkyDomes.begin(), mSkyDomes.end(), [&Proxy](const Engine::FSkyDomeSceneProxy& SkyDome) {
            return SkyDome.mId == Proxy.mId;
        })};

        if (Existing != mSkyDomes.end()) {
            *Existing = Proxy;
        } else {
            mSkyDomes.push_back(Proxy);
        }
    }

    void Renderer::FScene::RemoveSkyDome(const Core::FGuid& Id) {
        std::erase_if(mSkyDomes, [&Id](const Engine::FSkyDomeSceneProxy& SkyDome) {
            return SkyDome.mId == Id;
        });
    }

    const Engine::FSkyDomeSceneProxy* Renderer::FScene::GetSkyDome() const {
        const auto Active{std::find_if(mSkyDomes.begin(), mSkyDomes.end(), [](const Engine::FSkyDomeSceneProxy& SkyDome) {
            return SkyDome.mVisible && SkyDome.mPanorama != nullptr;
        })};

        return Active != mSkyDomes.end() ? &*Active : nullptr;
    }

    void Renderer::FScene::AddDecal(const Engine::FDecalSceneProxy& Proxy) {
        const auto Existing{std::find_if(mDecals.begin(), mDecals.end(), [&Proxy](const Engine::FDecalSceneProxy& Decal) {
            return Decal.mId == Proxy.mId;
        })};

        if (Existing != mDecals.end()) {
            if (Existing->mSortOrder == Proxy.mSortOrder) {
                *Existing = Proxy;

                return;
            }

            mDecals.erase(Existing);
        }

        const auto Position{std::upper_bound(mDecals.begin(), mDecals.end(), Proxy.mSortOrder, [](Int32 SortOrder, const Engine::FDecalSceneProxy& Decal) {
            return SortOrder < Decal.mSortOrder;
        })};

        mDecals.insert(Position, Proxy);
    }

    void Renderer::FScene::RemoveDecal(const Core::FGuid& Id) {
        std::erase_if(mDecals, [&Id](const Engine::FDecalSceneProxy& Decal) {
            return Decal.mId == Id;
        });
    }

    const Core::TArray<Engine::FDecalSceneProxy>& Renderer::FScene::GetDecals() const {
        return mDecals;
    }

    /**
     * @brief 프록시의 GUID로 렌더 장면에 프리미티브를 추가하거나 교체합니다.
     */
    void Renderer::FScene::AddPrimitive(std::unique_ptr<Engine::FPrimitiveSceneProxy> Proxy) {
        if (Proxy == nullptr) {
            return;
        }

        const auto* Skinned{Engine::FSkeletalMeshSceneProxy::FindSkinnedProxy(*Proxy)};
        Asset::USkeletalMesh* SkeletalMesh{Skinned != nullptr ? Skinned->GetSkeletalMesh() : nullptr};
        if (SkeletalMesh != nullptr && (Proxy->mMesh != SkeletalMesh->GetGeometry() || Skinned->GetSkinMatrices().size() < SkeletalMesh->GetSkinMatrixCount())) {
            Core::ErrorHandler::Report("SkeletalMesh", "Invalid skeletal mesh geometry or pose", Core::ErrorHandler::EErrorLevel::Error);

            return;
        }

        RenderCore::TConstantBuffer<Renderer::FLandscapeHeightmapConstants> LandscapeHeightmapConstants{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> LandscapeHoleMask{};

        if (Proxy->GetVertexFactoryType() == Engine::EVertexFactoryType::Landscape) {
            Core::FString Error{};

            if (!LandscapeHeightmapConstants.Create(mDevice, Error)) {
                Core::ErrorHandler::Report("Landscape", Error, Core::ErrorHandler::EErrorLevel::Error);

                return;
            }

            const auto& LandscapeProxy{static_cast<const Engine::FLandscapeComponentSceneProxy&>(*Proxy)};
            const auto& Origin{LandscapeProxy.GetHeightmapOrigin()};
            const auto& Encoding{LandscapeProxy.GetHeightEncoding()};
            const Engine::FLandscapeHoleMask& Mask{LandscapeProxy.GetHoleMask()};
            LandscapeHeightmapConstants.Update(mContext, {{Origin.x, Origin.y, 1.0f / Engine::LandscapeQuadSize.GetBase(), 0.0f}, {Encoding.mMinimum, Encoding.mMaximum, static_cast<float>(Mask.mQuadsPerSide), Mask.mSetTessFlag ? 1.0f : 0.0f}});

            if (!Mask.mQuadMasks.empty()) {
                D3D11_TEXTURE2D_DESC Description{};
                Description.Width = Mask.mQuadsPerSide;
                Description.Height = Mask.mQuadsPerSide;
                Description.MipLevels = 1;
                Description.ArraySize = 1;
                Description.Format = DXGI_FORMAT_R8_UINT;
                Description.SampleDesc.Count = 1;
                Description.Usage = D3D11_USAGE_IMMUTABLE;
                Description.BindFlags = D3D11_BIND_SHADER_RESOURCE;

                D3D11_SUBRESOURCE_DATA Data{};
                Data.pSysMem = Mask.mQuadMasks.data();
                Data.SysMemPitch = Mask.mQuadsPerSide;
                Microsoft::WRL::ComPtr<ID3D11Texture2D> Texture{};

                if (FAILED(mDevice->CreateTexture2D(&Description, &Data, Texture.GetAddressOf())) || FAILED(mDevice->CreateShaderResourceView(Texture.Get(), nullptr, LandscapeHoleMask.GetAddressOf()))) {
                    Core::ErrorHandler::Report("Landscape", "Cannot create the landscape hole mask texture", Core::ErrorHandler::EErrorLevel::Error);

                    return;
                }
            }
        }

        const Core::FGuid Id{Proxy->mId};
        const auto Position{mIndices.find(Id)};
        bool CasterChanged{IsShadowCaster(*Proxy)};
        bool StaticCasterChanged{};
        bool LandscapeChanged{Proxy->GetVertexFactoryType() == Engine::EVertexFactoryType::Landscape};

        if (Position != mIndices.end()) {
            Renderer::FScenePrimitive& Primitive{mPrimitives[Position->second]};

            // 같은 GUID의 프록시를 교체할 때 기존 렌더 항목의 GPU 버퍼를 재사용합니다.
            CasterChanged = CasterChanged || IsShadowCaster(*Primitive.mProxy);
            StaticCasterChanged = IsShadowCaster(*Primitive.mProxy) && !IsMovableCaster(Primitive);
            LandscapeChanged = LandscapeChanged || Primitive.mProxy->GetVertexFactoryType() == Engine::EVertexFactoryType::Landscape;
            const Uint32 PreviousListFlags{GetListFlags(Primitive)};
            Primitive.mProxy = std::move(Proxy);
            Primitive.mStaticDrawCache.mLayoutRevision = {};
            mPrimitiveVisibilityData[Position->second] = FPrimitiveVisibilityData{*Primitive.mProxy};

            // 스킨 캐시 출력은 스키닝 프록시에만 있어야 스킨 캐시가 스키닝 목록만 돌아도 됩니다.
            if (Engine::FSkeletalMeshSceneProxy::FindSkinnedProxy(*Primitive.mProxy) == nullptr) {
                Primitive.mSkinCache.mValid = false;
            }

            mPrimitiveListsDirty = mPrimitiveListsDirty || GetListFlags(Primitive) != PreviousListFlags;
            StaticCasterChanged = StaticCasterChanged || (IsShadowCaster(*Primitive.mProxy) && !IsMovableCaster(Primitive));
            Primitive.mShadowRevision = Core::FRevision::Next();
            Primitive.mLandscapeHeightmapConstants = std::move(LandscapeHeightmapConstants);
            Primitive.mLandscapeHoleMask = std::move(LandscapeHoleMask);

            Upload(Primitive);
        } else {
            Renderer::FScenePrimitive Primitive{std::move(Proxy)};
            Primitive.mLandscapeHeightmapConstants = std::move(LandscapeHeightmapConstants);
            Primitive.mLandscapeHoleMask = std::move(LandscapeHoleMask);

            Upload(Primitive);

            StaticCasterChanged = IsShadowCaster(*Primitive.mProxy) && !IsMovableCaster(Primitive);
            mIndices.emplace(Id, mPrimitives.size());
            mPrimitiveVisibilityData.emplace_back(*Primitive.mProxy);
            mPrimitives.push_back(std::move(Primitive));
            mPrimitiveListsDirty = true;
        }

        if (CasterChanged) {
            mCasterRevision = Core::FRevision::Next();
        }

        if (StaticCasterChanged) {
            mStaticCasterRevision = Core::FRevision::Next();
        }

        if (LandscapeChanged) {
            mLandscapeRevision = Core::FRevision::Next();
        }

    }

    /**
     * @brief 지정한 프리미티브의 월드 행렬과 경계 상자를 갱신합니다.
     */
    void Renderer::FScene::UpdatePrimitiveTransform(const Core::FGuid& Id, const FMatrix& World, const FBox& Bounds) {
        const auto Position{mIndices.find(Id)};

        if (Position == mIndices.end()) {
            return;
        }

        Renderer::FScenePrimitive& Primitive{mPrimitives[Position->second]};

        if (Primitive.mProxy->mWorld == World) {
            return;
        }

        Primitive.mProxy->mWorld = World;
        Primitive.mProxy->mBounds = Bounds;
        mPrimitiveVisibilityData[Position->second].SetBounds(Bounds);
        Primitive.mShadowRevision = Core::FRevision::Next();

        if (Primitive.mProxy->GetVertexFactoryType() == Engine::EVertexFactoryType::Landscape) {
            mLandscapeRevision = Core::FRevision::Next();
        }

        Upload(Primitive);

        if (IsShadowCaster(*Primitive.mProxy)) {
            mCasterRevision = Core::FRevision::Next();

            // 처음 움직인 정적 캐스터는 정적 그림자 캐시에 남은 예전 모습을 지우고 이후로는 동적으로 그립니다.
            if (!IsMovableCaster(Primitive)) {
                mStaticCasterRevision = Core::FRevision::Next();
            }
        }


        if (!Primitive.mMoved) {
            Primitive.mMoved = true;
            mPrimitiveListsDirty = true;
        }
    }

    /**
     * @brief 이미 등록된 스키닝 프리미티브의 포즈만 프록시를 다시 만들지 않고 갱신합니다.
     */
    bool Renderer::FScene::UpdateSkinnedPose(const Core::FGuid& Id, std::span<const FMatrix> SkinMatrices, Core::FRevision PoseRevision, const FBox& Bounds) {
        const auto Position{mIndices.find(Id)};

        if (Position == mIndices.end()) {
            return false;
        }

        Renderer::FScenePrimitive& Primitive{mPrimitives[Position->second]};
        const auto* Skinned{Engine::FSkeletalMeshSceneProxy::FindSkinnedProxy(*Primitive.mProxy)};

        // 정점 처리 방식이 바뀌거나 본 수가 모자라면 프록시를 새로 만들어야 하므로 호출자에게 맡깁니다.
        if (Skinned == nullptr || !PoseRevision.IsValid() || SkinMatrices.size() < Skinned->GetSkeletalMesh()->GetSkinMatrixCount()) {
            return false;
        }

        // 장면이 프록시를 소유하므로 포즈 필드만 교체해도 다른 참조에 영향을 주지 않습니다.
        auto& Proxy{static_cast<Engine::FSkeletalMeshSceneProxy&>(*Primitive.mProxy)};
        Proxy.SetPose(SkinMatrices, PoseRevision);
        Proxy.mBounds = Bounds;
        mPrimitiveVisibilityData[Position->second].SetBounds(Bounds);
        Primitive.mShadowRevision = Core::FRevision::Next();

        if (!UploadSkinning(Primitive, &Proxy)) {
            Primitive.mObjectBuffer.Reset();
            Core::ErrorHandler::Report("SkeletalMesh", "Cannot upload skeletal pose", Core::ErrorHandler::EErrorLevel::Error);
        }

        if (IsShadowCaster(Proxy)) {
            mCasterRevision = Core::FRevision::Next();
        }

        return true;
    }

    /**
     * @brief 식별자에 해당하는 프리미티브와 관련 GPU 리소스를 제거합니다.
     */
    void Renderer::FScene::RemovePrimitive(const Core::FGuid& Id) {
        const auto Position{mIndices.find(Id)};

        if (Position == mIndices.end()) {
            return;
        }

        const Index_t Index{static_cast<Index_t>(Position->second)};

        if (IsShadowCaster(*mPrimitives[Index].mProxy)) {
            mCasterRevision = Core::FRevision::Next();

            if (!IsMovableCaster(mPrimitives[Index])) {
                mStaticCasterRevision = Core::FRevision::Next();
            }
        }

        if (Index + 1 != mPrimitives.size()) {
            mPrimitives[Index] = std::move(mPrimitives.back());
            mPrimitiveVisibilityData[Index] = mPrimitiveVisibilityData.back();
            mIndices[mPrimitives[Index].mProxy->mId] = Index;
        }

        mPrimitives.pop_back();
        mPrimitiveVisibilityData.pop_back();
        mIndices.erase(Position);
        mPrimitiveListsDirty = true;
    }

    /**
     * @brief 현재 장면에 등록된 프리미티브 개수를 반환합니다.
     */
    std::size_t Renderer::FScene::GetPrimitiveCount() const {
        return mPrimitives.size();
    }

    /**
     * @brief 장면이 소유한 렌더 프리미티브를 반환합니다.
     */
    const Core::TArray<Renderer::FScenePrimitive>& Renderer::FScene::GetPrimitives() const {
        return mPrimitives;
    }

    std::span<const FScene::FPrimitiveVisibilityData> FScene::GetPrimitiveVisibilityData() const {
        return mPrimitiveVisibilityData;
    }

    /**
     * @brief 움직이는 캐스터의 장면 배열 위치를 반환합니다.
     */
    std::span<const Index_t> Renderer::FScene::GetMovableCasters() const {
        RefreshPrimitiveLists();
        return mMovableCasters;
    }

    const Core::TArray<Index_t>& Renderer::FScene::GetDynamicDirectionalCasters() const {
        RefreshPrimitiveLists();
        return mDynamicDirectionalCasters;
    }

    /**
     * @brief 지형이 아닌 움직이는 캐스터의 장면 배열 위치를 반환합니다.
     */
    std::span<const Index_t> Renderer::FScene::GetMovableNonLandscapeCasters() const {
        RefreshPrimitiveLists();
        return mMovableNonLandscapeCasters;
    }

    /**
     * @brief 지형 프리미티브의 장면 배열 위치를 반환합니다.
     */
    std::span<const Index_t> Renderer::FScene::GetLandscapePrimitives() const {
        RefreshPrimitiveLists();
        return mLandscapes;
    }

    /**
     * @brief 스키닝 프록시 프리미티브의 장면 배열 위치를 반환합니다.
     */
    std::span<const Index_t> Renderer::FScene::GetSkinnedPrimitives() const {
        RefreshPrimitiveLists();
        return mSkinned;
    }

    /**
     * @brief 그림자 캐스터 개수를 반환합니다.
     */
    Uint32 Renderer::FScene::GetShadowCasterCount() const {
        RefreshPrimitiveLists();
        return mShadowCasterCount;
    }

    namespace {
        constexpr Uint32 MovableCasterFlag{1u << 0};
        constexpr Uint32 LandscapeFlag{1u << 1};
        constexpr Uint32 SkinnedFlag{1u << 2};
        constexpr Uint32 ShadowCasterFlag{1u << 3};
        constexpr Uint32 DynamicDirectionalCasterFlag{1u << 4};
    }

    Uint32 Renderer::FScene::GetListFlags(const Renderer::FScenePrimitive& Primitive) {
        const Engine::FPrimitiveSceneProxy& Proxy{*Primitive.mProxy};
        Uint32 Flags{};

        if (IsMovableCaster(Primitive)) {
            Flags |= MovableCasterFlag;
        }

        if (Proxy.GetVertexFactoryType() == Engine::EVertexFactoryType::Landscape) {
            Flags |= LandscapeFlag;
        }

        if (Engine::FSkeletalMeshSceneProxy::FindSkinnedProxy(Proxy) != nullptr) {
            Flags |= SkinnedFlag;
        }

        if (IsShadowCaster(Proxy)) {
            Flags |= ShadowCasterFlag;
        }

        if (IsShadowDepthCaster(Primitive) && (Proxy.mMobility != Engine::EComponentMobility::Static || (Flags & SkinnedFlag) != 0)) {
            Flags |= DynamicDirectionalCasterFlag;
        }

        return Flags;
    }

    void Renderer::FScene::RefreshPrimitiveLists() const {
        if (!mPrimitiveListsDirty) {
            return;
        }

        mMovableCasters.clear();
        mMovableNonLandscapeCasters.clear();
        mDynamicDirectionalCasters.clear();
        mLandscapes.clear();
        mSkinned.clear();
        mShadowCasterCount = 0;
        mStaticCasterCount = 0;

        for (Index_t Index{}; Index < mPrimitives.size(); ++Index) {
            const Uint32 Flags{GetListFlags(mPrimitives[Index])};

            if ((Flags & MovableCasterFlag) != 0) {
                mMovableCasters.push_back(Index);

                if ((Flags & LandscapeFlag) == 0) {
                    mMovableNonLandscapeCasters.push_back(Index);
                }
            }

            if ((Flags & DynamicDirectionalCasterFlag) != 0) {
                mDynamicDirectionalCasters.push_back(Index);
            }

            if ((Flags & LandscapeFlag) != 0) {
                mLandscapes.push_back(Index);
            }

            if ((Flags & SkinnedFlag) != 0) {
                mSkinned.push_back(Index);
            }

            if ((Flags & ShadowCasterFlag) != 0) {
                ++mShadowCasterCount;
                mStaticCasterCount += (Flags & MovableCasterFlag) == 0 ? 1u : 0u;
            }
        }

        mPrimitiveListsRevision = Core::FRevision::Next();
        mPrimitiveListsDirty = false;
    }

    /**
     * @brief 누적 변환 업로드 횟수를 반환하고 카운터를 초기화합니다.
     */
    Core::FRevision Renderer::FScene::GetIdentity() const {
        return mIdentity;
    }

    /**
     * @brief 그림자 깊이 결과에 영향을 주는 캐스터 상태의 리비전을 반환합니다.
     */
    Core::FRevision Renderer::FScene::GetCasterRevision() const {
        // 리비전은 전역에서 커지기만 하므로 가장 큰 값이 바뀌면 어느 상태가 바뀐 것입니다.
        const Core::FRevision Blend{Asset::UMaterial::GetLatestBlendModeRevision()};
        const Core::FRevision MeshLod{Asset::UStaticMesh::GetLatestLodGroupRevision()};

        return std::ranges::max({Blend, MeshLod, mCasterRevision}, {}, &Core::FRevision::GetValue);
    }

    /**
     * @brief 프록시가 그림자 깊이 패스에 그려지는 캐스터인지 검사합니다.
     */
    bool Renderer::FScene::IsShadowCaster(const Engine::FPrimitiveSceneProxy& Proxy) {
        return Proxy.mCastShadow && !Proxy.mSprite.has_value() && !Proxy.mText.has_value();
    }

    bool Renderer::FScene::IsShadowDepthCaster(const Renderer::FScenePrimitive& Primitive) {
        return IsShadowCaster(*Primitive.mProxy) && Primitive.mProxy->mParticles == nullptr;
    }

    bool Renderer::FScene::IsMovableCaster(const Renderer::FScenePrimitive& Primitive) {
        const Engine::EVertexFactoryType FactoryType{Primitive.mProxy->GetVertexFactoryType()};

        // 지형은 카메라 거리에 따라 실수 LOD로 모핑해 거의 매 프레임 실루엣이 바뀌므로 정적 캐시에 넣지 않고 매 프레임 그립니다.
        return Primitive.mMoved || FactoryType == Engine::EVertexFactoryType::Skinned || FactoryType == Engine::EVertexFactoryType::SkinCached || FactoryType == Engine::EVertexFactoryType::Landscape;
    }

    /**
     * @brief 정적 캐스터, 머티리얼 블렌드 모드, 메시 LOD 그룹의 변경 리비전을 반환합니다.
     */
    Core::FRevision Renderer::FScene::GetStaticCasterRevision(Uint32* StaticCasterCount) const {
        if (StaticCasterCount != nullptr) {
            RefreshPrimitiveLists();
            *StaticCasterCount = mStaticCasterCount;
        }

        const Core::FRevision Blend{Asset::UMaterial::GetLatestBlendModeRevision()};
        const Core::FRevision MeshLod{Asset::UStaticMesh::GetLatestLodGroupRevision()};

        return std::ranges::max({Blend, MeshLod, mStaticCasterRevision}, {}, &Core::FRevision::GetValue);
    }

    /**
     * @brief 정적 캐스터의 배열 위치나 경계가 바뀔 수 있는 변경의 리비전을 반환합니다.
     */
    Core::FRevision Renderer::FScene::GetStaticCasterLayoutRevision() const {
        RefreshPrimitiveLists();
        return mPrimitiveListsRevision.GetValue() > mStaticCasterRevision.GetValue() ? mPrimitiveListsRevision : mStaticCasterRevision;
    }

    /**
     * @brief 지형의 배열 위치나 경계가 바뀔 수 있는 변경의 리비전을 반환합니다.
     */
    Core::FRevision Renderer::FScene::GetLandscapeLayoutRevision() const {
        RefreshPrimitiveLists();
        return mPrimitiveListsRevision.GetValue() > mLandscapeRevision.GetValue() ? mPrimitiveListsRevision : mLandscapeRevision;
    }

    Uint64 Renderer::FScene::GetShadowStateRevision(const Renderer::FScenePrimitive& Primitive) {
        Uint64 Revision{Primitive.mShadowRevision.GetValue()};
        if (Primitive.mProxy->mMesh != nullptr) {
            Revision = std::max(Revision, Primitive.mProxy->mMesh->GetLodGroupRevision().GetValue());
        }

        const auto IncludeMaterial{[&Revision](const Asset::UMaterial* Material) {
            if (Material != nullptr) {
                Revision = std::max(Revision, Material->GetBlendModeRevision().GetValue());
            }
        }};

        if (Primitive.mProxy->mMaterial != nullptr) {
            IncludeMaterial(Primitive.mProxy->mMaterial.Get());
        } else {
            for (const auto& Material : Primitive.mProxy->mMaterials) {
                IncludeMaterial(Material.Get());
            }
        }

        return Revision;
    }

    /**
     * @brief 누적 변환 업로드 횟수를 반환하고 카운터를 초기화합니다.
     */
    Uint32 Renderer::FScene::TakeTransformUpdates() const {
        const Uint32 Count{mTransformUpdates};

        mTransformUpdates = 0;

        return Count;
    }

    /**
     * @brief 프리미티브의 객체 상수 버퍼를 현재 프록시 값으로 갱신합니다.
     */
    void Renderer::FScene::Upload(Renderer::FScenePrimitive& Primitive) {
        if (Primitive.mProxy->mParticles != nullptr) {
            Primitive.mObjectBuffer.Reset();

            return;
        }

        if (Primitive.mProxy->mText.has_value() || Primitive.mProxy->mSprite.has_value()) {
            Primitive.mObjectBuffer.Reset();

            return;
        }

        const auto* Skinned{Engine::FSkeletalMeshSceneProxy::FindSkinnedProxy(*Primitive.mProxy)};
        if (!UploadSkinning(Primitive, Skinned)) {
            Primitive.mObjectBuffer.Reset();
            Core::ErrorHandler::Report("SkeletalMesh", "Cannot upload skeletal pose", Core::ErrorHandler::EErrorLevel::Error);

            return;
        }

        UploadCloth(Primitive, Skinned);

        Renderer::FObjectConstants& Constants{Primitive.mObjectConstants};
        Constants.mWorld = Primitive.mProxy->mWorld;
        Constants.mUVTransform = {Primitive.mProxy->mUVScale.x, Primitive.mProxy->mUVScale.y, Primitive.mProxy->mUVOffset.x, Primitive.mProxy->mUVOffset.y};
        UpdateLightmapTransform(Primitive);

        if (!Constants.mWorld.TryInverse(Constants.mWorldInverse)) {
            Core::ErrorHandler::Fatal("Renderer", "Singular render transform");
        }

        Core::FString Error{};

        if (!Primitive.mObjectBuffer.Create(mDevice, Error)) {
            Core::ErrorHandler::Fatal("Renderer", "Object buffer allocation failed");
        }

        Primitive.mObjectBuffer.Update(mContext, Constants);

        ++mTransformUpdates;
    }

    bool Renderer::FScene::UploadSkinning(Renderer::FScenePrimitive& Primitive, const Engine::FSkeletalMeshSceneProxy* Skinned) {
        if (Skinned == nullptr) {
            Primitive.mSkinBuffer.Reset();

            return true;
        }

        // 프록시가 다시 만들어져도 포즈가 그대로이면 다시 올리지 않습니다.
        if (Primitive.mSkinBuffer.IsCreated() && Primitive.mUploadedPoseRevision == Skinned->GetPoseRevision()) {
            return true;
        }

        // 각 본의 위치 변환과 법선 역전치를 함께 올려 비균일 스케일도 처리합니다.
        // 한 원소의 배치(행렬 2개)는 Skinning.hlsl의 FSkinBone과 일치해야 합니다.
        // 셰이더는 법선 행렬의 3×3만 쓰므로 4×4 역행렬 대신 3×3 역전치만 구하고, 배열은 매 업로드마다 재사용합니다.
        Core::TArray<Core::TStaticArray<FMatrix, 2>>& Bones{mSkinUploadScratch};
        Bones.clear();
        Bones.reserve(Skinned->GetSkinMatrices().size());

        for (const FMatrix& Skin : Skinned->GetSkinMatrices()) {
            FMatrix Normal{};

            if (!Skin.IsFinite() || !Skin.TryGetNormalTransform(Normal)) {
                return false;
            }

            Bones.push_back({Skin, Normal});
        }

        if (Bones.empty() || Bones.size() > 100000) {
            return false;
        }

        Core::FString Error{};

        if (!Primitive.mSkinBuffer.Upload(mContext, Bones, Error)) {
            return false;
        }

        Primitive.mUploadedPoseRevision = Skinned->GetPoseRevision();

        return true;
    }

    /**
     * @brief 천 에셋마다 입자 위치와 법선, 천 상수를 GPU에 반영합니다.
     */
    void Renderer::FScene::UploadCloth(Renderer::FScenePrimitive& Primitive, const Engine::FSkeletalMeshSceneProxy* Skinned) {
        if (Skinned == nullptr || Skinned->GetClothSimData().empty()) {
            Primitive.mClothResources.clear();
            Primitive.mUploadedClothRevision = {};

            return;
        }

        // 프록시가 다시 만들어져도 천 결과가 그대로이면 다시 올리지 않습니다.
        if (Skinned->GetClothRevision().IsValid() && Primitive.mUploadedClothRevision == Skinned->GetClothRevision()) {
            return;
        }

        // 결과에 없는 천 에셋의 자원은 버립니다.
        const auto& ClothSimData{Skinned->GetClothSimData()};
        std::erase_if(Primitive.mClothResources, [&ClothSimData](const auto& Entry) {
            return !ClothSimData.contains(Entry.first);
        });

        Core::TArray<Renderer::FClothParticleGpu> Particles{};

        for (const auto& [AssetIndex, SimData] : ClothSimData) {
            if (SimData.mPositions.empty() || SimData.mPositions.size() != SimData.mNormals.size()) {
                Primitive.mClothResources.erase(AssetIndex);

                continue;
            }

            Particles.resize(SimData.mPositions.size());

            for (Index_t ParticleIndex{}; ParticleIndex < Particles.size(); ++ParticleIndex) {
                const FVector& Position{SimData.mPositions[ParticleIndex]};
                const FVector& Normal{SimData.mNormals[ParticleIndex]};

                Particles[ParticleIndex].mPosition = {Position.x, Position.y, Position.z};
                Particles[ParticleIndex].mNormal = {Normal.x, Normal.y, Normal.z};
            }

            Renderer::FScenePrimitive::FClothResources& Resources{Primitive.mClothResources[AssetIndex]};
            Core::FString Error{};

            if (!Resources.mParticles.Upload(mContext, Particles, Error) || (!Resources.mConstants.IsCreated() && !Resources.mConstants.Create(mDevice, Error))) {
                Core::ErrorHandler::Report("Cloth", "Cannot upload cloth particles: " + Error, Core::ErrorHandler::EErrorLevel::Warning);
                Primitive.mClothResources.erase(AssetIndex);

                continue;
            }

            Renderer::FClothConstants Constants{};
            Constants.mClothLocalToComponent = SimData.mComponentRelativeTransform.ToMatrix();
            Constants.mClothBlendWeight = Skinned->GetClothBlendWeight();

            Resources.mConstants.Update(mContext, Constants);
        }

        Primitive.mUploadedClothRevision = Skinned->GetClothRevision();
    }

    /**
     * @brief 광원 프록시의 GUID로 렌더 장면에 광원을 추가하거나 교체합니다.
     */
    void Renderer::FScene::AddLight(const Engine::FLightSceneProxy& Proxy) {
        const auto Position{mLightIndices.find(Proxy.mId)};

        if (Position == mLightIndices.end()) {
            mLightIndices.emplace(Proxy.mId, mLights.size());
            mLights.push_back(Proxy);
        } else {
            mLights[Position->second] = Proxy;
        }
    }

    /**
     * @brief 지정한 GUID의 광원을 렌더 장면에서 제거합니다.
     */
    void Renderer::FScene::RemoveLight(const Core::FGuid& Id) {
        const auto Position{mLightIndices.find(Id)};

        if (Position == mLightIndices.end()) {
            return;
        }

        const Index_t Index{static_cast<Index_t>(Position->second)};

        if (Index + 1 != mLights.size()) {
            mLights[Index] = mLights.back();
            mLightIndices[mLights[Index].mId] = Index;
        }

        mLights.pop_back();
        mLightIndices.erase(Position);
    }

    /**
     * @brief 장면에 등록된 광원 목록을 반환합니다.
     */
    const Core::TArray<Engine::FLightSceneProxy>& Renderer::FScene::GetLights() const {
        return mLights;
    }

}
