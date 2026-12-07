/**
 * @file Renderer.cpp
 * @brief Direct3D 11 렌더러와 프레임 제출을 제공합니다.
 * @ingroup Renderer
 */

#include "Core/Types.h"
#include "Renderer/Renderer.h"

#include <wincodec.h>
#pragma comment(lib, "windowscodecs.lib")
#include "Asset/FAssetManager.h"
#include "RendererStats.h"
#include "Core/FilePath.h"
#include "Core/LoadingStatus.h"
#include "Core/Log/Log.h"
#include "Renderer/FLineVertex.h"
#include "Core/Math/FVector.h"
#include "Core/Math/FMatrix.h"
#include "Asset/FMeshData.h"
#include "Engine/FSceneInterface.h"
#include "Engine/FRenderTarget.h"
#include "Engine/FDrawLine.h"
#include "Engine/FPrimitiveDrawInterface.h"
#include "Engine/FSceneViewFamily.h"
#include "Engine/UI/FWidgetDrawList.h"
#include "Engine/EPrimitiveType.h"
#include "RenderCore/FRenderStats.h"
#include "FObjectConstants.h"
#include "Asset/UStaticMesh.h"
#include "Asset/UTexture2D.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Core/Base/ErrorHandler.h"
#include "RenderTarget.h"
#include "FScene.h"
#include "FLandscapeRenderSystem.h"
#include "FGpuSkinCache.h"
#include "FHzbOcclusion.h"
#include "FViewVisibility.h"
#include "Engine/Landscape/FLandscapeComponentSceneProxy.h"
#include "FMeshPassParameters.h"
#include "FMeshDrawCommand.h"
#include "FShadowDepthPass.h"
#include "FOpaqueMeshPass.h"
#include "FTranslucencyMeshPass.h"
#include "FDecalPass.h"
#include "FDeferredLightingPass.h"
#include "FMaterialPipeline.h"
#include "MaterialGraph/MaterialGraphShader.h"
#include "FVertexFactory.h"
#include "FGameUIRenderer.h"
#include "FShaderInstance.h"
#include "FLightingResources.h"
#include "FShadowResources.h"
#include "FPostProcessResources.h"
#include "FSkyResources.h"
#include "FGridResources.h"
#include "FGpuProfiler.h"
#include "FEditorMeshConstants.h"
#include "FTextRenderer.h"
#include "FSpriteRenderer.h"
#include "FParticleRenderer.h"
#include "Engine/Particles/FParticleRenderData.h"
#include "Engine/EditorMesh.h"
#include "Core/Math/FVector4.h"

#include <d3dcompiler.h>
#include <dxgi1_5.h>
#include <algorithm>
#include <span>
#include <cmath>
#include <cctype>
#include <utility>

namespace Renderer {

    /**
     * @brief 이 구현 파일에서만 사용하는 내부 상태와 보조 함수입니다.
     */
    namespace {
        DEFINE_LOG_CATEGORY_STATIC(LogRenderer, Log, All);

        /**
         * @brief 보조 선분 정점 및 픽셀 셰이더의 내장 HLSL 소스입니다.
         */
        constexpr char LineShader[]{"Line.hlsl"};

        /**
         * @brief 기즈모의 월드 행렬 변환과 조명 없는 RGBA 출력을 수행하는 내장 HLSL 소스입니다.
         */
        constexpr char GizmoShader[]{"Gizmo.hlsl"};

        void UnbindMaterialGraph(ID3D11DeviceContext* Context) {
            Core::TStaticArray<ID3D11ShaderResourceView*, Asset::FMaterialGraph::MaxTextures> Resources{};
            Core::TStaticArray<ID3D11SamplerState*, Asset::FMaterialGraph::MaxTextures + 1> Samplers{};
            ID3D11Buffer* Parameters{};
            Context->PSSetShaderResources(Asset::FMaterialGraph::TextureSlot, static_cast<UINT>(Resources.size()), Resources.data());
            Context->PSSetSamplers(Asset::FMaterialGraph::ClampSamplerSlot, static_cast<UINT>(Samplers.size()), Samplers.data());
            Context->PSSetConstantBuffers(Asset::FMaterialGraph::ParameterSlot, 1, &Parameters);
        }

    }

    /**
     * @brief FRenderer의 초기 상태와 전달받은 의존성을 구성합니다.
     */
    Renderer::FRenderer::FRenderer() = default;

    /**
     * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
     */
    Renderer::FRenderer::~FRenderer() {
        Shutdown();
    }

    /**
     * @brief 프로젝트 콘텐츠의 셰이더 경로와 컴파일 캐시 경로를 설정합니다.
     */
    void Renderer::FRenderer::SetProjectPaths(const Asset::FAssetManager& Assets, const std::filesystem::path& CacheDirectory, bool ForwardShading) {
        mMaterialPipelines.clear();
        mPipelineLookup.clear();
        mShaderInstances.clear();
        mAssets = &Assets;
        mShaderDirectory = Assets.GetEngineShaderRoot();
        mShaderManager.SetCacheDirectory(CacheDirectory);
        mForwardShading = ForwardShading;
    }

    bool Renderer::FRenderer::UsesForwardShading() const {
        return mForwardShading;
    }

    /**
     * @brief Direct3D 11 장치, 스왑 체인과 렌더 파이프라인을 준비합니다.
     */
    bool Renderer::FRenderer::Initialize(void* WindowHandle, Uint32 Width, Uint32 Height) {
        Core::LoadingStatus::BeginStage("Initializing graphics device...", 0.08f);

        if (!InitializeUi(WindowHandle, Width, Height)) {
            Core::ErrorHandler::Fatal("Renderer", "Render pipeline creation failed");
        }

        Core::LoadingStatus::BeginStage("Preparing shaders...", 0.15f);

        if (!CreatePipeline()) {
            MACAW_LOG(LogRenderer, Error, "Cannot initialize the render pipeline using shaders from '{}'.", Core::FilePath::ToGenericUtf8(mShaderDirectory));
            Core::ErrorHandler::Fatal("Renderer", "Render pipeline creation failed");
        }

        Core::LoadingStatus::BeginStage("Building editor meshes...", 0.62f);

        if (!CreateEditorMeshes()) {
            MACAW_LOG(LogRenderer, Error, "Cannot create the editor meshes for the renderer.");
            Core::ErrorHandler::Fatal("Renderer", "Render pipeline creation failed");
        }

        MACAW_LOG(LogRenderer, Log, "{} render pipeline and editor meshes initialized.", mForwardShading ? "Forward" : "Deferred");

        return true;
    }

    /**
     * @brief 장면 파이프라인 없이 창과 스왑체인·장치를 초기화합니다.
     */
    bool Renderer::FRenderer::InitializeUi(void* WindowHandle, Uint32 Width, Uint32 Height) {
        if (mDevice != nullptr || WindowHandle == nullptr || Width == 0 || Height == 0) {
            MACAW_LOG(LogRenderer, Error, "Invalid renderer initialization state (device exists {}, window provided {}, size {}x{}).", mDevice != nullptr, WindowHandle != nullptr, Width, Height);
            Core::ErrorHandler::Fatal("Renderer", "Invalid renderer initialization state");
        }

        Microsoft::WRL::ComPtr<IDXGIFactory1> TearingFactory{};
        Microsoft::WRL::ComPtr<IDXGIFactory5> TearingFactory5{};
        BOOL TearingSupported{FALSE};

        mTearingSupported = SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(TearingFactory.GetAddressOf()))) && SUCCEEDED(TearingFactory.As(&TearingFactory5)) && SUCCEEDED(TearingFactory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &TearingSupported, sizeof(TearingSupported))) && TearingSupported != FALSE;

        DXGI_SWAP_CHAIN_DESC Description{};
        Description.BufferDesc.Width = Width;
        Description.BufferDesc.Height = Height;
        Description.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Description.SampleDesc.Count = 1;

        Description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        Description.BufferCount = 2;

        Description.OutputWindow = static_cast<HWND>(WindowHandle);
        Description.Windowed = true;
        Description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        Description.Flags = mTearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;

        UINT Flags{D3D11_CREATE_DEVICE_BGRA_SUPPORT};

#ifdef _DEBUG
        Flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

        const D3D_FEATURE_LEVEL Level{D3D_FEATURE_LEVEL_11_0};
        HRESULT Result{E_FAIL};

        for (Int32 Attempt{}; Attempt < 4 && FAILED(Result); ++Attempt) {
            const D3D_DRIVER_TYPE Driver{Attempt >= 2 ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE};
            const UINT AttemptFlags{(Attempt & 1) != 0 ? Flags & ~D3D11_CREATE_DEVICE_DEBUG : Flags};

            Result = D3D11CreateDeviceAndSwapChain(nullptr, Driver, nullptr, AttemptFlags, &Level, 1, D3D11_SDK_VERSION, &Description, mSwapChain.GetAddressOf(), mDevice.GetAddressOf(), nullptr, mContext.GetAddressOf());

            if (SUCCEEDED(Result)) {
                MACAW_LOG(LogRenderer, Log, "Created Direct3D 11 device and swap chain ({} driver, {}x{}, debug layer {}).", Driver == D3D_DRIVER_TYPE_WARP ? "WARP" : "hardware", Width, Height, (AttemptFlags & D3D11_CREATE_DEVICE_DEBUG) != 0);
            }
        }

        if (FAILED(Result)) {
            MACAW_LOG(LogRenderer, Error, "Cannot create a Direct3D 11 device and swap chain for {}x{} (HRESULT 0x{:08X}).", Width, Height, static_cast<Uint32>(Result));
            Core::ErrorHandler::ReportHRESULT(Result, "Renderer", "D3D11 device creation failed", Core::ErrorHandler::EErrorLevel::Critical);
        }

        Microsoft::WRL::ComPtr<IDXGIFactory> Factory{};

        if (SUCCEEDED(mSwapChain->GetParent(IID_PPV_ARGS(Factory.GetAddressOf())))) {
            Factory->MakeWindowAssociation(Description.OutputWindow, DXGI_MWA_NO_ALT_ENTER);
        }

        // GPU 시간 측정은 보조 기능이므로 쿼리를 만들지 못해도 렌더링은 계속합니다.
        mGpuProfiler = std::make_unique<Renderer::FGpuProfiler>();

        if (!mGpuProfiler->Initialize(mDevice.Get())) {
            MACAW_LOG(LogRenderer, Warning, "Cannot create GPU timestamp queries; 'stat gpu' will stay empty.");
            mGpuProfiler.reset();
        }

        return CreateBackBuffer(Width, Height);
    }

    /**
     * @brief 종속 객체를 역순으로 정리하고 여러 번 호출해도 안전한 종료 상태로 만듭니다.
     */
    void Renderer::FRenderer::Shutdown() {
        if (mContext != nullptr) {
            mContext->ClearState();
            mContext->Flush();
        }

        mGpuProfiler.reset();
        mUiGpuScope = InvalidIndex;
        mMeshes = {};
        mEditorMeshes = {};
        mLineVertices = Core::TArray<Renderer::FLineVertex>{};
        mTextRenderer.reset();
		mGameUIRenderer.reset();
        mSpriteRenderer.reset();
        mParticleRenderer.reset();
        mPostProcessResources.reset();
        mSkyResources.reset();
        mGridResources.reset();

        mOverlayLayout.Reset();
        mEditorMeshBuffer.Reset();
        mOverlayBlend.Reset();
        mAdditiveBlend.Reset();
        mViewBuffer.Reset();
        mLandscapeLodBuffer.Reset();
        mLandscapeBrushBuffer.Reset();
        mLandscapeWeightmapBuffer.Reset();
        mLineViewBuffer.Reset();
        mLineBuffer.Reset();
        mTriangleBuffer.Reset();
        mMeshInstanceBuffer.Reset();

        mShadowDepthPass.reset();
        mOpaqueMeshPass.reset();
        mLandscapeRenderSystem.reset();
        mTranslucencyMeshPass.reset();
        mDecalPass.reset();
        mDeferredLightingPass.reset();
        mMaterialPipelines.clear();
        mPipelineLookup.clear();
        mShaderInstances.clear();
        mLightingResources.reset();
        mGpuSkinCache.reset();
        mHzbOcclusion.reset();
        mViewVisibility.reset();
        mActiveVisibility = nullptr;
        mShadowResources.reset();
        mDefaultMaterial.reset();
        mDefaultMaterialTexture.reset();
        mCheckerboardBackground.Reset();
        mMaterialSampler.Reset();
        mMaterialClampSampler.Reset();

        mLineVertexShader.Reset();
        mLinePixelShader.Reset();
        mLineLayout.Reset();
        mTriangleVertexShader.Reset();
        mTriangleLayout.Reset();

        mGizmoVertexShader.Reset();
        mGizmoPixelShader.Reset();
        mDepthClearVertexShader.Reset();
        mDepthCopyVertexShader.Reset();
        mDepthCopyPixelShader.Reset();
        mShaderManager.Clear();
        mShadersDirty = false;

        mRasterizer.Reset();
        mWireframeRasterizer.Reset();
        mScissorRasterizer.Reset();
        mDepthEnabled.Reset();
        mGBufferDepth.Reset();
        mDepthReadOnly.Reset();
        mDepthDisabled.Reset();
        mDepthAlways.Reset();

        mBackBuffer.reset();
        mScaledSceneTarget.reset();
        mScaledSceneUsed = false;
        mSwapChain.Reset();
        mAllowTearing = false;
        mVSyncEnabled = true;
        mTearingSupported = false;

        if (mContext != nullptr) {
            mContext->Flush();
        }

        mContext.Reset();
        mDevice.Reset();

        mWidth = 0;
        mHeight = 0;
        mStats = {};
    }

    /**
     * @brief 렌더러 장치를 참조하는 새로운 렌더 장면을 생성합니다.
     */
    std::unique_ptr<Engine::FSceneInterface> Renderer::FRenderer::AllocateScene() {
        Core::ErrorHandler::Report(mDevice == nullptr, "Renderer", "Scene allocation requires an initialized device", Core::ErrorHandler::EErrorLevel::Critical);

        return std::make_unique<Renderer::FScene>(mDevice.Get(), mContext.Get());
    }

    /**
     * @brief CPU 메시를 종류별 GPU 정점·인덱스 버퍼에 업로드합니다.
     */
    bool Renderer::FRenderer::UploadMesh(Engine::EPrimitiveType Type, const Asset::FMeshData& Mesh) {
        if (Type >= Engine::EPrimitiveType::Count || mDevice == nullptr) {
            return false;
        }

        auto Resource{CoreUObject::NewObject<Asset::UStaticMesh>()};

        if (!Resource->SetMeshData(Mesh) || !Resource->CreateResources(mDevice.Get())) {
            return false;
        }

        mMeshes[static_cast<Index_t>(Type)] = std::move(Resource);

        return true;
    }

    /**
     * @brief 지정한 픽셀 크기의 오프스크린 렌더 타깃을 생성합니다.
     */
    std::unique_ptr<Engine::FRenderTarget> Renderer::FRenderer::CreateRenderTarget(Uint32 Width, Uint32 Height) {
        auto Target{std::make_unique<Renderer::FDXRenderTarget>(mForwardShading)};

        return mDevice != nullptr && Target->Resize(mDevice.Get(), Width, Height) ? std::move(Target) : nullptr;
    }

    /**
     * @brief 기존 오프스크린 렌더 타깃을 새 픽셀 크기로 변경합니다.
     */
    std::unique_ptr<Asset::UTexture2D> FRenderer::CaptureRenderTarget(const Engine::FRenderTarget& Target, Core::FString& Error) {
        const auto* Native{dynamic_cast<const Renderer::FDXRenderTarget*>(&Target)};

        if (Native == nullptr || Native->GetOutputColor() == nullptr || mContext == nullptr) {
            Error = "Invalid render target capture";

            return nullptr;
        }

        auto Texture{CoreUObject::NewObject<Asset::UTexture2D>()};

        if (!Texture->Configure(Target.GetWidth(), Target.GetHeight(), Asset::ETextureFormat::RGBA8, Asset::ETextureUsage::ShaderResource) || !Texture->CreateResources(mDevice.Get())) {
            Error = "Cannot allocate the captured image";

            return nullptr;
        }

        mContext->OMSetRenderTargets(0, nullptr, nullptr);
        mContext->CopyResource(Texture->GetTexture(), Native->GetOutputColor()->GetTexture());

        return Texture;
    }

    std::unique_ptr<Asset::UTexture2D> FRenderer::CaptureTexture(const Asset::UTexture2D& Source, Uint32 Width, Uint32 Height, const FVector4& Region, Core::FString& Error, bool CheckerboardBackground) {
        if (mContext == nullptr || mPostProcessResources == nullptr || !Source.HasResources() || !std::isfinite(Region.x) || !std::isfinite(Region.y) || !std::isfinite(Region.z) || !std::isfinite(Region.w) || Region.x < 0.0f || Region.y < 0.0f || Region.z <= 0.0f || Region.w <= 0.0f || Region.x + Region.z > static_cast<float>(Width) + 0.01f || Region.y + Region.w > static_cast<float>(Height) + 0.01f) {
            Error = "Invalid texture capture";

            return nullptr;
        }

        auto Texture{CoreUObject::NewObject<Asset::UTexture2D>()};

        if (!Texture->Configure(Width, Height, Asset::ETextureFormat::RGBA8, Asset::ETextureUsage::ShaderResource | Asset::ETextureUsage::RenderTarget) || !Texture->CreateResources(mDevice.Get())) {
            Error = "Cannot allocate the texture capture";

            return nullptr;
        }

        constexpr float ClearColor[]{0.065f, 0.078f, 0.10f, 1.0f};
        const D3D11_VIEWPORT Viewport{Region.x, Region.y, Region.z, Region.w, 0.0f, 1.0f};

        mContext->GSSetShader(nullptr, nullptr, 0);
        mContext->HSSetShader(nullptr, nullptr, 0);
        mContext->DSSetShader(nullptr, nullptr, 0);

        const bool CheckerboardDrawn{CheckerboardBackground && CopyCheckerboardBackground(*Texture)};

        if (!CheckerboardDrawn) {
            mContext->ClearRenderTargetView(Texture->GetRenderTargetView(), ClearColor);
        }

        mContext->RSSetViewports(1, &Viewport);
        mPostProcessResources->RenderTexture(mContext.Get(), Source, *Texture, CheckerboardDrawn ? mOverlayBlend.Get() : nullptr);

        return Texture;
    }

    bool Renderer::FRenderer::ResizeRenderTarget(Engine::FRenderTarget* Target, Uint32 Width, Uint32 Height) {
        auto* Native{dynamic_cast<Renderer::FDXRenderTarget*>(Target)};

        if (Native == nullptr || mDevice == nullptr) {
            Core::ErrorHandler::Fatal("Renderer", "Invalid render target resize state");
        }

        mContext->OMSetRenderTargets(0, nullptr, nullptr);

        ID3D11ShaderResourceView* Empty{};

        mContext->PSSetShaderResources(0, 1, &Empty);

        return Native->Resize(mDevice.Get(), Width, Height);
    }

    /**
     * @brief 백 버퍼 크기를 동기화하고 프레임 렌더링 통계를 초기화합니다.
     */
    void Renderer::FRenderer::BeginFrame(Uint32 Width, Uint32 Height) {
        mStats = {};
        if (!std::exchange(mScaledSceneUsed, false)) {
            mScaledSceneTarget.reset();
        }

        if (mGpuProfiler != nullptr) {
            mGpuProfiler->BeginFrame(mContext.Get());
        }

        if (mShadowResources != nullptr) {
            mShadowResources->BeginFrame();
        }

        mPipelineLookup.clear();

        if (Width > 0 && Height > 0 && (mWidth != Width || mHeight != Height)) {
            CreateBackBuffer(Width, Height);
        }
    }

    /**
     * @brief 지정한 장면 뷰를 타깃에 렌더링하고 에디터 보조 선분을 그립니다.
     */
    void Renderer::FRenderer::BeginRenderingViewFamily(const Engine::FSceneViewFamily& RequestedFamily) {
        static Core::FStat RenderTime{"unit", "Render submission CPU (inclusive)", Core::EStatUnit::Milliseconds};
        static Core::FStat Views{"render", "Rendered views"};
        static Core::FStat DrawCalls{"render", "Scene/editor draw calls"};
        static Core::FStat Primitives{"render", "Visible primitives (sum of views)"};
        static Core::FStat Uploads{"render", "Object uploads"};
        static Core::FStat GpuBytes{"memory", "GPU buffers/target estimate (last view)", Core::EStatUnit::Bytes, Core::EStatMode::Gauge};
        const Core::FScopedStatTimer StatTimer{RenderTime};
        const RenderCore::FRenderStats PreviousStats{mStats};
        Engine::FSceneViewFamily Family{RequestedFamily};
        const bool PhysicsBodies{Family.mViewMode == Engine::EViewMode::PhysicsBodies};

        if (mForwardShading && Engine::RequiresDeferredShading(Family.mViewMode)) {
            Family.mViewMode = Engine::EViewMode::Lit_Phong;
        }

        if (PhysicsBodies) {
            Family.mShowFlags.mPrimitives = false;
            Family.mShowFlags.mSprites = false;
            Family.mShowFlags.mText = false;
            Family.mShowFlags.mLightIcons = false;
            Family.mShowFlags.mFogIcons = false;
            Family.mShowFlags.mSky = false;
            Family.mShowFlags.mFog = false;
            Family.mShowFlags.mDepthOfField = false;
            Family.mShowFlags.mFXAA = false;
            Family.mGridSpacing = 0.0f;
            Family.mBackgroundOverlay = nullptr;
            Family.mCheckerboardBackground = false;
        }

        const auto* Scene{dynamic_cast<const Renderer::FScene*>(Family.mScene)};
        auto* Target{dynamic_cast<Renderer::FDXRenderTarget*>(Family.mTarget)};

        if (Scene == nullptr || Target == nullptr || mContext == nullptr) {
            Core::ErrorHandler::Fatal("Renderer", "Invalid scene view family");
        }

        auto* FullSizeTarget{Target};
        if (Family.mRenderScale >= 0.5f && Family.mRenderScale < 1.0f) {
            const Uint32 Width{std::max(1u, static_cast<Uint32>(std::lround(Target->GetWidth() * Family.mRenderScale)))};
            const Uint32 Height{std::max(1u, static_cast<Uint32>(std::lround(Target->GetHeight() * Family.mRenderScale)))};
            if (mScaledSceneTarget == nullptr) {
                mScaledSceneTarget = std::make_unique<Renderer::FDXRenderTarget>(mForwardShading);
            }
            if ((mScaledSceneTarget->GetWidth() == Width && mScaledSceneTarget->GetHeight() == Height) || ResizeRenderTarget(mScaledSceneTarget.get(), Width, Height)) {
                Target = mScaledSceneTarget.get();
                Family.mTarget = Target;
                mScaledSceneUsed = true;
            }
        }

        static Core::FStat GpuView{"gpu", "Scene view total", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        static Core::FStat GpuShadows{"gpu", "Shadow depths", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        static Core::FStat GpuDecals{"gpu", "Decals", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        static Core::FStat GpuDeferredLighting{"gpu", "Deferred lighting", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        static Core::FStat GpuSky{"gpu", "Sky", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        static Core::FStat GpuGrid{"gpu", "Grid", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        static Core::FStat GpuTranslucency{"gpu", "Translucency and particles", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        static Core::FStat GpuPostProcess{"gpu", "Post process", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        static Core::FStat GpuEditor{"gpu", "Editor overlay", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        const Renderer::FGpuScope ViewScope{mGpuProfiler.get(), mContext.Get(), GpuView};

        // 카메라 뷰로 한 번 결정한 LOD를 표면과 그림자 패스가 함께 사용합니다.
        const auto LandscapeLods{mLandscapeRenderSystem->PrepareView(*Scene, Family.mView, mDevice.Get())};

        ID3D11ShaderResourceView* Empty{};

        mContext->PSSetShaderResources(0, 1, &Empty);

        if (mGpuSkinCache != nullptr) {
            // 언리얼 GPUSkinCache.cpp처럼 그림자·표면 패스 전에 포즈가 바뀐 메시만 한 번 스키닝합니다.
            static Core::FStat GpuSkinCache{"gpu", "Skin cache", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
            static Core::FStat SkinCacheVertices{"render", "Skin cache vertices"};
            const Renderer::FGpuScope SkinCacheScope{mGpuProfiler.get(), mContext.Get(), GpuSkinCache};

            SkinCacheVertices.Add(mGpuSkinCache->Update(mDevice.Get(), mContext.Get(), *Scene, mSkinCache));
        }

        mContext->GSSetShader(nullptr, nullptr, 0);
        mContext->HSSetShader(nullptr, nullptr, 0);
        mContext->DSSetShader(nullptr, nullptr, 0);

        const bool HzbOcclusion{mHzbOcclusionCulling && mHzbOcclusion != nullptr && mHzbOcclusion->IsReady() && !PhysicsBodies && Family.mViewMode != Engine::EViewMode::Wireframe && Family.mShowFlags.mPrimitives && Target->GetSceneDepth() != nullptr};
        Renderer::FHzbPyramid& OcclusionPyramid{Target->GetHzbPyramid()};
        OcclusionPyramid.Invalidate();

        // 카메라 절두체 판정을 뷰마다 한 번 해 두고 그림자 수신자 수집과 불투명·반투명 패스가 같이 씁니다.
        mActiveVisibility = nullptr;

        if (!PhysicsBodies && mViewVisibility != nullptr) {
            mViewVisibility->Build(*Scene, Family);
            mActiveVisibility = mViewVisibility.get();
        }

        if (!PhysicsBodies && mShadowResources != nullptr) {
            const Renderer::FGpuScope ShadowScope{mGpuProfiler.get(), mContext.Get(), GpuShadows};

            if (!mShadowResources->Prepare(mDevice.Get(), mContext.Get(), *Scene, Family, mActiveVisibility, mShadowSettings, mStats, IsMeshLodEnabled())) {
                Core::ErrorHandler::Report("Shadow", "Shadow atlas preparation failed", Core::ErrorHandler::EErrorLevel::Error);
            }

            DrawShadowDepths(*Scene, Family, LandscapeLods);
            mShadowResources->Finish(mContext.Get(), Family);
            mShadowResources->Bind(mContext.Get());
        }

        constexpr float ClearColor[]{0.065f, 0.078f, 0.10f, 1.0f};
        const Renderer::FPassTarget SceneTarget{Target->GetSceneColor()->GetRenderTargetView(), Target->GetDepthView(), {0.0f, 0.0f, static_cast<float>(Target->GetWidth()), static_cast<float>(Target->GetHeight()), 0.0f, 1.0f}};
        Renderer::FMeshPassParameters OpaqueParameters{};
        OpaqueParameters.mTarget = SceneTarget;
        OpaqueParameters.mColorAttachments = {&SceneTarget.mColor, 1};
        OpaqueParameters.mViewProjection = Family.mView.mViewProjection;
        OpaqueParameters.mLandscapeLods = &LandscapeLods;
        OpaqueParameters.mOcclusionTarget = HzbOcclusion ? Target : nullptr;
        Core::TStaticArray<ID3D11RenderTargetView*, Renderer::GBuffer::AttachmentCount> Attachments{};

        if (!mForwardShading) {
            for (Index_t Index{}; Index < Attachments.size(); ++Index) {
                Attachments[Index] = Target->GetGBuffer()[Index]->GetRenderTargetView();
            }

            OpaqueParameters.mColorAttachments = Attachments;
        }

        const bool CheckerboardDrawn{Family.mCheckerboardBackground && CopyCheckerboardBackground(*Target->GetSceneColor())};
        ClearTarget(SceneTarget, CheckerboardDrawn ? nullptr : ClearColor);
        const bool Visualization{Engine::IsBufferVisualization(Family.mViewMode)};
        Core::TArray<Renderer::FMeshDrawCommand> LandscapeCommands{};
        const auto& Flags{Family.mShowFlags};
        const bool ShowLandscapeDebug{!Visualization && Family.mViewMode != Engine::EViewMode::Wireframe};
        const auto& Brush{Family.mLandscapeBrush};
        const bool HasLandscapeBrush{Brush.mRadiusInQuads > 0.0f && Brush.mQuadsPerTile > 0 && Brush.mLandscapeId.IsValid()};
        const bool CaptureLandscape{ShowLandscapeDebug && (Flags.mLandscapeLodColors || Flags.mLandscapeWireframeOnTop || HasLandscapeBrush)};
        OpaqueParameters.mLandscapeDebugCommands = CaptureLandscape ? &LandscapeCommands : nullptr;
        const bool DepthVisualization{Family.mViewMode == Engine::EViewMode::SceneDepth || Family.mViewMode == Engine::EViewMode::DepthOfFieldWeights};
        const bool AmbientOcclusionVisualization{Family.mViewMode == Engine::EViewMode::AmbientOcclusion};
        const bool ShowDecals{!Visualization || Family.mViewMode == Engine::EViewMode::WorldNormal || Family.mViewMode == Engine::EViewMode::BaseColor || Family.mViewMode == Engine::EViewMode::BaseColorAlpha || AmbientOcclusionVisualization};
        const bool DrawDecals{!mForwardShading && Family.mShowFlags.mPrimitives && !Scene->GetDecals().empty() && ShowDecals && Family.mViewMode != Engine::EViewMode::Wireframe};
        const bool MarkDecalReceivers{DrawDecals || Family.mViewMode == Engine::EViewMode::SceneStencil};
        const bool NeedsLighting{Family.mViewMode != Engine::EViewMode::Unlit && Family.mViewMode != Engine::EViewMode::Wireframe && Family.mViewMode != Engine::EViewMode::WorldNormal && !AmbientOcclusionVisualization};

        if (PhysicsBodies) {
            mContext->RSSetViewports(1, &SceneTarget.mViewport);
            mViewBuffer.Update(mContext.Get(), Family.mView.mViewProjection);
        } else if ((!NeedsLighting || PrepareLighting(Family)) && DrawMeshPass(*mOpaqueMeshPass, *Scene, Family, OpaqueParameters, MarkDecalReceivers)) {
            if (DrawDecals) {
                const Renderer::FGpuScope DecalScope{mGpuProfiler.get(), mContext.Get(), GpuDecals};
                mStats.mDrawCalls += mDecalPass->Render(mDevice.Get(), mContext.Get(), *Target, Family, Scene->GetDecals());
            }

            if (mDeferredLightingPass != nullptr && !DepthVisualization) {
                const Renderer::FGpuScope LightingScope{mGpuProfiler.get(), mContext.Get(), GpuDeferredLighting};
                mStats.mDrawCalls += mDeferredLightingPass->Render(mContext.Get(), *Target, SceneTarget, Family, mRasterizer.Get(), mShadowResources.get());
            }

            if (!LandscapeCommands.empty() && Flags.mLandscapeLodColors) {
                mStats.mDrawCalls += DrawLandscapeDebugPass(SceneTarget, LandscapeCommands, ELandscapeDebugMode::LodColors);
            }

            if (!LandscapeCommands.empty() && HasLandscapeBrush) {
                mStats.mDrawCalls += DrawLandscapeDebugPass(SceneTarget, LandscapeCommands, ELandscapeDebugMode::Brush, &Brush);
            }

            if (!LandscapeCommands.empty() && Flags.mLandscapeWireframeOnTop) {
                mStats.mDrawCalls += DrawLandscapeDebugPass(SceneTarget, LandscapeCommands, ELandscapeDebugMode::WireframeOnTop);
            }

            if (HzbOcclusion && !Visualization && !OcclusionPyramid.IsBuilt()) {
                BuildOcclusionPyramid(*Target, Family.mView.mViewProjection);
            }
        }

        mContext->OMSetRenderTargets(1, &SceneTarget.mColor, SceneTarget.mDepth);

        if (Family.mShowFlags.mSky && !Family.mView.mOrthographic && Family.mViewMode != Engine::EViewMode::Wireframe && !Visualization) {
            const Renderer::FGpuScope SkyScope{mGpuProfiler.get(), mContext.Get(), GpuSky};
            mStats.mDrawCalls += mSkyResources->Render(mDevice.Get(), mContext.Get(), SceneTarget, Family.mView, *Scene, Family.mPreviewSky);
        }

        // 그리드는 반투명 패스보다 먼저 그립니다. 깊이 기반 시각화에서는 후처리가 색상을 덮어쓰므로 그 뒤에 그립니다.
        const bool DrawGrid{Family.mGridSpacing > 0.0f && !AmbientOcclusionVisualization};

        if (DrawGrid && !DepthVisualization) {
            const Renderer::FGpuScope GridScope{mGpuProfiler.get(), mContext.Get(), GpuGrid};
            mStats.mDrawCalls += mGridResources->Render(mContext.Get(), SceneTarget, Family.mView, Family.mGridSpacing);
        }

        ID3D11RenderTargetView* RenderTarget{};

        const FVector4 LineView{Family.mView.mSize.x, Family.mView.mSize.y, 1.0f / std::max(Family.mView.mSize.x, 1.0f), 1.0f / std::max(Family.mView.mSize.y, 1.0f)};

        mLineViewBuffer.Update(mContext.Get(), LineView);

        const Renderer::FTranslucencyMeshPass::FRenderParameters TranslucencyParameters{mSpriteRenderer.get(), mTextRenderer.get(), mParticleRenderer.get(), mOverlayBlend.Get(), mDepthReadOnly.Get(), mDepthDisabled.Get(), mRasterizer.Get(), mWireframeRasterizer.Get(), &LandscapeLods, OcclusionPyramid.IsBuilt() ? &OcclusionPyramid : nullptr};

        if (!Visualization) {
            const Renderer::FGpuScope TranslucencyScope{mGpuProfiler.get(), mContext.Get(), GpuTranslucency};
            const auto Translucency{mTranslucencyMeshPass->Render(Family, false, TranslucencyParameters)};
            mStats.mDrawCalls += Translucency.mDrawCalls;
            mStats.mVisiblePrimitives += Translucency.mVisiblePrimitives;
        }

        // 에디터 요소와 다른 뷰는 이 뷰의 판정을 쓰지 않습니다.
        mActiveVisibility = nullptr;

        FinishLighting();

        {
            const Renderer::FGpuScope PostProcessScope{mGpuProfiler.get(), mContext.Get(), GpuPostProcess};
            mStats.mDrawCalls += mPostProcessResources->Render(mContext.Get(), *Target, Family, Scene->GetHeightFogs());
        }

        RenderTarget = Target->GetRenderTargetView();

        if (DrawGrid && DepthVisualization) {
            Renderer::FPassTarget OutputTarget{SceneTarget};
            OutputTarget.mColor = RenderTarget;
            mStats.mDrawCalls += mGridResources->Render(mContext.Get(), OutputTarget, Family.mView, Family.mGridSpacing);
        }

        mContext->OMSetRenderTargets(1, &RenderTarget, Target->GetDepthView());

        Renderer::FGpuScope EditorScope{mGpuProfiler.get(), mContext.Get(), GpuEditor};
        const auto Editor{mTranslucencyMeshPass->Render(Family, true, TranslucencyParameters)};
        mStats.mDrawCalls += Editor.mDrawCalls;
        mStats.mVisiblePrimitives += Editor.mVisiblePrimitives;

        if (Family.mEditorElements != nullptr) {
            DrawTriangles(Family.mEditorElements);
            DrawMeshes(Family.mEditorElements, true);
            DrawLines(Family.mEditorElements, true, false);
            DrawLines(Family.mEditorElements, true);
        }

        if (Family.mBackgroundOverlay != nullptr) {
            mContext->ClearDepthStencilView(Target->GetDepthView(), D3D11_CLEAR_DEPTH, 1.0f, 0);
            DrawMeshes(Family.mBackgroundOverlay, false);
            DrawLines(Family.mBackgroundOverlay, false);
        }

        if (Family.mEditorElements != nullptr) {
            mContext->ClearDepthStencilView(Target->GetDepthView(), D3D11_CLEAR_DEPTH, 1.0f, 0);
            DrawMeshes(Family.mEditorElements, false);
            DrawLines(Family.mEditorElements, false);
        }

        mStats.mDrawCalls += mTranslucencyMeshPass->RenderOverlayTexts(Family, TranslucencyParameters);

        mStats.mGpuBytes = Scene->GetPrimitiveCount() * sizeof(Renderer::FObjectConstants) + sizeof(FMatrix) + sizeof(Renderer::FEditorMeshConstants) + mLineBuffer.GetResourceBytes() + Target->GetResourceBytes();
        mStats.mGpuBytes += mTriangleBuffer.GetResourceBytes();
        mStats.mGpuBytes += mTextRenderer != nullptr ? mTextRenderer->GetResourceBytes() : 0;
		mStats.mGpuBytes += mGameUIRenderer != nullptr ? mGameUIRenderer->GetResourceBytes() : 0;
        mStats.mGpuBytes += mSpriteRenderer != nullptr ? mSpriteRenderer->GetResourceBytes() : 0;
        mStats.mGpuBytes += mParticleRenderer != nullptr ? mParticleRenderer->GetResourceBytes() : 0;
        mStats.mGpuBytes += mStats.mShadowAtlasBytes;
        mStats.mGpuBytes += Scene->GetLightmapResourceBytes();
        mStats.mGpuBytes += mMeshInstanceBuffer.GetResourceBytes();

        for (const auto& Mesh : mMeshes) {
            mStats.mGpuBytes += Mesh != nullptr ? Mesh->GetResourceBytes() : 0;
        }

        for (const auto& Mesh : mEditorMeshes) {
            mStats.mGpuBytes += Mesh != nullptr ? Mesh->GetResourceBytes() : 0;
        }

        mContext->OMSetRenderTargets(0, nullptr, nullptr);
        if (FullSizeTarget != Target) {
            const D3D11_VIEWPORT OutputViewport{0.0f, 0.0f, static_cast<float>(FullSizeTarget->GetWidth()), static_cast<float>(FullSizeTarget->GetHeight()), 0.0f, 1.0f};
            mContext->GSSetShader(nullptr, nullptr, 0);
            mContext->HSSetShader(nullptr, nullptr, 0);
            mContext->DSSetShader(nullptr, nullptr, 0);
            mContext->RSSetViewports(1, &OutputViewport);
            mPostProcessResources->RenderTexture(mContext.Get(), *Target->GetOutputColor(), *FullSizeTarget->GetOutputColor(), nullptr);
            mStats.mGpuBytes += FullSizeTarget->GetResourceBytes();
            ++mStats.mDrawCalls;
        }
        Views.Add();
        DrawCalls.Add(mStats.mDrawCalls - PreviousStats.mDrawCalls);
        Primitives.Add(mStats.mVisiblePrimitives - PreviousStats.mVisiblePrimitives);
        Uploads.Add(mStats.mTransformUpdates - PreviousStats.mTransformUpdates);
        GpuBytes.Set(static_cast<double>(mStats.mGpuBytes));
        Renderer::RendererStats::ShadowMaps.Add(mStats.mShadowMaps);
        Renderer::RendererStats::ShadowDrawCalls.Add(mStats.mShadowDrawCalls);
        Renderer::RendererStats::ShadowReducedLights.Add(mStats.mShadowReducedLights);
        Renderer::RendererStats::ShadowDroppedLights.Add(mStats.mShadowDroppedLights);
        Renderer::RendererStats::ShadowSkippedLights.Add(mStats.mShadowSkippedLights);
        Renderer::RendererStats::ShadowCachedTiles.Add(mStats.mShadowCachedTiles);
        Renderer::RendererStats::ShadowAtlasBytes.Set(static_cast<double>(mStats.mShadowAtlasBytes));
        Renderer::RendererStats::ShadowAllocatedBytes.Set(static_cast<double>(mStats.mShadowAllocatedBytes));
        Renderer::RendererStats::DirectionalLights.Add(mStats.mDirectionalLights);
        Renderer::RendererStats::PointLights.Add(mStats.mPointLights);
        Renderer::RendererStats::SpotLights.Add(mStats.mSpotLights);
    }

	// 씬 렌더링을 생략할 때 뷰포트 렌더 타깃을 안전하게 초기화
	void Renderer::FRenderer::ClearViewportRenderTarget(Engine::FRenderTarget* Target) {
		if (mContext == nullptr || Target == nullptr) {
			return;
		}

		Renderer::FDXRenderTarget* Native{dynamic_cast<Renderer::FDXRenderTarget*>(Target)};

		if (Native == nullptr) {
			return;
		}

		ID3D11RenderTargetView* RenderTarget{Native->GetRenderTargetView()};

		if (RenderTarget == nullptr) {
			return;
		}

		ID3D11ShaderResourceView* NullSRVs[8]{};
		mContext->PSSetShaderResources(0u, 8u, NullSRVs);
		mContext->OMSetRenderTargets(0u, nullptr, nullptr);

		const float ClearColor[4]{0.065f, 0.078f, 0.10f, 1.0f};
		mContext->ClearRenderTargetView(RenderTarget, ClearColor);

		if (ID3D11DepthStencilView* DepthView{Native->GetDepthView()}; DepthView != nullptr) {
			mContext->ClearDepthStencilView(DepthView, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0u);
		}
	}

	Core::TArray<float> FRenderer::GetViewportLineCaretOffsets(const Core::FString& Text, float& VisibleLeft) const {
		return mTextRenderer->GetLineCaretOffsets(Text, VisibleLeft);
	}

	// 후처리 완료 타깃 또는 초기화된 타깃 위에 뷰포트 UI를 독립 출력
	void Renderer::FRenderer::RenderViewportUI(Engine::FRenderTarget* Target, const Engine::FWidgetDrawList& DrawList, const FVector2& ViewportSize) {
		if (mDevice == nullptr || mContext == nullptr || mGameUIRenderer == nullptr || Target == nullptr || DrawList.IsEmpty() || ViewportSize.x <= 0.0f || ViewportSize.y <= 0.0f) {
			return;
		}

		Renderer::FDXRenderTarget* Native{dynamic_cast<Renderer::FDXRenderTarget*>(Target)};

		if (Native == nullptr) {
			return;
		}

		ID3D11RenderTargetView* RenderTarget{Native->GetRenderTargetView()};

		if (RenderTarget == nullptr) {
			return;
		}

		// 이전 패스의 셰이더 리소스 바인딩을 해제해 출력 타깃 충돌을 방지
		ID3D11ShaderResourceView* NullSRVs[8]{};
		mContext->PSSetShaderResources(0u, 8u, NullSRVs);
		mContext->OMSetRenderTargets(1u, &RenderTarget, nullptr);

		static Core::FStat GpuGameUi{"gpu", "Game UI", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
		const Renderer::FGpuScope GameUiScope{mGpuProfiler.get(), mContext.Get(), GpuGameUi};
		const Uint32 UIDrawCalls{mGameUIRenderer->Render(mDevice.Get(), mContext.Get(), DrawList, ViewportSize, mTextRenderer.get(), mOverlayBlend.Get(), mDepthDisabled.Get())};
		mStats.mDrawCalls += UIDrawCalls;

		if (mStats.mGpuBytes == 0) {
			mStats.mGpuBytes = Native->GetResourceBytes() + (mTextRenderer != nullptr ? mTextRenderer->GetResourceBytes() : 0) + mGameUIRenderer->GetResourceBytes();
		}

		mContext->PSSetShaderResources(0u, 8u, NullSRVs);
		mContext->OMSetRenderTargets(0u, nullptr, nullptr);
		mContext->VSSetShader(nullptr, nullptr, 0u);
		mContext->PSSetShader(nullptr, nullptr, 0u);
	}

    /**
     * @brief UI 렌더링에 사용할 백 버퍼와 뷰포트를 설정합니다.
     */
    void Renderer::FRenderer::BeginUiRender() {
        static Core::FStat GpuUi{"gpu", "Editor UI (ImGui)", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};

        // ImGui 드로는 이 함수가 끝난 뒤 호출자가 제출하므로 구간을 PresentFrame에서 닫습니다.
        if (mGpuProfiler != nullptr && mUiGpuScope == InvalidIndex) {
            mUiGpuScope = mGpuProfiler->BeginScope(mContext.Get(), GpuUi);
        }

        if (mShadowResources != nullptr) {
            mShadowResources->UpdatePreview(mContext.Get());
        }

        if (mBackBuffer != nullptr && mBackBuffer->HasResources()) {
            ID3D11RenderTargetView* Target{mBackBuffer->GetRenderTargetView()};

            mContext->OMSetRenderTargets(1, &Target, nullptr);

            constexpr float Clear[]{0.045f, 0.05f, 0.065f, 1.0f};

            mContext->ClearRenderTargetView(Target, Clear);
        }
    }

    /**
     * @brief 스왑 체인의 백 버퍼를 화면에 표시합니다.
     */
    void Renderer::FRenderer::Present() {
        PresentFrame();
    }

    bool Renderer::FRenderer::PresentFrame() {
        static Core::FStat PresentTime{"unit", "Present / VSync CPU", Core::EStatUnit::Milliseconds};
        const Core::FScopedStatTimer StatTimer{PresentTime};

        if (mSwapChain == nullptr) {
            return false;
        }

        if (mGpuProfiler != nullptr) {
            mGpuProfiler->EndScope(mContext.Get(), std::exchange(mUiGpuScope, InvalidIndex));
            mGpuProfiler->EndFrame(mContext.Get());
        }

        BOOL Fullscreen{FALSE};
        const bool AllowTearing{(!mVSyncEnabled || mAllowTearing) && mTearingSupported && SUCCEEDED(mSwapChain->GetFullscreenState(&Fullscreen, nullptr)) && Fullscreen == FALSE};
        const UINT SyncInterval{mVSyncEnabled && !AllowTearing ? 1u : 0u};
        const UINT Flags{AllowTearing ? DXGI_PRESENT_ALLOW_TEARING : 0u};

        const HRESULT Result{mSwapChain->Present(SyncInterval, Flags)};

        if (FAILED(Result)) {
            Core::ErrorHandler::Fatal("Renderer", "Presentation failed");
        }

        return Result == S_OK;
    }

    /**
     * @brief 렌더 타깃의 최종 컬러를 스왑 체인 백 버퍼에 복사합니다.
     */
    bool Renderer::FRenderer::CopyToBackBuffer(Engine::FRenderTarget* Target) {
        const auto* Native{dynamic_cast<Renderer::FDXRenderTarget*>(Target)};

        if (Native == nullptr || Native->GetOutputColor() == nullptr || mBackBuffer == nullptr || Native->GetWidth() != mWidth || Native->GetHeight() != mHeight) {
            return false;
        }

        ID3D11ShaderResourceView* Empty{};

        mContext->PSSetShaderResources(0, 1, &Empty);
        mContext->OMSetRenderTargets(0, nullptr, nullptr);
        mContext->CopyResource(mBackBuffer->GetTexture(), Native->GetOutputColor()->GetTexture());

        return true;
    }

    /**
     * @brief 렌더 타깃의 최종 색을 스테이징 텍스처로 복사해 WIC로 PNG를 씁니다.
     */
    bool Renderer::FRenderer::SaveRenderTargetPng(Engine::FRenderTarget* Target, const std::filesystem::path& Path) {
        const auto* Native{dynamic_cast<Renderer::FDXRenderTarget*>(Target)};

        if (Native == nullptr || Native->GetOutputColor() == nullptr || Native->GetOutputColor()->GetTexture() == nullptr) {
            return false;
        }

        ID3D11Texture2D* Source{Native->GetOutputColor()->GetTexture()};
        D3D11_TEXTURE2D_DESC Description{};
        Source->GetDesc(&Description);

        const bool Bgra{Description.Format == DXGI_FORMAT_B8G8R8A8_UNORM || Description.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB};
        const bool Rgba{Description.Format == DXGI_FORMAT_R8G8B8A8_UNORM || Description.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB};

        if (!Bgra && !Rgba) {
            return false;
        }

        D3D11_TEXTURE2D_DESC StagingDescription{Description};
        StagingDescription.Usage = D3D11_USAGE_STAGING;
        StagingDescription.BindFlags = 0;
        StagingDescription.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        StagingDescription.MiscFlags = 0;
        StagingDescription.MipLevels = 1;
        StagingDescription.ArraySize = 1;
        StagingDescription.SampleDesc = {1, 0};

        Microsoft::WRL::ComPtr<ID3D11Texture2D> Staging{};

        if (FAILED(mDevice->CreateTexture2D(&StagingDescription, nullptr, Staging.GetAddressOf()))) {
            return false;
        }

        mContext->CopySubresourceRegion(Staging.Get(), 0, 0, 0, 0, Source, 0, nullptr);

        D3D11_MAPPED_SUBRESOURCE Mapped{};

        if (FAILED(mContext->Map(Staging.Get(), 0, D3D11_MAP_READ, 0, &Mapped))) {
            return false;
        }

        // WIC PNG 인코더에는 BGRA로 넘기고, 알파는 불투명으로 채웁니다.
        const Uint32 Width{Description.Width};
        const Uint32 Height{Description.Height};
        std::vector<Uint8> Pixels(static_cast<std::size_t>(Width) * Height * 4);

        for (Uint32 Y{}; Y < Height; ++Y) {
            const Uint8* Row{static_cast<const Uint8*>(Mapped.pData) + static_cast<std::size_t>(Y) * Mapped.RowPitch};
            Uint8* Out{Pixels.data() + static_cast<std::size_t>(Y) * Width * 4};

            for (Uint32 X{}; X < Width; ++X) {
                const Uint8* In{Row + X * 4};
                Out[X * 4 + 0] = Bgra ? In[0] : In[2];
                Out[X * 4 + 1] = In[1];
                Out[X * 4 + 2] = Bgra ? In[2] : In[0];
                Out[X * 4 + 3] = 255;
            }
        }

        mContext->Unmap(Staging.Get(), 0);

        Microsoft::WRL::ComPtr<IWICImagingFactory> Factory{};
        Microsoft::WRL::ComPtr<IWICStream> Stream{};
        Microsoft::WRL::ComPtr<IWICBitmapEncoder> Encoder{};
        Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> Frame{};
        WICPixelFormatGUID Format{GUID_WICPixelFormat32bppBGRA};

        const bool Ok{SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(Factory.GetAddressOf())))
            && SUCCEEDED(Factory->CreateStream(Stream.GetAddressOf()))
            && SUCCEEDED(Stream->InitializeFromFilename(Path.wstring().c_str(), GENERIC_WRITE))
            && SUCCEEDED(Factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, Encoder.GetAddressOf()))
            && SUCCEEDED(Encoder->Initialize(Stream.Get(), WICBitmapEncoderNoCache))
            && SUCCEEDED(Encoder->CreateNewFrame(Frame.GetAddressOf(), nullptr))
            && SUCCEEDED(Frame->Initialize(nullptr))
            && SUCCEEDED(Frame->SetSize(Width, Height))
            && SUCCEEDED(Frame->SetPixelFormat(&Format))
            && IsEqualGUID(Format, GUID_WICPixelFormat32bppBGRA)
            && SUCCEEDED(Frame->WritePixels(Height, Width * 4, static_cast<UINT>(Pixels.size()), Pixels.data()))
            && SUCCEEDED(Frame->Commit())
            && SUCCEEDED(Encoder->Commit())};

        return Ok;
    }

    /**
     * @brief 비동기 프레젠테이션의 화면 찢김 허용 설정을 변경합니다.
     */
    bool Renderer::FRenderer::SetAllowTearing(bool Allow) {
        if (mSwapChain == nullptr || (Allow && !mTearingSupported)) {
            return false;
        }

        mAllowTearing = Allow;

        return true;
    }

    void Renderer::FRenderer::SetVSyncEnabled(bool Enabled) {
        mVSyncEnabled = Enabled;
    }

    bool Renderer::FRenderer::SetTextureAnisotropy(Uint32 Anisotropy) {
        if (mDevice == nullptr || Anisotropy < 1 || Anisotropy > 16) {
            return false;
        }

        D3D11_SAMPLER_DESC Description{};
        Description.Filter = Anisotropy == 1 ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_ANISOTROPIC;
        Description.MaxAnisotropy = Anisotropy;
        Description.ComparisonFunc = D3D11_COMPARISON_NEVER;
        Description.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        Description.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        Description.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        Description.MaxLOD = D3D11_FLOAT32_MAX;

        Microsoft::WRL::ComPtr<ID3D11SamplerState> Wrap{};
        Microsoft::WRL::ComPtr<ID3D11SamplerState> Clamp{};
        if (FAILED(mDevice->CreateSamplerState(&Description, Wrap.GetAddressOf()))) {
            return false;
        }
        Description.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        Description.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        Description.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        if (FAILED(mDevice->CreateSamplerState(&Description, Clamp.GetAddressOf()))) {
            return false;
        }

        mMaterialSampler = std::move(Wrap);
        mMaterialClampSampler = std::move(Clamp);
        return true;
    }

    /**
     * @brief 화면 찢김을 허용하도록 설정했는지 반환합니다.
     */
    bool Renderer::FRenderer::IsTearingAllowed() const {
        return mAllowTearing;
    }

    /**
     * @brief 현재 DXGI 환경이 화면 찢김 허용을 지원하는지 반환합니다.
     */
    bool Renderer::FRenderer::IsTearingSupported() const {
        return mTearingSupported;
    }

    /**
     * @brief Direct3D 11 장치의 비소유 주소를 반환합니다.
     */
    void* Renderer::FRenderer::GetNativeDevice() const {
        return mDevice.Get();
    }

    /**
     * @brief Direct3D 11 즉시 컨텍스트의 비소유 주소를 반환합니다.
     */
    void* Renderer::FRenderer::GetNativeContext() const {
        return mContext.Get();
    }

    /**
     * @brief 프레임 렌더링 통계를 반환합니다.
     */
    RenderCore::FRenderStats Renderer::FRenderer::GetStats() const {
        return mStats;
    }

    /**
     * @brief 현재 그림자 아틀라스의 검사 정보를 반환합니다.
     */
    RenderCore::FShadowAtlasView Renderer::FRenderer::GetShadowAtlasView() const {
        return mShadowResources != nullptr ? mShadowResources->GetView() : RenderCore::FShadowAtlasView{};
    }

    /**
     * @brief 콘솔에서 조절하는 그림자 렌더링 옵션을 반환합니다.
     */
    RenderCore::FShadowSettings Renderer::FRenderer::GetShadowSettings() const {
        return mShadowSettings;
    }

    /**
     * @brief 콘솔에서 조절하는 그림자 렌더링 옵션을 변경합니다.
     */
    void Renderer::FRenderer::SetShadowSettings(const RenderCore::FShadowSettings& Settings) {
        mShadowSettings = Settings;
    }

    /**
     * @brief 불투명 패스 앞에 깊이 프리패스를 그리는지 반환합니다.
     */
    bool Renderer::FRenderer::IsDepthPrepassEnabled() const {
        return mDepthPrepass;
    }

    /**
     * @brief 불투명 패스 앞에 깊이 프리패스를 그릴지 정합니다.
     */
    void Renderer::FRenderer::SetDepthPrepassEnabled(bool Enabled) {
        mDepthPrepass = Enabled;
    }

    /**
     * @brief 스켈레탈 메시를 GPU 스킨 캐시로 미리 변형하는지 반환합니다.
     */
    bool Renderer::FRenderer::IsSkinCacheEnabled() const {
        return mSkinCache;
    }

    /**
     * @brief 스켈레탈 메시를 GPU 스킨 캐시로 미리 변형할지 정합니다.
     */
    void Renderer::FRenderer::SetSkinCacheEnabled(bool Enabled) {
        mSkinCache = Enabled;
    }

    /**
     * @brief 거리에 따라 단순화한 메시 LOD를 고르는지 반환합니다.
     */
    bool Renderer::FRenderer::IsMeshLodEnabled() const {
        return mMeshLod;
    }

    /**
     * @brief 거리에 따라 단순화한 메시 LOD를 고를지 정합니다.
     */
    void Renderer::FRenderer::SetMeshLodEnabled(bool Enabled) {
        mMeshLod = Enabled;
    }

    /**
     * @brief 현재 프레임의 HZB 가림 컬링을 사용하는지 반환합니다.
     */
    bool Renderer::FRenderer::IsHzbOcclusionEnabled() const {
        return mHzbOcclusionCulling;
    }

    /**
     * @brief 현재 프레임의 HZB 가림 컬링을 설정합니다.
     */
    void Renderer::FRenderer::SetHzbOcclusionEnabled(bool Enabled) {
        mHzbOcclusionCulling = Enabled;
    }

    /**
     * @brief 지금 그리는 카메라 뷰의 절두체 판정 결과를 반환합니다.
     */
    const Renderer::FViewVisibility* Renderer::FRenderer::GetActiveVisibility() const {
        return mActiveVisibility;
    }

    /**
     * @brief 변경된 셰이더를 다시 컴파일하고 필요한 GPU 셰이더를 갱신합니다.
     */
    bool Renderer::FRenderer::ReloadChangedShaders() {
        return ReloadShaders(false);
    }

    bool Renderer::FRenderer::ReloadAllShaders() {
        return ReloadShaders(true);
    }

    bool Renderer::FRenderer::ReloadShaders(bool ForceCompile) {
        if (mDevice == nullptr) {
            return false;
        }

        Core::TArray<CoreUObject::TObjectRef<RenderCore::UShader>> ChangedShaders{};
        Core::FString Diagnostics{};
        const bool Success{ForceCompile ? mShaderManager.ReloadAll(ChangedShaders, Diagnostics) : mShaderManager.ReloadChanged(ChangedShaders, Diagnostics)};

        mShadersDirty = mShadersDirty || !ChangedShaders.empty();

        if (!Diagnostics.empty()) {
            Core::ErrorHandler::Report("Shader", Diagnostics, Core::ErrorHandler::EErrorLevel::Warning);
        }

        bool PipelinesReady{true};

        if (Success) {
            mPipelineLookup.clear();

            for (auto Iterator{mMaterialPipelines.begin()}; Iterator != mMaterialPipelines.end();) {
                if (Iterator->second == nullptr || !Iterator->second->HasResources()) {
                    Iterator = mMaterialPipelines.erase(Iterator);

                    continue;
                }

                Core::FString Error{};

                if (!Iterator->second->IsCurrent() && !Iterator->second->CreateResources(mDevice.Get(), Error)) {
                    Core::ErrorHandler::Report("Material", Error, Core::ErrorHandler::EErrorLevel::Warning);

                    PipelinesReady = false;
                }

                ++Iterator;
            }
        }

        return Success && (!mShadersDirty || CreateShaders()) && PipelinesReady;
    }

    Core::TArray<RenderCore::FShaderDescription> Renderer::FRenderer::GetShaderValidationTargets(const std::filesystem::path& Path) const {
        return mShaderManager.GetSourceVariants(Path);
    }

    /**
     * @brief 폰트 메트릭으로 텍스트의 로컬 평면 경계를 계산합니다.
     */
    bool Renderer::FRenderer::GetTextBounds(const Core::FString& Text, FVector2& Minimum, FVector2& Maximum) const {
        return mTextRenderer != nullptr && mTextRenderer->GetBounds(Text, Minimum, Maximum);
    }

    /**
     * @brief 프로젝트 HLSL 소스를 지정한 진입점과 프로파일로 컴파일합니다.
     */
    bool Renderer::FRenderer::Compile(const std::filesystem::path& Source, const char* Entry, const char* Target, CoreUObject::TObjectRef<RenderCore::UShader>& Code) {
        RenderCore::FShaderDescription Description{};
        Description.mSourcePath = mShaderDirectory / Source;
        Description.mIncludeDirectories = {mShaderDirectory};
        Description.mEntryPoint = Entry;
        Description.mTargetProfile = Target;

#ifdef _DEBUG
        Description.mCompileFlags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
        Description.mCompileFlags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif

        Core::LoadingStatus::ReportFile("Loading", Description.mSourcePath);

        Core::FString Diagnostics{};

        Code = mShaderManager.Load(Description, Diagnostics);

        if (!Diagnostics.empty()) {
            Core::ErrorHandler::Report("Shader", Diagnostics, Code != nullptr ? Core::ErrorHandler::EErrorLevel::Warning : Core::ErrorHandler::EErrorLevel::Error);
        }

        return Code != nullptr;
    }

    /**
     * @brief 장면 렌더링에 사용할 셰이더와 입력 레이아웃을 생성합니다.
     */
    bool Renderer::FRenderer::CreateShaders() {
        CoreUObject::TObjectRef<RenderCore::UShader> VertexCode{};
        CoreUObject::TObjectRef<RenderCore::UShader> PixelCode{};
        CoreUObject::TObjectRef<RenderCore::UShader> ComputeCode{};
        Microsoft::WRL::ComPtr<ID3D11VertexShader> LineVertex{};
        Microsoft::WRL::ComPtr<ID3D11PixelShader> LinePixel{};
        Microsoft::WRL::ComPtr<ID3D11InputLayout> LineLayout{};
        Microsoft::WRL::ComPtr<ID3D11VertexShader> TriangleVertex{};
        Microsoft::WRL::ComPtr<ID3D11InputLayout> TriangleLayout{};
        Microsoft::WRL::ComPtr<ID3D11VertexShader> GizmoVertex{};
        Microsoft::WRL::ComPtr<ID3D11PixelShader> GizmoPixel{};
        Microsoft::WRL::ComPtr<ID3D11InputLayout> OverlayLayout{};

        if (!Compile(LineShader, "VertexMain", "vs_5_0", VertexCode) || !Compile(LineShader, "PixelMain", "ps_5_0", PixelCode)) {
            return false;
        }

        const Core::TStaticArray<D3D11_INPUT_ELEMENT_DESC, 3> LineElements{{{"START", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Renderer::FLineVertex, mStartAndWidth), D3D11_INPUT_PER_INSTANCE_DATA, 1}, {"END", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Renderer::FLineVertex, mEnd), D3D11_INPUT_PER_INSTANCE_DATA, 1}, {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Renderer::FLineVertex, mColor), D3D11_INPUT_PER_INSTANCE_DATA, 1}}};

        if (FAILED(mDevice->CreateVertexShader(VertexCode->GetByteCode().data(), VertexCode->GetByteCode().size(), nullptr, LineVertex.GetAddressOf())) || FAILED(mDevice->CreatePixelShader(PixelCode->GetByteCode().data(), PixelCode->GetByteCode().size(), nullptr, LinePixel.GetAddressOf())) || FAILED(mDevice->CreateInputLayout(LineElements.data(), static_cast<UINT>(LineElements.size()), VertexCode->GetByteCode().data(), VertexCode->GetByteCode().size(), LineLayout.GetAddressOf()))) {
            Core::ErrorHandler::Report("Renderer", "Line pipeline allocation failed", Core::ErrorHandler::EErrorLevel::Error);

            return false;
        }

        VertexCode.Reset();
        PixelCode.Reset();

        if (!Compile(LineShader, "TriangleVertexMain", "vs_5_0", VertexCode)) {
            return false;
        }

        const Core::TStaticArray<D3D11_INPUT_ELEMENT_DESC, 2> TriangleElements{{{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Engine::FDrawVertex, mPosition), D3D11_INPUT_PER_VERTEX_DATA, 0}, {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Engine::FDrawVertex, mColor), D3D11_INPUT_PER_VERTEX_DATA, 0}}};

        if (FAILED(mDevice->CreateVertexShader(VertexCode->GetByteCode().data(), VertexCode->GetByteCode().size(), nullptr, TriangleVertex.GetAddressOf())) || FAILED(mDevice->CreateInputLayout(TriangleElements.data(), static_cast<UINT>(TriangleElements.size()), VertexCode->GetByteCode().data(), VertexCode->GetByteCode().size(), TriangleLayout.GetAddressOf()))) {
            Core::ErrorHandler::Report("Renderer", "Triangle overlay pipeline allocation failed", Core::ErrorHandler::EErrorLevel::Error);

            return false;
        }

        if (!Compile(GizmoShader, "VertexMain", "vs_5_0", VertexCode) || !Compile(GizmoShader, "PixelMain", "ps_5_0", PixelCode)) {
            return false;
        }

        const Core::TStaticArray<D3D11_INPUT_ELEMENT_DESC, 1> OverlayElements{{{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}}};

        if (FAILED(mDevice->CreateVertexShader(VertexCode->GetByteCode().data(), VertexCode->GetByteCode().size(), nullptr, GizmoVertex.GetAddressOf())) || FAILED(mDevice->CreatePixelShader(PixelCode->GetByteCode().data(), PixelCode->GetByteCode().size(), nullptr, GizmoPixel.GetAddressOf())) || FAILED(mDevice->CreateInputLayout(OverlayElements.data(), static_cast<UINT>(OverlayElements.size()), VertexCode->GetByteCode().data(), VertexCode->GetByteCode().size(), OverlayLayout.GetAddressOf()))) {
            Core::ErrorHandler::Report("Renderer", "Gizmo pipeline allocation failed", Core::ErrorHandler::EErrorLevel::Error);

            return false;
        }

        if (!Compile("Text.hlsl", "VertexMain", "vs_5_0", VertexCode) || !Compile("Text.hlsl", "PixelMain", "ps_5_0", PixelCode) || !mTextRenderer->CreateShaders(mDevice.Get(), VertexCode->GetByteCode(), PixelCode->GetByteCode())) {
            return false;
        }

		if (!Compile("GameUI.hlsl", "VertexMain", "vs_5_0", VertexCode) || !Compile("GameUI.hlsl", "PixelMain", "ps_5_0", PixelCode) || !mGameUIRenderer->CreateShaders(mDevice.Get(), VertexCode->GetByteCode(), PixelCode->GetByteCode())) {
			return false;
		}

        if (!Compile("Sprite.hlsl", "VertexMain", "vs_5_0", VertexCode) || !Compile("Sprite.hlsl", "PixelMain", "ps_5_0", PixelCode) || !mSpriteRenderer->CreateShaders(mDevice.Get(), VertexCode->GetByteCode(), PixelCode->GetByteCode())) {
            return false;
        }

        std::error_code ParticleShaderError{};
        const auto SpriteSource{mShaderDirectory / "ParticleSprite.hlsl"};
        const auto TrailSource{mShaderDirectory / "ParticleTrail.hlsl"};

        if (std::filesystem::is_regular_file(SpriteSource, ParticleShaderError)) {
            if (!Compile(SpriteSource, "VertexMain", "vs_5_0", VertexCode) || !Compile(SpriteSource, "PixelMain", "ps_5_0", PixelCode) || !mParticleRenderer->CreateShaders(mDevice.Get(), VertexCode->GetByteCode(), PixelCode->GetByteCode())) {
                return false;
            }
        } else {
            Core::ErrorHandler::Report("Renderer", "ParticleSprite.hlsl is missing; sprite particles are not drawn", Core::ErrorHandler::EErrorLevel::Warning);
        }

        if (std::filesystem::is_regular_file(TrailSource, ParticleShaderError)) {
            if (!Compile(TrailSource, "VertexMain", "vs_5_0", VertexCode) || !Compile(TrailSource, "PixelMain", "ps_5_0", PixelCode) || !mParticleRenderer->CreateTrailShaders(mDevice.Get(), VertexCode->GetByteCode(), PixelCode->GetByteCode())) {
                return false;
            }
        } else {
            Core::ErrorHandler::Report("Renderer", "ParticleTrail.hlsl is missing; beam and ribbon particles are not drawn", Core::ErrorHandler::EErrorLevel::Warning);
        }

        if (!Compile("PostProcess.hlsl", "VertexMain", "vs_5_0", VertexCode) || !Compile("PostProcess.hlsl", "PixelMain", "ps_5_0", PixelCode) || !mPostProcessResources->CreateShaders(mDevice.Get(), VertexCode->GetByteCode(), PixelCode->GetByteCode())) {
            return false;
        }

        // DOF 셰이더를 갖고 있지 않은 기존 프로젝트도 기존 후처리로 열 수 있습니다.
        std::error_code ShaderFileError{};
        if (std::filesystem::is_regular_file(mShaderDirectory / "DepthOfField.hlsl", ShaderFileError)) {
            CoreUObject::TObjectRef<RenderCore::UShader> SeparateCode{};
            CoreUObject::TObjectRef<RenderCore::UShader> BlurCode{};
            CoreUObject::TObjectRef<RenderCore::UShader> CompositeCode{};

            if (!Compile("DepthOfField.hlsl", "SeparateDepthOfField", "ps_5_0", SeparateCode) ||
                !Compile("DepthOfField.hlsl", "BlurDepthOfField", "ps_5_0", BlurCode) ||
                !Compile("DepthOfField.hlsl", "CompositeDepthOfField", "ps_5_0", CompositeCode) ||
                !mPostProcessResources->CreateDepthOfFieldShaders(mDevice.Get(), SeparateCode->GetByteCode(), BlurCode->GetByteCode(), CompositeCode->GetByteCode())) {
                return false;
            }
        }

        if (mDecalPass != nullptr && (!Compile("Decal.hlsl", "VertexMain", "vs_5_0", VertexCode) || !Compile("Decal.hlsl", "PixelMain", "ps_5_0", PixelCode) || !mDecalPass->CreateShaders(mDevice.Get(), VertexCode->GetByteCode(), PixelCode->GetByteCode()))) {
            return false;
        }

        if (mDeferredLightingPass != nullptr) {
            CoreUObject::TObjectRef<RenderCore::UShader> DirectionalProjectionCode{};
            CoreUObject::TObjectRef<RenderCore::UShader> AmbientOcclusionCode{};

            if (!Compile("DeferredLighting.hlsl", "VertexMain", "vs_5_0", VertexCode) || !Compile("DeferredLighting.hlsl", "PixelMain", "ps_5_0", PixelCode) || !Compile("DeferredLighting.hlsl", "DirectionalShadowProjection", "ps_5_0", DirectionalProjectionCode) || !Compile("DeferredLighting.hlsl", "AmbientOcclusionMain", "ps_5_0", AmbientOcclusionCode) || !mDeferredLightingPass->CreateShaders(mDevice.Get(), VertexCode->GetByteCode(), PixelCode->GetByteCode(), DirectionalProjectionCode->GetByteCode(), AmbientOcclusionCode->GetByteCode())) {
                return false;
            }
        }

        if (!Compile("Sky.hlsl", "VertexMain", "vs_5_0", VertexCode) || !Compile("Sky.hlsl", "PixelMain", "ps_5_0", PixelCode) || !mSkyResources->CreateShaders(mDevice.Get(), VertexCode->GetByteCode(), PixelCode->GetByteCode())) {
            return false;
        }

        if (!Compile("SkyAtmosphere.hlsl", "PixelMainAtmosphere", "ps_5_0", PixelCode) || !mSkyResources->CreateAtmosphereShader(mDevice.Get(), PixelCode->GetByteCode())) {
            return false;
        }

        if (!Compile("Grid.hlsl", "VertexMain", "vs_5_0", VertexCode) || !Compile("Grid.hlsl", "PixelMain", "ps_5_0", PixelCode) || !mGridResources->CreateShaders(mDevice.Get(), VertexCode->GetByteCode(), PixelCode->GetByteCode())) {
            return false;
        }

        if (!Compile("TileLightCulling.hlsl", "ComputeMain", "cs_5_0", ComputeCode) || !mLightingResources->CreateShaders(mDevice.Get(), ComputeCode->GetByteCode())) {
            return false;
        }

        // 스킨 캐시 셰이더가 없으면 정점 셰이더 스키닝으로 그립니다.
        if (!Compile("GpuSkinCache.hlsl", "ComputeMain", "cs_5_0", ComputeCode) || !mGpuSkinCache->CreateShaders(mDevice.Get(), ComputeCode->GetByteCode())) {
            Core::ErrorHandler::Report("Renderer", "GPU skin cache shader is unavailable; skeletal meshes are skinned in the vertex shader", Core::ErrorHandler::EErrorLevel::Warning);
        }

        // HZB 셰이더가 없으면 가림 컬링 없이 절두체 컬링만 합니다.
        CoreUObject::TObjectRef<RenderCore::UShader> HzbBuildCode{};
        CoreUObject::TObjectRef<RenderCore::UShader> HzbReduceCode{};
        CoreUObject::TObjectRef<RenderCore::UShader> HzbCullCode{};

        if (!Compile("HzbBuild.hlsl", "ComputeMain", "cs_5_0", HzbBuildCode) || !Compile("HzbBuild.hlsl", "ReduceMain", "cs_5_0", HzbReduceCode) || !Compile("HzbCull.hlsl", "ComputeMain", "cs_5_0", HzbCullCode) || !mHzbOcclusion->CreateShaders(mDevice.Get(), HzbBuildCode->GetByteCode(), HzbReduceCode->GetByteCode(), HzbCullCode->GetByteCode())) {
            Core::ErrorHandler::Report("Renderer", "HZB occlusion shader is unavailable; occlusion culling is disabled", Core::ErrorHandler::EErrorLevel::Warning);
        }

        Microsoft::WRL::ComPtr<ID3D11VertexShader> DepthClearVertex{};

        if (!Compile("Depth.hlsl", "ClearMain", "vs_5_0", VertexCode) || FAILED(mDevice->CreateVertexShader(VertexCode->GetByteCode().data(), VertexCode->GetByteCode().size(), nullptr, DepthClearVertex.GetAddressOf()))) {
            Core::ErrorHandler::Report("Renderer", "Depth clear shader allocation failed", Core::ErrorHandler::EErrorLevel::Error);

            return false;
        }

        Microsoft::WRL::ComPtr<ID3D11VertexShader> DepthCopyVertex{};
        Microsoft::WRL::ComPtr<ID3D11PixelShader> DepthCopyPixel{};

        if (!Compile("Depth.hlsl", "CopyVertexMain", "vs_5_0", VertexCode) || FAILED(mDevice->CreateVertexShader(VertexCode->GetByteCode().data(), VertexCode->GetByteCode().size(), nullptr, DepthCopyVertex.GetAddressOf())) || !Compile("Depth.hlsl", "CopyPixelMain", "ps_5_0", VertexCode) || FAILED(mDevice->CreatePixelShader(VertexCode->GetByteCode().data(), VertexCode->GetByteCode().size(), nullptr, DepthCopyPixel.GetAddressOf()))) {
            Core::ErrorHandler::Report("Renderer", "Depth copy shader allocation failed", Core::ErrorHandler::EErrorLevel::Error);

            return false;
        }

        mDepthClearVertexShader = std::move(DepthClearVertex);
        mDepthCopyVertexShader = std::move(DepthCopyVertex);
        mDepthCopyPixelShader = std::move(DepthCopyPixel);
        mLineVertexShader = std::move(LineVertex);
        mLinePixelShader = std::move(LinePixel);
        mLineLayout = std::move(LineLayout);
        mTriangleVertexShader = std::move(TriangleVertex);
        mTriangleLayout = std::move(TriangleLayout);
        mGizmoVertexShader = std::move(GizmoVertex);
        mGizmoPixelShader = std::move(GizmoPixel);
        mOverlayLayout = std::move(OverlayLayout);
        mShadersDirty = false;

        return true;
    }

    /**
     * @brief 스왑 체인을 조정하고 백 버퍼 렌더 타깃 뷰를 생성합니다.
     */
    bool Renderer::FRenderer::CreateBackBuffer(Uint32 Width, Uint32 Height) {
        mContext->OMSetRenderTargets(0, nullptr, nullptr);
        mBackBuffer.reset();

        const UINT Flags{mTearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u};

        const HRESULT Result{mSwapChain->ResizeBuffers(0, Width, Height, DXGI_FORMAT_UNKNOWN, Flags)};

        if (FAILED(Result)) {
            MACAW_LOG(LogRenderer, Error, "Cannot resize the swap chain to {}x{} (HRESULT 0x{:08X}).", Width, Height, static_cast<Uint32>(Result));
            Core::ErrorHandler::Fatal("Renderer", "Swap chain resize failed");
        }

        Microsoft::WRL::ComPtr<ID3D11Texture2D> Texture{};
        auto BackBuffer{CoreUObject::NewObject<Asset::UTexture2D>()};

        if (FAILED(mSwapChain->GetBuffer(0, IID_PPV_ARGS(Texture.GetAddressOf()))) || !BackBuffer->AttachResource(Texture.Get(), Asset::ETextureUsage::RenderTarget)) {
            MACAW_LOG(LogRenderer, Error, "Cannot acquire a {}x{} back buffer.", Width, Height);
            Core::ErrorHandler::Fatal("Renderer", "Back buffer allocation failed");
        }

        mBackBuffer = std::move(BackBuffer);
        mWidth = Width;
        mHeight = Height;

        return true;
    }

    /**
     * @brief 메시·선분·기즈모 셰이더, 입력 레이아웃과 고정 파이프라인 상태를 생성합니다.
     */
    bool Renderer::FRenderer::CreatePipeline() {
        mLandscapeRenderSystem = std::make_unique<FLandscapeRenderSystem>();
        mLightingResources = std::make_unique<Renderer::FLightingResources>();
        mGpuSkinCache = std::make_unique<Renderer::FGpuSkinCache>();
        mHzbOcclusion = std::make_unique<Renderer::FHzbOcclusion>();
        mViewVisibility = std::make_unique<Renderer::FViewVisibility>();
        mShadowResources = std::make_unique<Renderer::FShadowResources>();
        mShadowDepthPass = std::make_unique<Renderer::FShadowDepthPass>(*this, mDevice.Get(), mContext.Get(), mMeshes);
        mOpaqueMeshPass = std::make_unique<Renderer::FOpaqueMeshPass>(*this, mDevice.Get(), mContext.Get(), mMeshes);
        mTranslucencyMeshPass = std::make_unique<Renderer::FTranslucencyMeshPass>(*this, mDevice.Get(), mContext.Get(), mMeshes);
        mTextRenderer = std::make_unique<Renderer::FTextRenderer>();
		mGameUIRenderer = std::make_unique<Renderer::FGameUIRenderer>();
        mSpriteRenderer = std::make_unique<Renderer::FSpriteRenderer>();
        mParticleRenderer = std::make_unique<Renderer::FParticleRenderer>();
        mPostProcessResources = std::make_unique<Renderer::FPostProcessResources>();
        mSkyResources = std::make_unique<Renderer::FSkyResources>();
        mGridResources = std::make_unique<Renderer::FGridResources>();

        if (!mShadowDepthPass->Initialize()) {
            return false;
        }

        D3D11_BLEND_DESC Blend{};
        Blend.RenderTarget[0] = {true, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};

        if (FAILED(mDevice->CreateBlendState(&Blend, mOverlayBlend.GetAddressOf()))) {
            return false;
        }

        D3D11_BLEND_DESC AdditiveBlend{Blend};
        AdditiveBlend.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;

        if (FAILED(mDevice->CreateBlendState(&AdditiveBlend, mAdditiveBlend.GetAddressOf()))) {
            return false;
        }

        if (!mPostProcessResources->Initialize(mDevice.Get())) {
            return false;
        }

        if (!mForwardShading) {
            mDecalPass = std::make_unique<Renderer::FDecalPass>();
            mDeferredLightingPass = std::make_unique<Renderer::FDeferredLightingPass>();

            if (!mDecalPass->Initialize(mDevice.Get(), Blend) || !mDeferredLightingPass->Initialize(mDevice.Get())) {
                return false;
            }
        }

        if (!mGridResources->Initialize(mDevice.Get())) {
            return false;
        }

        const auto& EngineContent{mAssets->GetEngineContentRoot()};

        if (!mSkyResources->Initialize(mDevice.Get(), EngineContent / "Sky/Epic_BlueSunset_EquiRect_flat.dds.masset", EngineContent / "Sky/PreviewCourtyard.dds.masset")) {
            return false;
        }

        if (!mSpriteRenderer->Initialize(mDevice.Get()) || !mParticleRenderer->Initialize(mDevice.Get())) {
            return false;
        }

        const std::filesystem::path FontPath{"Fonts/Default.json"};
        const auto ProjectFontPath{mAssets->GetContentRoot() / FontPath};
        std::error_code FontPathError{};
        bool ProjectFontReady{};

        if (std::filesystem::is_regular_file(ProjectFontPath, FontPathError)) {
            ProjectFontReady = mTextRenderer->Initialize(mDevice.Get(), ProjectFontPath);
            if (!ProjectFontReady) {
                MACAW_LOG(LogRenderer, Warning, "Cannot load the project font atlas '{}'. Using the engine font.", Core::FilePath::ToGenericUtf8(ProjectFontPath));
            }
        }

        if (!ProjectFontReady && !mTextRenderer->Initialize(mDevice.Get(), EngineContent / FontPath)) {
            MACAW_LOG(LogRenderer, Error, "Cannot load the engine font atlas '{}'.", Core::FilePath::ToGenericUtf8(EngineContent / FontPath));
            return false;
        }

        if (!mGameUIRenderer->Initialize(mDevice.Get())) {
            return false;
        }

        if (!CreateShaders()) {
            return false;
        }

        mDefaultMaterial = CoreUObject::NewObject<Asset::UMaterial>();
        mDefaultMaterial->SetShader(RenderCore::UShader::GetDefault());
        mDefaultMaterialTexture = CoreUObject::NewObject<Asset::UTexture2D>();

        if (!mDefaultMaterialTexture->SetPixels(1, 1, Asset::ETextureFormat::RGBA8, Core::TArray<Uint8>{255, 255, 255, 255}) || !mDefaultMaterialTexture->CreateResources(mDevice.Get()) || GetMaterialPipeline(*mDefaultMaterial) == nullptr) {
            return false;
        }

        if (!SetTextureAnisotropy(1)) {
            return false;
        }

        Core::FString BufferError{};

        if (!mLandscapeLodBuffer.Create(mDevice.Get(), BufferError) || !mLandscapeBrushBuffer.Create(mDevice.Get(), BufferError) || !mLandscapeWeightmapBuffer.Create(mDevice.Get(), BufferError)) {
            return false;
        }

        if (!mViewBuffer.Create(mDevice.Get(), BufferError)) {
            Core::ErrorHandler::Fatal("Renderer", "View buffer allocation failed");
        }

        if (!mLineViewBuffer.Create(mDevice.Get(), BufferError)) {
            return false;
        }

        if (!mEditorMeshBuffer.Create(mDevice.Get(), BufferError)) {
            Core::ErrorHandler::Fatal("Renderer", "Editor mesh constant buffer allocation failed");
        }

        D3D11_RASTERIZER_DESC Rasterizer{};
        Rasterizer.FillMode = D3D11_FILL_SOLID;
        Rasterizer.CullMode = D3D11_CULL_NONE;
        Rasterizer.DepthClipEnable = true;
        Rasterizer.AntialiasedLineEnable = true;

        if (FAILED(mDevice->CreateRasterizerState(&Rasterizer, mRasterizer.GetAddressOf()))) {
            Core::ErrorHandler::Fatal("Renderer", "Rasterizer allocation failed");
        }

        Rasterizer.FillMode = D3D11_FILL_WIREFRAME;

        if (FAILED(mDevice->CreateRasterizerState(&Rasterizer, mWireframeRasterizer.GetAddressOf()))) {
            return false;
        }

        Rasterizer.FillMode = D3D11_FILL_SOLID;
        Rasterizer.AntialiasedLineEnable = false;
        Rasterizer.ScissorEnable = true;

        if (FAILED(mDevice->CreateRasterizerState(&Rasterizer, mScissorRasterizer.GetAddressOf()))) {
            return false;
        }

        D3D11_DEPTH_STENCIL_DESC Depth{};
        Depth.DepthEnable = true;
        Depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        Depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;

        if (FAILED(mDevice->CreateDepthStencilState(&Depth, mDepthEnabled.GetAddressOf()))) {
            Core::ErrorHandler::Fatal("Renderer", "Depth state allocation failed");
        }

        D3D11_DEPTH_STENCIL_DESC GBufferDepth{Depth};
        GBufferDepth.StencilEnable = true;
        GBufferDepth.StencilWriteMask = Renderer::GBuffer::ReceivesDecals | Renderer::GBuffer::Surface | Renderer::GBuffer::Prelit;
        GBufferDepth.FrontFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS};
        GBufferDepth.BackFace = GBufferDepth.FrontFace;

        if (!mForwardShading && FAILED(mDevice->CreateDepthStencilState(&GBufferDepth, mGBufferDepth.GetAddressOf()))) {
            return false;
        }

        Depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;

        if (FAILED(mDevice->CreateDepthStencilState(&Depth, mDepthReadOnly.GetAddressOf()))) {
            Core::ErrorHandler::Fatal("Renderer", "Depth state allocation failed");
        }

        Depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        Depth.DepthFunc = D3D11_COMPARISON_ALWAYS;

        if (FAILED(mDevice->CreateDepthStencilState(&Depth, mDepthAlways.GetAddressOf()))) {
            Core::ErrorHandler::Fatal("Renderer", "Depth state allocation failed");
        }

        Depth.DepthEnable = false;
        Depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        Depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;

        Core::ErrorHandler::ReportHRESULT(mDevice->CreateDepthStencilState(&Depth, mDepthDisabled.GetAddressOf()), "Renderer", "Depth state allocation failed", Core::ErrorHandler::EErrorLevel::Critical);

        return true;
    }

    /**
     * @brief 월드 선은 깊이를 기록하고 편집 오버레이 선은 깊이 검사 없이 그립니다.
     */
    void Renderer::FRenderer::DrawLines(const Engine::FPrimitiveDrawInterface* Elements, bool DepthTest, bool DepthWrite) {
        mContext->RSSetState(mRasterizer.Get());
        mLineVertices.clear();

        for (const Engine::FDrawLine& Line : Elements->GetLines()) {
            if (Line.mDepthTest == DepthTest && (!DepthTest || Line.mDepthWrite == DepthWrite)) {
                mLineVertices.emplace_back(Line);
            }
        }

        if (mLineVertices.empty()) {
            return;
        }

        const Uint32 Count{static_cast<Uint32>(mLineVertices.size())};

        Core::FString Error{};

        if (!mLineBuffer.Upload(mContext.Get(), mLineVertices, Error)) {
            Core::ErrorHandler::Fatal("Renderer", Error);

            return;
        }

        mContext->IASetInputLayout(mLineLayout.Get());
        mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        mLineBuffer.Bind(mContext.Get(), 0);

        mContext->VSSetShader(mLineVertexShader.Get(), nullptr, 0);
        mContext->PSSetShader(mLinePixelShader.Get(), nullptr, 0);

        mLineViewBuffer.Bind(mContext.Get(), RenderCore::EShaderStage::Vertex, 0);
        mViewBuffer.Bind(mContext.Get(), RenderCore::EShaderStage::Vertex, 1);
        mContext->OMSetBlendState(mOverlayBlend.Get(), nullptr, 0xFFFFFFFFu);
        mContext->OMSetDepthStencilState(DepthTest ? (DepthWrite ? mDepthEnabled.Get() : mDepthReadOnly.Get()) : mDepthDisabled.Get(), 0);

        mContext->DrawInstanced(6, Count, 0, 0);
        Renderer::RendererStats::Triangles.Add(static_cast<double>(Count) * 2.0);
        mContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);

        ++mStats.mDrawCalls;
    }

    void Renderer::FRenderer::DrawTriangles(const Engine::FPrimitiveDrawInterface* Elements) {
        const auto& Vertices{Elements->GetTriangleVertices()};

        if (Vertices.empty()) {
            return;
        }

        Core::FString Error{};

        if (!mTriangleBuffer.Upload(mContext.Get(), Vertices, Error)) {
            Core::ErrorHandler::Fatal("Renderer", Error);

            return;
        }

        mContext->RSSetState(mRasterizer.Get());
        mContext->IASetInputLayout(mTriangleLayout.Get());
        mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        mTriangleBuffer.Bind(mContext.Get(), 0);
        mContext->VSSetShader(mTriangleVertexShader.Get(), nullptr, 0);
        mContext->PSSetShader(mLinePixelShader.Get(), nullptr, 0);
        mViewBuffer.Bind(mContext.Get(), RenderCore::EShaderStage::Vertex, 1);
        mContext->OMSetBlendState(mOverlayBlend.Get(), nullptr, 0xFFFFFFFFu);
        mContext->OMSetDepthStencilState(mDepthReadOnly.Get(), 0);

        mContext->Draw(static_cast<Uint32>(Vertices.size()), 0);
        mContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
        Renderer::RendererStats::Triangles.Add(static_cast<double>(Vertices.size() / 3));
        ++mStats.mDrawCalls;
    }

    /**
     * @brief 고정 에디터 메시의 로컬 정점과 인덱스를 종류별 불변 GPU 버퍼에 업로드합니다.
     */
    bool Renderer::FRenderer::CreateEditorMeshes() {
        for (Index_t Index{}; Index < mEditorMeshes.size(); ++Index) {
            auto Resource{CoreUObject::NewObject<Asset::UStaticMesh>()};

            if (!Resource->SetMeshData(Engine::GetEditorMesh(static_cast<Engine::EEditorMesh>(Index))) || !Resource->CreateResources(mDevice.Get())) {
                return false;
            }

            mEditorMeshes[Index] = std::move(Resource);
        }

        return true;
    }

    /**
     * @brief 깊이 검사 단계에 해당하는 에디터 메시들을 GPU에 제출합니다.
     */
    void Renderer::FRenderer::DrawMeshes(const Engine::FPrimitiveDrawInterface* Elements, bool DepthTest) {
        mContext->RSSetState(mRasterizer.Get());

        mContext->IASetInputLayout(mOverlayLayout.Get());
        mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        mContext->VSSetShader(mGizmoVertexShader.Get(), nullptr, 0);
        mContext->PSSetShader(mGizmoPixelShader.Get(), nullptr, 0);

        mEditorMeshBuffer.Bind(mContext.Get(), RenderCore::EShaderStage::Vertex | RenderCore::EShaderStage::Pixel, 0);
        mContext->OMSetDepthStencilState(DepthTest ? mDepthReadOnly.Get() : mDepthEnabled.Get(), 0);
        mContext->OMSetBlendState(mOverlayBlend.Get(), nullptr, 0xFFFFFFFFu);

        for (const Engine::FDrawMesh& Draw : Elements->GetMeshes()) {
            if (Draw.mMesh >= Engine::EEditorMesh::Count || Draw.mDepthTest != DepthTest) {
                continue;
            }

            const Asset::UStaticMesh* Mesh{mEditorMeshes[static_cast<Index_t>(Draw.mMesh)].get()};

            if (Mesh == nullptr || !Mesh->HasResources()) {
                continue;
            }

            const bool Shaded{Draw.mMesh == Engine::EEditorMesh::Sphere || Draw.mMesh == Engine::EEditorMesh::BoneOctahedron};
            const Renderer::FEditorMeshConstants Constants{Draw.mWorld, {Draw.mColor.x, Draw.mColor.y, Draw.mColor.z, Draw.mColor.w}, {Shaded ? 1.0f : 0.0f}};

            mEditorMeshBuffer.Update(mContext.Get(), Constants);

            Mesh->BindPositions(mContext.Get());
            mContext->DrawIndexed(Mesh->GetIndexCount(), 0, 0);
            Renderer::RendererStats::Triangles.Add(Mesh->GetIndexCount() / 3);

            ++mStats.mDrawCalls;
        }

        mContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
    }

    /**
     * @brief 코드·패스·인스턴싱·스키닝 조합의 GPU 셰이더 인스턴스를 조회합니다.
     */
    std::shared_ptr<Renderer::FShaderInstance> Renderer::FRenderer::GetShaderInstance(const RenderCore::FShaderDescription& Description, Renderer::EMeshPass Pass, bool Instanced, bool Skinned, RenderCore::UShader* SourceShader, Core::FString* Error) {
        Core::FString Diagnostics{};
        Core::FString VariantKey{};
        CoreUObject::TObjectRef<RenderCore::UShader> Code{};

        if (SourceShader != nullptr) {
            if (mShaderManager.Load(*SourceShader, Description, VariantKey, Diagnostics)) {
                Code = SourceShader;
            }
        } else {
            Code = mShaderManager.Load(Description, Diagnostics);

            if (Code != nullptr) {
                VariantKey = Code->GetCacheKey();
            }
        }

        if (!Diagnostics.empty()) {
            Core::ErrorHandler::Report("Shader", Diagnostics, Core::ErrorHandler::EErrorLevel::Warning);
        }

        if (Code == nullptr) {
            if (Error != nullptr) {
                *Error = Diagnostics;
            }

            return nullptr;
        }

        const auto Handle{Code.GetHandle()};
        const Core::FString Key{std::to_string(Handle.mIndex) + ":" + std::to_string(Handle.mGeneration) + "|" + VariantKey + "|" + std::to_string(static_cast<Uint32>(Pass)) + (Instanced ? "|Instanced" : "|Single") + (Skinned ? "|Skinned" : "|Static")};
        const auto Existing{mShaderInstances.find(Key)};
        std::shared_ptr<Renderer::FShaderInstance> Shader{Existing != mShaderInstances.end() ? Existing->second : std::make_shared<Renderer::FShaderInstance>(Code, VariantKey, Pass, Instanced, Skinned)};

        if (!Shader->CreateResources(mDevice.Get(), Diagnostics)) {
            Core::ErrorHandler::Report("Shader", Diagnostics, Core::ErrorHandler::EErrorLevel::Warning);

            if (Error != nullptr) {
                *Error = Diagnostics;
            }

            return nullptr;
        }

        if (Existing == mShaderInstances.end()) {
            mShaderInstances.emplace(Key, Shader);
        }

        return Shader;
    }

    /**
     * @brief 머티리얼별 GPU 파이프라인을 반환합니다.
     */
    std::size_t Renderer::FRenderer::FPipelineLookupKeyHash::operator()(const FPipelineLookupKey& Key) const noexcept {
        std::size_t Hash{std::hash<const void*>{}(Key.mMaterial)};
        const auto Combine{[&Hash](std::size_t Value) {
            Hash ^= Value + 0x9E3779B97F4A7C15ull + (Hash << 6) + (Hash >> 2);
        }};
        Combine(std::hash<const void*>{}(Key.mShader));
        Combine(std::hash<const void*>{}(Key.mNormalMap));
        Combine(static_cast<std::size_t>(Key.mMode) | static_cast<std::size_t>(Key.mFactoryType) << 8 | static_cast<std::size_t>(Key.mBlendMode) << 16 | static_cast<std::size_t>(Key.mFlags) << 24);

        return Hash;
    }

    /**
     * @brief 머티리얼과 변형 인자로 파이프라인을 찾습니다. 이번 프레임에 이미 찾은 조합이면 문자열 키를 만들지 않습니다.
     */
    Renderer::FMaterialPipeline* Renderer::FRenderer::GetMaterialPipeline(const Asset::UMaterial& Material, Engine::EViewMode Mode, Engine::EVertexFactoryType FactoryType, bool ReceiveShadows, bool Cloth, bool LandscapeHoles, Core::FString* Error) {
        // 오류 문구가 필요한 호출(머티리얼 그래프 검증)은 실제 컴파일 결과를 받아야 하므로 캐시를 거치지 않습니다.
        if (Error != nullptr) {
            return FindMaterialPipeline(Material, Mode, FactoryType, ReceiveShadows, Cloth, LandscapeHoles, Error);
        }

        const auto& Surface{Material.GetPhysicallyBasedSurface()};
        const FPipelineLookupKey Key{
            &Material,
            Material.GetShader().Get(),
            Material.GetNormalMapTexture(),
            static_cast<Uint8>(Mode),
            static_cast<Uint8>(FactoryType),
            static_cast<Uint8>(Material.GetBlendMode()),
            static_cast<Uint8>((ReceiveShadows ? 1u : 0u) | (Cloth ? 2u : 0u) | (LandscapeHoles ? 4u : 0u) | (Material.IsTwoSided() ? 8u : 0u) | (Surface.mEnabled ? 16u : 0u) | (!Surface.mLayer.mMaskTexturePath.empty() ? 32u : 0u) | (Surface.mEnabled && !Material.GetReflectionTexturePath().empty() ? 64u : 0u)),
        };

        if (const auto Existing{mPipelineLookup.find(Key)}; Existing != mPipelineLookup.end()) {
            return Existing->second;
        }

        Renderer::FMaterialPipeline* Pipeline{FindMaterialPipeline(Material, Mode, FactoryType, ReceiveShadows, Cloth, LandscapeHoles, nullptr)};

        // 컴파일 전이거나 실패한 결과는 다음 호출에서 다시 시도하도록 담지 않습니다.
        if (Pipeline != nullptr) {
            mPipelineLookup.emplace(Key, Pipeline);
        }

        return Pipeline;
    }

    Renderer::FMaterialPipeline* Renderer::FRenderer::FindMaterialPipeline(const Asset::UMaterial& Material, Engine::EViewMode Mode, Engine::EVertexFactoryType FactoryType, bool ReceiveShadows, bool Cloth, bool LandscapeHoles, Core::FString* Error) {
        const Renderer::FVertexFactory& VertexFactory{Renderer::FVertexFactory::Get(FactoryType)};
        const bool Skinned{VertexFactory.IsSkinned()};
        const bool Instanced{VertexFactory.IsInstanced()};
        const bool ParticleMesh{FactoryType == Engine::EVertexFactoryType::Particle};
        Cloth = Cloth && Skinned;
        LandscapeHoles = LandscapeHoles && FactoryType == Engine::EVertexFactoryType::Landscape;

        if (Mode == Engine::EViewMode::Wireframe) {
            Mode = Engine::EViewMode::Unlit;
        } else if (Engine::IsBufferVisualization(Mode) && Mode != Engine::EViewMode::WorldNormal && Mode != Engine::EViewMode::SceneDepth) {
            Mode = Engine::EViewMode::Lit_Phong;
        }

        const bool Graph{Material.GetMaterialGraph().has_value()};
        RenderCore::UShader* Shader{Graph ? nullptr : Material.GetShader().Get()};

        if (!Graph && Shader == nullptr) {
            return nullptr;
        }

        const bool LandscapeSplat{
            !Graph &&
            FactoryType == Engine::EVertexFactoryType::Landscape &&
            Shader == RenderCore::UShader::GetDefault() &&
            Material.GetLandscapeLayers().size() == Asset::UMaterial::LandscapeLayerCount,
        };
        const bool GraphNormal{Graph && Material.GetMaterialGraphProgram().mNormal != 0};
        // 레이어 노멀을 조명에 적용하려면 지형의 표면 조명을 픽셀에서 평가합니다.
        if ((LandscapeSplat || GraphNormal) && Mode == Engine::EViewMode::Lit_Gouraud) {
            Mode = Engine::EViewMode::Lit_Phong;
        }

        const std::filesystem::path RelativePath{Graph ? std::filesystem::path{} : Core::FilePath::FromUtf8(Shader->GetSourcePath()).lexically_normal()};
        Core::FString ShaderPath{Core::FilePath::ToGenericUtf8(RelativePath)};
        std::transform(ShaderPath.begin(), ShaderPath.end(), ShaderPath.begin(), [](unsigned char Character) {
            return static_cast<char>(std::tolower(Character));
        });

        const bool Unlit{Mode == Engine::EViewMode::Unlit || (!Graph && Shader->IsUnlit() && Mode != Engine::EViewMode::WorldNormal)};
        const Engine::EViewMode PixelMode{Unlit ? Engine::EViewMode::Unlit : Mode == Engine::EViewMode::Lit_Gouraud || Mode == Engine::EViewMode::Lit_Lambert || Mode == Engine::EViewMode::WorldNormal ? Mode : Engine::EViewMode::Lit_Phong};
        const bool Shadowed{ReceiveShadows && !Unlit && (Mode == Engine::EViewMode::Lit_Lambert || Mode == Engine::EViewMode::Lit_Phong)};
        const bool NormalMap{!Graph && Material.GetNormalMapTexture() != nullptr};
        const bool PhysicallyBased{!Graph && Material.GetPhysicallyBasedSurface().mEnabled};
        const bool WorldAlignedLayer{PhysicallyBased && !Material.GetPhysicallyBasedSurface().mLayer.mMaskTexturePath.empty()};
        const bool EnvironmentReflection{PhysicallyBased && !Material.GetReflectionTexturePath().empty()};
        const bool Translucent{Material.GetBlendMode() != Asset::EBlendMode::Opaque};
        const bool OverridePixel{!Graph && (Mode == Engine::EViewMode::Unlit || Mode == Engine::EViewMode::WorldNormal)};
        const Renderer::EMeshPass Pass{Translucent ? Renderer::EMeshPass::TranslucencyMeshPass : Renderer::EMeshPass::OpaqueMeshPass};
        Core::FString ShaderKey{};

        if (Graph) {
            ShaderKey = "Graph|" + Material.GetMaterialGraphProgram().mCodeKey;
        } else {
            const auto ShaderHandle{Shader->GetHandle()};
            ShaderKey = Shader->GetGuid().ToString() + "|" + std::to_string(ShaderHandle.mIndex) + ":" + std::to_string(ShaderHandle.mGeneration) + "|" + ShaderPath + "|" + Shader->GetEntryPoint() + (Shader->WritesGBuffer() ? "|GBuffer" : "|Forward");
        }

        // 같은 머티리얼도 정점 입력 방식이 다르면 별도의 파이프라인을 캐시합니다.
        const Core::FString Key{
            ShaderKey + (OverridePixel ? "|OverridePixel" : "") +
            (Material.IsTwoSided() ? "|TwoSided" : "|OneSided") + "|" +
            std::to_string(static_cast<Uint32>(PixelMode)) +
            (NormalMap ? "|NormalMap" : "|VertexNormal") + "|" + VertexFactory.GetSurfaceShader() +
            (Cloth ? "|Cloth" : "") + (Shadowed ? "|Shadowed" : "|Unshadowed") +
            (Translucent ? "|Translucent" : "|Opaque") + (LandscapeHoles ? "|LandscapeHoles" : "") +
            (LandscapeSplat ? "|LandscapeSplat" : "") + (PhysicallyBased ? "|PhysicallyBased" : "") + (WorldAlignedLayer ? "|WorldAlignedLayer" : "") + (EnvironmentReflection ? "|EnvironmentReflection" : ""),
        };
        const auto Existing{mMaterialPipelines.find(Key)};

        if (Existing != mMaterialPipelines.end()) {
            return Existing->second.get();
        }

        if (mShadersDirty) {
            return nullptr;
        }

        const std::filesystem::path VertexSource{mShaderDirectory / VertexFactory.GetSurfaceShader()};
        const bool WritesGBuffer{!mForwardShading && !Translucent && (Graph || Shader->WritesGBuffer() || OverridePixel)};
        Core::FString PathError{};
        const auto PixelSource{Graph ? mShaderDirectory / "MaterialGraph.generated.hlsl" : OverridePixel ? mShaderDirectory / "Lit.hlsl" : mAssets->ResolvePath(RelativePath, PathError)};

        if (PixelSource.empty()) {
            MACAW_LOG(LogRenderer, Error, "Cannot resolve shader '{}': {}", ShaderPath, PathError);

            return nullptr;
        }

        RenderCore::FShaderDescription VertexDescription{};
        VertexDescription.mSourcePath = VertexSource;
        VertexDescription.mIncludeDirectories = {VertexSource.parent_path(), mShaderDirectory};
        VertexDescription.mEntryPoint = "VertexMain";
        VertexDescription.mTargetProfile = "vs_5_0";

        // 천 섹션은 스키닝한 정점을 천 입자 위치로 옮기는 코드를 함께 컴파일합니다.
        if (Cloth) {
            VertexDescription.mMacros.push_back({"MacawCloth", "1"});
        }

        if (ParticleMesh) {
            VertexDescription.mMacros.push_back({"MACAW_PARTICLE_COLOR", "1"});
        }

        if (PixelMode == Engine::EViewMode::Lit_Gouraud) {
            VertexDescription.mMacros.push_back({"LIGHTING_MODEL_GOURAUD", "1"});

            if (NormalMap) {
                VertexDescription.mMacros.push_back({"HAS_NORMAL_MAP", "1"});
            }
        }

        RenderCore::FShaderDescription PixelDescription{};
        PixelDescription.mSourcePath = PixelSource;
        PixelDescription.mIncludeDirectories = {PixelSource.parent_path()};

        if (!Graph && !OverridePixel && Core::FilePath::GetContentMount(RelativePath) == Core::FilePath::EContentMount::Game) {
            PixelDescription.mIncludeDirectories.push_back(mAssets->GetContentRoot() / "Shaders");
        }

        PixelDescription.mIncludeDirectories.push_back(mShaderDirectory);
        PixelDescription.mEntryPoint = Graph || OverridePixel ? "PixelMain" : Shader->GetEntryPoint();
        PixelDescription.mTargetProfile = "ps_5_0";

        if (LandscapeHoles) {
            PixelDescription.mPixelCoverageInclude = mShaderDirectory / "LandscapeHoleMask.hlsli";
        }

        if (Graph) {
            PixelDescription.mGeneratedSource = Renderer::MaterialGraphShader::Generate(Material.GetMaterialGraphProgram());
            PixelDescription.mMacros.push_back({"MACAW_MATERIAL_GRAPH", "1"});
        }

        if (WritesGBuffer) {
            PixelDescription.mMacros.push_back({"MACAW_GBUFFER", "1"});
        }

        if (LandscapeSplat) {
            PixelDescription.mMacros.push_back({"MACAW_LANDSCAPE_SPLAT", "1"});
        }

        if (PixelMode == Engine::EViewMode::Unlit) {
            PixelDescription.mMacros.push_back({"MACAW_UNLIT", "1"});
        } else if (PixelMode == Engine::EViewMode::WorldNormal) {
            PixelDescription.mMacros.push_back({"WORLD_NORMAL", "1"});
        } else {
            const char* Model{PixelMode == Engine::EViewMode::Lit_Gouraud ? "LIGHTING_MODEL_GOURAUD" : PixelMode == Engine::EViewMode::Lit_Lambert ? "LIGHTING_MODEL_LAMBERT" : "LIGHTING_MODEL_PHONG"};

            PixelDescription.mMacros.push_back({Model, "1"});
        }

        if (NormalMap) {
            PixelDescription.mMacros.push_back({"HAS_NORMAL_MAP", "1"});
        }

        if (PhysicallyBased) {
            PixelDescription.mMacros.push_back({"MACAW_PHYSICALLY_BASED", "1"});
        }

        if (WorldAlignedLayer) {
            PixelDescription.mMacros.push_back({"MACAW_WORLD_ALIGNED_LAYER", "1"});
        }

        if (EnvironmentReflection) {
            PixelDescription.mMacros.push_back({"MACAW_PBR_REFLECTION_TEXTURE", "1"});
        }

        if (Shadowed) {
            PixelDescription.mMacros.push_back({"MACAW_RECEIVE_SHADOWS", "1"});
        }

#ifdef _DEBUG
        VertexDescription.mCompileFlags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
        PixelDescription.mCompileFlags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
        VertexDescription.mCompileFlags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
        PixelDescription.mCompileFlags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif

        std::shared_ptr<Renderer::FShaderInstance> Vertex{GetShaderInstance(VertexDescription, Pass, Instanced, Skinned, nullptr, Error)};
        std::shared_ptr<Renderer::FShaderInstance> Pixel{Vertex != nullptr ? GetShaderInstance(PixelDescription, Pass, false, false, Shader, Error) : nullptr};
        std::unique_ptr<Renderer::FMaterialPipeline> Pipeline{};

        if (Vertex != nullptr && Pixel != nullptr) {
            Pipeline = std::make_unique<Renderer::FMaterialPipeline>(Pass, std::move(Vertex), std::move(Pixel), Material.IsTwoSided(), VertexFactory, WritesGBuffer);

            Core::FString Diagnostics{};

            if (!Pipeline->CreateResources(mDevice.Get(), Diagnostics)) {
                Core::ErrorHandler::Report("Material", Diagnostics, Core::ErrorHandler::EErrorLevel::Warning);
                Pipeline.reset();

                if (Error != nullptr) {
                    *Error = Diagnostics;
                }
            }
        }

        Renderer::FMaterialPipeline* Result{Pipeline.get()};

        if (Result != nullptr || !Graph) {
            mMaterialPipelines.emplace(Key, std::move(Pipeline));
        }

        return Result;
    }

    bool Renderer::FRenderer::ValidateMaterialGraph(Asset::UMaterial& Material, Core::FString& Error, Uint32& ErrorExpression) {
        Error.clear();
        ErrorExpression = Asset::FMaterialGraph::OutputId;

        if (!Material.GetMaterialGraph() || !Material.CreateResources(mDevice.Get(), mContext.Get())) {
            Error = "Cannot create material graph resources.";

            return false;
        }

        if (GetMaterialPipeline(Material, Engine::EViewMode::Lit_Phong, Engine::EVertexFactoryType::Static, true, false, false, &Error) == nullptr) {
            if (Error.empty()) {
                Error = "Cannot compile the material graph pipeline.";
            }

            ErrorExpression = Renderer::MaterialGraphShader::FindErrorExpression(Material.GetMaterialGraphProgram(), Error);

            return false;
        }

        return true;
    }

    /**
     * @brief 머티리얼이 없는 메시가 사용할 기본 머티리얼을 반환합니다.
     */
    Asset::UMaterial* Renderer::FRenderer::GetDefaultMaterial() const {
        return mDefaultMaterial.get();
    }

    /**
     * @brief 그림자 아틀라스 깊이 패스에 사용할 깊이 전용 파이프라인을 반환합니다.
     */
    Renderer::FMaterialPipeline* Renderer::FRenderer::GetDepthPipeline(Engine::EVertexFactoryType FactoryType, bool Cloth, bool LandscapeHoles) {
        return GetDepthPipeline(FactoryType, Cloth, LandscapeHoles, ELandscapeDebugMode::None, true);
    }

    Renderer::FMaterialPipeline* Renderer::FRenderer::GetLandscapeDebugPipeline(ELandscapeDebugMode Mode, bool HasHoles, bool TwoSided) {
        return GetDepthPipeline(Engine::EVertexFactoryType::Landscape, false, HasHoles, Mode, TwoSided);
    }

    Renderer::FMaterialPipeline* Renderer::FRenderer::GetDepthPipeline(Engine::EVertexFactoryType FactoryType, bool Cloth, bool LandscapeHoles, ELandscapeDebugMode DebugMode, bool TwoSided) {
        const FPipelineLookupKey Key{nullptr, nullptr, nullptr, static_cast<Uint8>(DebugMode), static_cast<Uint8>(FactoryType), 0, static_cast<Uint8>((Cloth ? 2u : 0u) | (LandscapeHoles ? 4u : 0u) | (TwoSided ? 8u : 0u))};

        if (const auto Existing{mPipelineLookup.find(Key)}; Existing != mPipelineLookup.end()) {
            return Existing->second;
        }

        Renderer::FMaterialPipeline* Pipeline{FindDepthPipeline(FactoryType, Cloth, LandscapeHoles, DebugMode, TwoSided)};

        if (Pipeline != nullptr) {
            mPipelineLookup.emplace(Key, Pipeline);
        }

        return Pipeline;
    }

    Renderer::FMaterialPipeline* Renderer::FRenderer::FindDepthPipeline(Engine::EVertexFactoryType FactoryType, bool Cloth, bool LandscapeHoles, ELandscapeDebugMode DebugMode, bool TwoSided) {
        const Renderer::FVertexFactory& VertexFactory{Renderer::FVertexFactory::Get(FactoryType)};
        const bool Skinned{VertexFactory.IsSkinned()};
        const bool Instanced{VertexFactory.IsInstanced()};
        Cloth = Cloth && Skinned;

        LandscapeHoles = LandscapeHoles && FactoryType == Engine::EVertexFactoryType::Landscape;
        const bool LandscapeDebug{DebugMode != ELandscapeDebugMode::None};
        const bool Wireframe{DebugMode == ELandscapeDebugMode::WireframeOnTop};
        const bool NeedsPixel{LandscapeHoles || LandscapeDebug};
        const char* PixelEntry{"PixelMain"};
        switch (DebugMode) {
        case ELandscapeDebugMode::LodColors:
            PixelEntry = "LodColorPixelMain";
            break;
        case ELandscapeDebugMode::WireframeOnTop:
            PixelEntry = "WireframePixelMain";
            break;
        case ELandscapeDebugMode::Brush:
            PixelEntry = "BrushPixelMain";
            break;
        case ELandscapeDebugMode::None:
            break;
        }

        const EMeshPass Pass{LandscapeDebug ? EMeshPass::LandscapeDebug : EMeshPass::ShadowDepth};
        Core::FString Key{Core::FString{VertexFactory.GetDepthShader()} + "|Depth" + (Skinned ? "|Skinned" : "") + (Instanced ? "|Instanced" : "") + (Cloth ? "|Cloth" : "") + (LandscapeHoles ? "|LandscapeHoles" : "")};
        if (LandscapeDebug) {
            Key += '|';
            Key += PixelEntry;
            Key += TwoSided ? "|TwoSided" : "|OneSided";
        }
        const auto Existing{mMaterialPipelines.find(Key)};

        if (Existing != mMaterialPipelines.end()) {
            return Existing->second.get();
        }

        if (mShadersDirty) {
            return nullptr;
        }

        RenderCore::FShaderDescription Description{};
        Description.mSourcePath = mShaderDirectory / VertexFactory.GetDepthShader();
        Description.mIncludeDirectories = {Description.mSourcePath.parent_path(), mShaderDirectory};
        if (Skinned || Instanced) {
            Description.mMacros.push_back({Skinned ? "MacawSkinned" : "MacawInstanced", "1"});
        }

        if (Cloth) {
            Description.mMacros.push_back({"MacawCloth", "1"});
        }
        Description.mEntryPoint = "VertexMain";
        Description.mTargetProfile = "vs_5_0";

#ifdef _DEBUG
        Description.mCompileFlags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
        Description.mCompileFlags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif

        std::shared_ptr<Renderer::FShaderInstance> Vertex{GetShaderInstance(Description, Renderer::EMeshPass::ShadowDepth, Instanced, Skinned)};
        std::shared_ptr<Renderer::FShaderInstance> Pixel{};

        if (NeedsPixel) {
            if (LandscapeDebug && LandscapeHoles) {
                Description.mMacros.push_back({"MacawLandscapeHoles", "1"});
            }
            Description.mEntryPoint = PixelEntry;
            Description.mTargetProfile = "ps_5_0";
            Pixel = GetShaderInstance(Description, Pass, false, false);
        }

        std::unique_ptr<Renderer::FMaterialPipeline> Pipeline{};

        if (Vertex != nullptr && (!NeedsPixel || Pixel != nullptr)) {
            const D3D11_FILL_MODE FillMode{Wireframe ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID};
            Pipeline = std::make_unique<Renderer::FMaterialPipeline>(Pass, std::move(Vertex), std::move(Pixel), TwoSided, VertexFactory, false, FillMode);

            Core::FString Diagnostics{};

            if (!Pipeline->CreateResources(mDevice.Get(), Diagnostics)) {
                Core::ErrorHandler::Report(LandscapeDebug ? "Landscape" : "Shadow", Diagnostics, Core::ErrorHandler::EErrorLevel::Warning);
                Pipeline.reset();
            }
        }

        Renderer::FMaterialPipeline* Result{Pipeline.get()};

        mMaterialPipelines.emplace(Key, std::move(Pipeline));

        return Result;
    }

    /**
     * @brief 장면 패스의 타일 조명 자원과 그림자 아틀라스를 업로드·바인딩합니다.
     */
    bool Renderer::FRenderer::PrepareLighting(const Engine::FSceneViewFamily& Family) {
        static Core::FStat GpuLightCulling{"gpu", "Light upload and tile culling", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        const Renderer::FGpuScope Scope{mGpuProfiler.get(), mContext.Get(), GpuLightCulling};
        const auto* Scene{static_cast<const Renderer::FScene*>(Family.mScene)};

        const Core::TStaticArray<ID3D11ShaderResourceView*, 2> Lightmaps{Scene->GetStaticLightmapView(), Scene->GetStaticLocalShadowView()};
        mContext->VSSetShaderResources(55, static_cast<UINT>(Lightmaps.size()), Lightmaps.data());
        mContext->PSSetShaderResources(55, static_cast<UINT>(Lightmaps.size()), Lightmaps.data());
        return mLightingResources != nullptr && mLightingResources->Upload(mDevice.Get(), mContext.Get(), *Scene, Family.mView, mShadowResources != nullptr ? std::span<const Core::TStaticArray<Uint32, 2>>{mShadowResources->GetLightRanges()} : std::span<const Core::TStaticArray<Uint32, 2>>{});
    }

    /**
     * @brief 조명과 그림자 샘플링에 사용한 셰이더 리소스 바인딩을 해제합니다.
     */
    void Renderer::FRenderer::FinishLighting() {
        const Core::TStaticArray<ID3D11ShaderResourceView*, 2> Lightmaps{};
        mContext->VSSetShaderResources(55, static_cast<UINT>(Lightmaps.size()), Lightmaps.data());
        mContext->PSSetShaderResources(55, static_cast<UINT>(Lightmaps.size()), Lightmaps.data());

        if (mShadowResources != nullptr) {
            mShadowResources->Unbind(mContext.Get());
        }

        if (mLightingResources != nullptr) {
            mLightingResources->Unbind(mContext.Get());
        }
    }

    /**
     * @brief 패스 타깃의 색상과 깊이·스텐실을 지웁니다.
     */
    void Renderer::FRenderer::ClearTarget(const Renderer::FPassTarget& Target, const float* Color) {
        if (Target.mScissor.has_value()) {
            if (Target.mDepth == nullptr) {
                return;
            }

            mContext->OMSetRenderTargets(0, nullptr, Target.mDepth);
            mContext->RSSetViewports(1, &Target.mViewport);
            mContext->RSSetScissorRects(1, &*Target.mScissor);
            mContext->RSSetState(mScissorRasterizer.Get());
            mContext->OMSetDepthStencilState(mDepthAlways.Get(), 0);
            mContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
            mContext->IASetInputLayout(nullptr);
            mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            mContext->VSSetShader(mDepthClearVertexShader.Get(), nullptr, 0);
            mContext->PSSetShader(nullptr, nullptr, 0);
            mContext->Draw(3, 0);

            return;
        }

        if (Color != nullptr && Target.mColor != nullptr) {
            mContext->ClearRenderTargetView(Target.mColor, Color);
        }

        if (Target.mDepth != nullptr) {
            mContext->ClearDepthStencilView(Target.mDepth, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
        }
    }

    void Renderer::FRenderer::CopyDepth(const Renderer::FPassTarget& Target, ID3D11ShaderResourceView* Source) {
        if (Target.mDepth == nullptr || !Target.mScissor.has_value() || Source == nullptr) {
            return;
        }

        mContext->OMSetRenderTargets(0, nullptr, Target.mDepth);
        mContext->RSSetViewports(1, &Target.mViewport);
        mContext->RSSetScissorRects(1, &*Target.mScissor);
        mContext->RSSetState(mScissorRasterizer.Get());
        mContext->OMSetDepthStencilState(mDepthAlways.Get(), 0);
        mContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
        mContext->IASetInputLayout(nullptr);
        mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        mContext->VSSetShader(mDepthCopyVertexShader.Get(), nullptr, 0);
        mContext->PSSetShader(mDepthCopyPixelShader.Get(), nullptr, 0);
        mContext->PSSetShaderResources(0, 1, &Source);
        mContext->Draw(3, 0);

        // 다음에 이 텍스처를 깊이 타깃으로 쓸 때 읽기 바인딩과 겹치지 않게 풉니다.
        ID3D11ShaderResourceView* const Empty{};
        mContext->PSSetShaderResources(0, 1, &Empty);
    }

    bool FRenderer::CopyCheckerboardBackground(Asset::UTexture2D& Target) {
        const Uint32 Width{Target.GetSizeX()};
        const Uint32 Height{Target.GetSizeY()};

        if (Width == 0 || Height == 0 || Target.GetTexture() == nullptr || Target.GetFormat() != Asset::ETextureFormat::RGBA8) {
            return false;
        }

        D3D11_TEXTURE2D_DESC Cached{};

        if (mCheckerboardBackground != nullptr) {
            mCheckerboardBackground->GetDesc(&Cached);
        }

        if (Cached.Width != Width || Cached.Height != Height) {
            using FPixel = Core::TStaticArray<Uint8, 4>;

            constexpr Uint32 Squares{8};
            constexpr FPixel Dark{21, 27, 36, 255};
            constexpr FPixel Light{31, 39, 50, 255};
            Core::TArray<FPixel> Pixels{static_cast<std::size_t>(Width) * Height};

            for (Uint32 Y{}; Y < Height; ++Y) {
                const Uint32 Row{Y * Squares / Height};

                for (Uint32 X{}; X < Width; ++X) {
                    const Uint32 Column{X * Squares / Width};
                    Pixels[static_cast<std::size_t>(Y) * Width + X] = (Row + Column) % 2 == 0 ? Dark : Light;
                }
            }

            D3D11_TEXTURE2D_DESC Description{};
            Description.Width = Width;
            Description.Height = Height;
            Description.MipLevels = 1;
            Description.ArraySize = 1;
            Description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            Description.SampleDesc.Count = 1;
            Description.Usage = D3D11_USAGE_IMMUTABLE;
            Description.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            const D3D11_SUBRESOURCE_DATA Data{Pixels.data(), static_cast<UINT>(Width * sizeof(FPixel)), 0};
            Microsoft::WRL::ComPtr<ID3D11Texture2D> Background{};

            if (FAILED(mDevice->CreateTexture2D(&Description, &Data, Background.GetAddressOf()))) {
                return false;
            }

            mCheckerboardBackground = std::move(Background);
        }

        mContext->OMSetRenderTargets(0, nullptr, nullptr);
        mContext->CopyResource(Target.GetTexture(), mCheckerboardBackground.Get());

        return true;
    }

    /**
     * @brief 그림자 맵마다 캐시된 아틀라스 타일이 현재 상태와 다를 때만 타일을 지우고 깊이를 다시 그립니다.
     */
    void Renderer::FRenderer::DrawShadowDepths(const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, const FLandscapeViewLods& LandscapeLods) {
        const std::span<const Renderer::FGpuShadow> Maps{mShadowResources->GetMaps()};
        const Renderer::FMaterialPipeline* DepthPipeline{Maps.empty() ? nullptr : GetDepthPipeline()};
        bool HasSkinned{};
        bool HasSkinCached{};
        bool HasCloth{};
        bool HasLandscape{};
        bool HasLandscapeHoles{};

        // 그림자 맵이 없으면 깊이 셰이더가 필요 없습니다. 스키닝·스킨 캐시 정점은 스키닝 목록에만, 구멍 마스크는 지형에만 있으므로 두 목록만 봅니다.
        if (!Maps.empty()) {
            const auto& Primitives{Scene.GetPrimitives()};

            for (const Index_t Index : Scene.GetSkinnedPrimitives()) {
                const Engine::EVertexFactoryType FactoryType{Primitives[Index].GetVertexFactoryType()};
                HasSkinned |= FactoryType == Engine::EVertexFactoryType::Skinned;
                HasSkinCached |= FactoryType == Engine::EVertexFactoryType::SkinCached;
                HasCloth |= FactoryType == Engine::EVertexFactoryType::Skinned && !Primitives[Index].mClothResources.empty();
            }

            for (const Index_t Index : Scene.GetLandscapePrimitives()) {
                const bool Holes{Primitives[Index].mLandscapeHoleMask != nullptr};
                HasLandscape |= !Holes;
                HasLandscapeHoles |= Holes;
            }
        }

        const Renderer::FMaterialPipeline* SkinDepthPipeline{!Maps.empty() && HasSkinned ? GetDepthPipeline(Engine::EVertexFactoryType::Skinned) : nullptr};
        const Renderer::FMaterialPipeline* SkinCachedDepthPipeline{!Maps.empty() && HasSkinCached ? GetDepthPipeline(Engine::EVertexFactoryType::SkinCached) : nullptr};
        const Renderer::FMaterialPipeline* ClothDepthPipeline{HasCloth ? GetDepthPipeline(Engine::EVertexFactoryType::Skinned, true) : nullptr};
        const Renderer::FMaterialPipeline* LandscapeDepthPipeline{!Maps.empty() && HasLandscape ? GetDepthPipeline(Engine::EVertexFactoryType::Landscape) : nullptr};

        // 깊이 셰이더 중 하나가 바뀌면 이전 실루엣을 캐시에서 재사용하지 않습니다.
        const Renderer::FMaterialPipeline* LandscapeHoleDepthPipeline{!Maps.empty() && HasLandscapeHoles ? GetDepthPipeline(Engine::EVertexFactoryType::Landscape, false, true) : nullptr};
        Uint64 DepthShaderRevision{};

        for (const auto* Pipeline : {DepthPipeline, SkinDepthPipeline, SkinCachedDepthPipeline, ClothDepthPipeline, LandscapeDepthPipeline, LandscapeHoleDepthPipeline}) {
            if (Pipeline != nullptr) {
                DepthShaderRevision = std::max(DepthShaderRevision, Pipeline->GetShaderRevision());
            }
        }

        static Core::FStat GpuCascades{"gpu", "Shadow depths (CSM)", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        static Core::FStat RedrawnCascades{"shadow", "Redrawn CSM cascades"};
        static Core::FStat RedrawnStaticCascades{"shadow", "Redrawn static CSM cascades"};
        // 방향광 캐스케이드는 Build가 연속으로 쌓으므로 첫 캐스케이드에서 열고 마지막 캐스케이드 뒤에서 닫습니다.
        std::optional<Renderer::FGpuScope> CascadeScope{};
        mShadowDepthPass->SetMergeDepthSections(mShadowSettings.mMergeDepthSections);

        for (Index_t Index{}; Index < Maps.size(); ++Index) {
            if (!mShadowResources->HasTileDepth(Index)) {
                continue;
            }

            const bool Cascade{mShadowResources->GetDirectionalShadowCull(Index) != nullptr};

            if (Cascade && !CascadeScope.has_value()) {
                CascadeScope.emplace(mGpuProfiler.get(), mContext.Get(), GpuCascades);
            } else if (!Cascade && CascadeScope.has_value()) {
                CascadeScope.reset();
            }

            const Renderer::FShadowTileStamp Stamp{mShadowResources->MakeTileStamp(Index, DepthShaderRevision, mShadowResources->GetTileLandscapeSignature(Index, Scene, LandscapeLods))};

            if (mShadowResources->IsTileCurrent(Index, Stamp)) {
                ++mStats.mShadowCachedTiles;

                continue;
            }

            Renderer::FMeshPassParameters ShadowParameters{};
            ShadowParameters.mViewProjection = Maps[Index].mViewProjection;
            ShadowParameters.mRasterizer = mShadowDepthPass->GetRasterizer(Stamp.mBiasPreset, Stamp.mSlopeBiasPreset);
            ShadowParameters.mDirectionalShadowCull = mShadowResources->GetDirectionalShadowCull(Index);
            ShadowParameters.mLandscapeLods = &LandscapeLods;
            ShadowParameters.mCasterCandidates = mShadowResources->GetTileCasters(Index);
            ShadowParameters.mCasterCandidatesCulled = mShadowSettings.mCullEmptyDynamicFaces && mShadowResources->UsesDynamicCastersOnly(Index) && ShadowParameters.mCasterCandidates != nullptr;
            if (ShadowParameters.mCasterCandidates == nullptr && Cascade && mShadowResources->UsesDynamicCastersOnly(Index)) {
                ShadowParameters.mCasterCandidates = &Scene.GetDynamicDirectionalCasters();
            }

            mShadowDepthPass->SetCasterLods(Scene.GetPrimitives().data(), mShadowResources->GetTileCasterLods(Index));

            // 정적 캐스터 깊이는 따로 캐시해 블록에 복사하고, 움직이는 캐스터만 매 프레임 그 위에 그립니다.
            // 캐시에 움직이는 캐스터를 넣으면 쉬는 프레임마다 예전 위치의 그림자가 남아 걷는 캐릭터 그림자가 깜빡입니다.
            if (mShadowResources->UsesStaticCache(Index) && DepthPipeline != nullptr) {
                mShadowResources->BindDepth(mContext.Get(), Index);

                if (mShadowResources->NeedsStaticRedraw(Index, DepthShaderRevision)) {
                    Renderer::FMeshPassParameters StaticParameters{ShadowParameters};
                    StaticParameters.mTarget = mShadowResources->GetStaticTarget(mDevice.Get(), Index);
                    StaticParameters.mCasterMobility = Renderer::EShadowCasterMobility::Static;

                    if (StaticParameters.mTarget.mDepth != nullptr) {
                        mContext->OMSetRenderTargets(0, nullptr, nullptr);
                        mContext->ClearDepthStencilView(StaticParameters.mTarget.mDepth, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);

                        if (DrawMeshPass(*mShadowDepthPass, Scene, Family, StaticParameters)) {
                            mShadowResources->CommitStaticCascade(Index, DepthShaderRevision);
                            RedrawnStaticCascades.Add(1.0);
                        }
                    }
                }

                CopyDepth(mShadowResources->GetClearTarget(Index), mShadowResources->GetStaticDepth(Index));

                ShadowParameters.mTarget = mShadowResources->GetTarget(Index);
                ShadowParameters.mCasterMobility = Renderer::EShadowCasterMobility::Movable;
                DrawMeshPass(*mShadowDepthPass, Scene, Family, ShadowParameters);
                mShadowResources->CommitTile(Index, Stamp);
                RedrawnCascades.Add(1.0);

                continue;
            }

            ClearTarget(mShadowResources->GetClearTarget(Index), nullptr);

            ShadowParameters.mTarget = mShadowResources->GetTarget(Index);
            mShadowResources->BindDepth(mContext.Get(), Index);

            if (DepthPipeline != nullptr && DrawMeshPass(*mShadowDepthPass, Scene, Family, ShadowParameters)) {
                mShadowResources->CommitTile(Index, Stamp);
                RedrawnCascades.Add(Cascade ? 1.0 : 0.0);
            }
        }

        CascadeScope.reset();
        mShadowDepthPass->SetCasterLods(nullptr, {});
        mShadowResources->UnbindDepth(mContext.Get());
    }

    /**
     * @brief 메시 패스 인스턴스가 만든 드로 목록을 패스 타깃에 그립니다.
     */
    bool Renderer::FRenderer::DrawMeshPass(Renderer::FMeshPass& Pass, const Renderer::FScene& Scene, const Engine::FSceneViewFamily& Family, const Renderer::FMeshPassParameters& Parameters, bool MarkDecalReceivers) {
        static Core::FStat OpaquePassTime{"render", "Opaque mesh pass CPU (inclusive)", Core::EStatUnit::Milliseconds};
        static Core::FStat ShadowPassTime{"shadow", "Shadow depth pass CPU (inclusive)", Core::EStatUnit::Milliseconds};
        const bool OpaquePass{Pass.GetType() == Renderer::EMeshPass::OpaqueMeshPass};
        const Core::FScopedStatTimer StatTimer{OpaquePass ? OpaquePassTime : ShadowPassTime};
        static Core::FStat GpuOpaque{"gpu", "Base pass (opaque)", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        // 그림자 깊이는 "Shadow depths" 구간이 감싸므로 여기서는 불투명 패스만 잽니다.
        const Renderer::FGpuScope Scope{OpaquePass ? mGpuProfiler.get() : nullptr, mContext.Get(), GpuOpaque};

        const Renderer::FPassTarget& Target{Parameters.mTarget};
        mContext->OMSetRenderTargets(static_cast<UINT>(Parameters.mColorAttachments.size()), Parameters.mColorAttachments.data(), Target.mDepth);
        mContext->RSSetViewports(1, &Target.mViewport);

        if (Target.mScissor.has_value()) {
            mContext->RSSetScissorRects(1, &*Target.mScissor);
        }

        mContext->RSSetState(mRasterizer.Get());
        mContext->OMSetDepthStencilState(mDepthEnabled.Get(), 0);
        mContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
        mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        mViewBuffer.Update(mContext.Get(), Parameters.mViewProjection);
        mViewBuffer.Bind(mContext.Get(), RenderCore::EShaderStage::Vertex | RenderCore::EShaderStage::Pixel, 1);

        Core::TArray<Renderer::FMeshDrawCommand> Commands{};
        Uint32 Primitives{};
        const bool Built{Pass.BuildCommands(Scene, Family, Parameters.mViewProjection, Parameters.mLandscapeLods, Parameters.mDirectionalShadowCull, Commands, Primitives, Parameters.mCasterMobility, Parameters.mCasterCandidates, Parameters.mCasterCandidatesCulled)};

        if (Built) {
            const bool Wireframe{OpaquePass && Family.mViewMode == Engine::EViewMode::Wireframe};
            ID3D11RasterizerState* Rasterizer{Wireframe ? mWireframeRasterizer.Get() : Parameters.mRasterizer};
            // 와이어프레임은 뒤에 가려진 선도 보여야 하므로 프리패스를 쓰지 않습니다.
            const bool Prepass{OpaquePass && mDepthPrepass && !Wireframe && Target.mDepth != nullptr};

            const Renderer::FHzbPyramid* OcclusionPyramid{};

            if (Prepass) {
                Uint32 DepthDraws{};

                {
                    static Core::FStat GpuPrepass{"gpu", "Depth prepass", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
                    static Core::FStat PrepassDrawCalls{"render", "Depth prepass draw calls"};
                    const Renderer::FGpuScope PrepassScope{mGpuProfiler.get(), mContext.Get(), GpuPrepass};

                    // 깊이만 기록하므로 컬러 타깃을 떼어 G-buffer 대역폭을 쓰지 않습니다.
                    mContext->OMSetRenderTargets(0, nullptr, Target.mDepth);
                    DepthDraws = SubmitDepthPrepass(Rasterizer, Commands);
                    PrepassDrawCalls.Add(DepthDraws);
                }

                if (auto* OcclusionTarget{Parameters.mOcclusionTarget}; DepthDraws != 0 && OcclusionTarget != nullptr && BuildOcclusionPyramid(*OcclusionTarget, Parameters.mViewProjection)) {
                    OcclusionPyramid = &OcclusionTarget->GetHzbPyramid();
                }

                mContext->OMSetRenderTargets(static_cast<UINT>(Parameters.mColorAttachments.size()), Parameters.mColorAttachments.data(), Target.mDepth);
                mContext->OMSetDepthStencilState(mDepthEnabled.Get(), 0);
            }

            const Uint32 DrawCalls{SubmitMeshCommands(Rasterizer, Pass.GetType(), Commands, MarkDecalReceivers, nullptr, !Prepass, OcclusionPyramid)};

            if (auto* Output{Parameters.mLandscapeDebugCommands}; Output != nullptr) {
                for (const auto& Command : Commands) {
                    if (Command.mPrimitive->mProxy->GetVertexFactoryType() == Engine::EVertexFactoryType::Landscape) {
                        Output->push_back(Command);
                    }
                }
            }

            (OpaquePass ? mStats.mDrawCalls : mStats.mShadowDrawCalls) += DrawCalls;
            mStats.mVisiblePrimitives += OpaquePass ? Primitives : 0u;
        }

        if (OpaquePass) {
            mStats.mTransformUpdates += Scene.TakeTransformUpdates();
        }

        return Built;
    }

    Uint32 Renderer::FRenderer::DrawLandscapeDebugPass(const Renderer::FPassTarget& Target, std::span<const Renderer::FMeshDrawCommand> Commands, ELandscapeDebugMode Mode, const Engine::FLandscapeBrushPreview* Brush) {
        Core::TArray<Renderer::FMeshDrawCommand> DebugCommands{};
        DebugCommands.reserve(Commands.size());

        for (auto Command : Commands) {
            const bool HasHoles{Command.mPrimitive->mLandscapeHoleMask != nullptr};
            const bool TwoSided{Command.mMaterial->IsTwoSided()};
            Command.mPipeline = GetLandscapeDebugPipeline(Mode, HasHoles, TwoSided);
            Command.mMaterial = nullptr;
            if (Command.mPipeline != nullptr) {
                DebugCommands.push_back(Command);
            }
        }

        mContext->OMSetRenderTargets(1, &Target.mColor, Target.mDepth);
        mContext->OMSetDepthStencilState(mDepthReadOnly.Get(), 0);
        mContext->OMSetBlendState(mOverlayBlend.Get(), nullptr, 0xFFFFFFFFu);
        mContext->RSSetViewports(1, &Target.mViewport);
        mContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        mViewBuffer.Bind(mContext.Get(), RenderCore::EShaderStage::Vertex, 1);
        return SubmitMeshCommands(nullptr, EMeshPass::LandscapeDebug, DebugCommands, false, Brush);
    }

    ID3D11BlendState* Renderer::FRenderer::GetTranslucencyBlendState(const Asset::UMaterial* Material) const {
        return Material != nullptr && Material->GetBlendMode() == Asset::EBlendMode::Additive ? mAdditiveBlend.Get() : mOverlayBlend.Get();
    }

    /**
     * @brief 정렬된 드로 목록을 상태 변경을 줄여 제출하고 인스턴스를 묶어 그립니다.
     */
    void Renderer::FRenderer::UploadMeshInstances(std::span<const Renderer::FMeshDrawCommand> Commands) {
        if (std::none_of(Commands.begin(), Commands.end(), [](const Renderer::FMeshDrawCommand& Command) {
            return Command.mPipeline->IsInstanced();
        })) {
            return;
        }

        Core::TArray<Renderer::FMeshInstanceData> Instances{};
        Instances.reserve(Commands.size());

        for (const Renderer::FMeshDrawCommand& Command : Commands) {
            const Engine::FParticleMeshInstance* Particle{Command.mParticleInstance};
            if (Particle != nullptr) {
                Instances.push_back({{Particle->mWorld, Particle->mWorldInverse}, Particle->mColor});
            } else {
                Instances.push_back({Command.mPrimitive->mObjectConstants});
            }
        }

        Core::FString Error{};

        if (!mMeshInstanceBuffer.Upload(mContext.Get(), Instances, Error)) {
            Core::ErrorHandler::Fatal("Renderer", Error);
        }

        mMeshInstanceBuffer.Bind(mContext.Get(), 4);
    }

    Uint32 Renderer::FRenderer::SubmitDepthPrepass(ID3D11RasterizerState* Rasterizer, std::span<const Renderer::FMeshDrawCommand> Commands) {
        UploadMeshInstances(Commands);
        mContext->OMSetDepthStencilState(mDepthEnabled.Get(), 0);

        // 언리얼의 r.MinScreenRadiusForDepthPrepass 기본값과 같은 기준입니다. 경계 구 반지름이 거리의 3%보다 작으면 가리는 면적이 작아 프리패스 비용만 듭니다.
        constexpr float MinScreenRadius{0.03f};
        const auto IsOccluder{[](const Renderer::FMeshDrawCommand& Command) {
            // 스킨·천·파티클은 정점 셰이더가 무거워 두 번 그리는 비용이 크고, 지형은 LOD 상수를 따로 받으므로 정적 메시만 그립니다.
            if (Command.mParticleInstance != nullptr || Command.mClothAssetIndex != InvalidIndex || Command.mPrimitive->mProxy->GetVertexFactoryType() != Engine::EVertexFactoryType::Static) {
                return false;
            }

            const FBox& Bounds{Command.mPrimitive->mProxy->mBounds};
            const float Radius{(Bounds.mMaximum - Bounds.mMinimum).Length() * 0.5f};

            return Command.mViewDepth <= Radius || Radius > MinScreenRadius * Command.mViewDepth;
        }};

        Renderer::FMaterialPipeline* LastPipeline{};
        Asset::UStaticMesh* LastMesh{};
        Uint32 DrawCalls{};

        for (Index_t First{}; First < Commands.size();) {
            const Renderer::FMeshDrawCommand& Command{Commands[First]};
            Index_t End{static_cast<Index_t>(First + 1)};

            if (!IsOccluder(Command)) {
                First = End;

                continue;
            }

            // 깊이만 쓰므로 머티리얼이 달라도 같은 메시 구간이면 한 번에 그립니다. 인스턴스 번호는 명령 번호와 같아 연속입니다.
            if (Command.mPipeline->IsInstanced()) {
                while (End < Commands.size() && Commands[End].mPipeline == Command.mPipeline && Commands[End].mMesh == Command.mMesh && Commands[End].mFirstIndex == Command.mFirstIndex && Commands[End].mIndexCount == Command.mIndexCount && IsOccluder(Commands[End])) {
                    ++End;
                }
            }

            const Renderer::FVertexFactory& VertexFactory{Command.mPipeline->GetVertexFactory()};

            if (LastPipeline != Command.mPipeline) {
                if (LastPipeline != nullptr && &LastPipeline->GetVertexFactory() != &VertexFactory) {
                    LastPipeline->GetVertexFactory().UnbindResources(mContext.Get());
                }

                // 베이스 패스와 같은 정점 셰이더를 써야 같은 위치가 나오므로 파이프라인을 그대로 바인딩하고 픽셀 셰이더만 뗍니다.
                Command.mPipeline->Bind(mContext.Get(), Rasterizer);
                mContext->PSSetShader(nullptr, nullptr, 0);
                LastPipeline = Command.mPipeline;
            }

            if (LastMesh != Command.mMesh) {
                Command.mMesh->Bind(mContext.Get());
                LastMesh = Command.mMesh;
            }

            if (!VertexFactory.BindResources(mContext.Get(), *Command.mPrimitive, Command.mClothAssetIndex)) {
                First = End;

                continue;
            }

            // 위치·법선 슬롯을 다른 버퍼로 바꾼 팩토리 뒤에는 다음 명령이 메시를 다시 연결해야 합니다.
            if (VertexFactory.ReplacesMeshStreams()) {
                LastMesh = nullptr;
            }

            const UINT FirstIndex{static_cast<UINT>(Command.mFirstIndex)};

            if (Command.mPipeline->IsInstanced()) {
                mContext->DrawIndexedInstanced(Command.mIndexCount, static_cast<UINT>(End - First), FirstIndex, 0, static_cast<UINT>(First));
            } else {
                Command.mPrimitive->mObjectBuffer.Bind(mContext.Get(), RenderCore::EShaderStage::Vertex | RenderCore::EShaderStage::Pixel, 0);
                mContext->DrawIndexed(Command.mIndexCount, FirstIndex, 0);
            }

            ++DrawCalls;
            First = End;
        }

        if (LastPipeline != nullptr) {
            LastPipeline->GetVertexFactory().UnbindResources(mContext.Get());
        }

        return DrawCalls;
    }

    Index_t Renderer::FRenderer::GetMeshCommandBatchEnd(std::span<const Renderer::FMeshDrawCommand> Commands, Index_t First, bool TranslucencyPass, bool MarkDecalReceivers) const {
        const Renderer::FMeshDrawCommand& Command{Commands[First]};
        Index_t End{First + 1};

        if (!Command.mPipeline->IsInstanced() || (TranslucencyPass && Command.mParticleInstance == nullptr)) {
            return End;
        }

        const bool ReceivesDecals{Command.mParticleInstance == nullptr && Command.mPrimitive->mProxy->mReceivesDecals};

        while (End < Commands.size()) {
            const Renderer::FMeshDrawCommand& Next{Commands[End]};

            if (Next.mPipeline != Command.mPipeline || Next.mMaterial != Command.mMaterial || Next.mMesh != Command.mMesh || Next.mFirstIndex != Command.mFirstIndex || Next.mIndexCount != Command.mIndexCount || (TranslucencyPass && Next.mParticleInstance == nullptr)) {
                break;
            }

            const bool NextReceivesDecals{Next.mParticleInstance == nullptr && Next.mPrimitive->mProxy->mReceivesDecals};

            if (MarkDecalReceivers && NextReceivesDecals != ReceivesDecals) {
                break;
            }

            ++End;
        }

        return End;
    }

    bool Renderer::FRenderer::BuildOcclusionPyramid(Renderer::FDXRenderTarget& Target, const FMatrix& ViewProjection) {
        static Core::FStat GpuHzb{"gpu", "HZB build", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        static Core::FStat HzbBuildTime{"render", "HZB build CPU", Core::EStatUnit::Milliseconds};
        const Core::FScopedStatTimer BuildTimer{HzbBuildTime};
        const Renderer::FGpuScope BuildScope{mGpuProfiler.get(), mContext.Get(), GpuHzb};

        return mHzbOcclusion->Build(mDevice.Get(), mContext.Get(), Target.GetHzbPyramid(), Target.GetSceneDepth()->GetShaderResourceView(), Target.GetWidth(), Target.GetHeight(), ViewProjection);
    }

    ID3D11Buffer* Renderer::FRenderer::CullMeshCommands(const Renderer::FHzbPyramid& Pyramid, std::span<const Renderer::FMeshDrawCommand> Commands, bool TranslucencyPass, bool MarkDecalReceivers) {
        if (Commands.empty() || Commands.size() > (Uint64{1} << D3D11_REQ_BUFFER_RESOURCE_TEXEL_COUNT_2_TO_EXP)) {
            return nullptr;
        }

        static Core::FStat GpuCull{"gpu", "HZB cull and compact", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};
        static Core::FStat CullTime{"render", "HZB submission CPU", Core::EStatUnit::Milliseconds};
        static Core::FStat IndirectBatches{"render", "HZB indirect draw batches"};
        const Core::FScopedStatTimer CullTimer{CullTime};
        Core::TArray<Renderer::FHzbOcclusion::FDraw> Draws{};
        Core::TArray<Renderer::FHzbOcclusion::FInstance> Instances{};
        Draws.reserve(Commands.size());
        Instances.reserve(Commands.size());
        bool HasInstancing{};
        bool HasCandidates{};

        for (Index_t First{}; First < Commands.size();) {
            const Renderer::FMeshDrawCommand& Draw{Commands[First]};
            const Index_t End{GetMeshCommandBatchEnd(Commands, First, TranslucencyPass, MarkDecalReceivers)};
            const bool Instanced{Draw.mPipeline->IsInstanced()};
            Draws.push_back({static_cast<Uint32>(First), static_cast<Uint32>(End - First), static_cast<Uint32>(Draw.mFirstIndex), Draw.mIndexCount, Instanced ? 1u : 0u});
            HasInstancing |= Instanced;

            for (Index_t Index{First}; Index < End; ++Index) {
                const Renderer::FMeshDrawCommand& Command{Commands[Index]};
                const Engine::FParticleMeshInstance* Particle{Command.mParticleInstance};
                const Engine::FPrimitiveSceneProxy& Proxy{*Command.mPrimitive->mProxy};
                const Engine::EVertexFactoryType Factory{Proxy.GetVertexFactoryType()};
                const bool Cullable{Particle != nullptr || Factory == Engine::EVertexFactoryType::Static || Factory == Engine::EVertexFactoryType::Landscape};
                const FBox& Bounds{Particle != nullptr ? Particle->mBounds : Proxy.mBounds};
                Renderer::FHzbOcclusion::FInstance& Instance{Instances.emplace_back()};
                Instance.mMinimum = {Bounds.mMinimum, Cullable ? 1.0f : 0.0f};
                Instance.mMaximum = {Bounds.mMaximum, 0.0f};
                HasCandidates |= Cullable;

                if (Instanced) {
                    Instance.mData = Particle != nullptr ? Renderer::FMeshInstanceData{{Particle->mWorld, Particle->mWorldInverse}, Particle->mColor} : Renderer::FMeshInstanceData{Command.mPrimitive->mObjectConstants};
                }
            }

            First = End;
        }

        if (!HasCandidates) {
            return nullptr;
        }

        const Renderer::FGpuScope CullScope{mGpuProfiler.get(), mContext.Get(), GpuCull};
        ID3D11Buffer* Arguments{mHzbOcclusion->Cull(mDevice.Get(), mContext.Get(), Pyramid, Draws, Instances, HasInstancing)};

        if (Arguments != nullptr) {
            IndirectBatches.Add(static_cast<double>(Draws.size()));
        }

        return Arguments;
    }

    Uint32 Renderer::FRenderer::SubmitMeshCommands(ID3D11RasterizerState* Rasterizer, Renderer::EMeshPass Pass, std::span<const Renderer::FMeshDrawCommand> Commands, bool MarkDecalReceivers, const Engine::FLandscapeBrushPreview* Brush, bool UploadInstances, const Renderer::FHzbPyramid* OcclusionPyramid) {
        // LandscapeSplat.hlsli의 가중치와 레이어 슬롯입니다.
        constexpr UINT WeightmapTextureSlot{32};
        constexpr UINT LandscapeLayerTextureSlot{33};
        constexpr UINT WeightmapSamplerSlot{2};
        constexpr UINT LandscapeLayerSamplerSlot{11};
        constexpr Index_t WeightmapConstantsSlot{8};
        constexpr Index_t BrushConstantsSlot{9};
        const bool OpaquePass{Pass == Renderer::EMeshPass::OpaqueMeshPass};
        const bool TranslucencyPass{Pass == Renderer::EMeshPass::TranslucencyMeshPass};
        const bool SurfacePass{OpaquePass || TranslucencyPass};
        const bool LandscapeDebug{Pass == Renderer::EMeshPass::LandscapeDebug};
        using RenderCore::EShaderStage;
        const auto LodStages{LandscapeDebug ? EShaderStage::Vertex | EShaderStage::Pixel : EShaderStage::Vertex};
        ID3D11Buffer* Arguments{OcclusionPyramid != nullptr ? CullMeshCommands(*OcclusionPyramid, Commands, TranslucencyPass, MarkDecalReceivers) : nullptr};

        // 깊이 프리패스가 같은 목록으로 이미 올렸으면 다시 올리지 않습니다.
        if (Arguments == nullptr && UploadInstances) {
            UploadMeshInstances(Commands);
        }

        Renderer::FMaterialPipeline* LastPipeline{};
        Asset::UMaterial* LastMaterial{};
        bool GraphResourcesBound{};
        Asset::UStaticMesh* LastMesh{};
        Uint32 LastStencil{};
        Uint32 DrawCalls{};
        Uint32 ArgumentOffset{};

        for (Index_t First{}; First < Commands.size();) {
            const Renderer::FMeshDrawCommand& Command{Commands[First]};
            FVector2 BrushCenter{};
            if (Brush != nullptr) {
                const auto& Landscape{static_cast<const Engine::FLandscapeComponentSceneProxy&>(*Command.mPrimitive->mProxy)};
                const auto& Tile{Landscape.GetTileLocation()};
                const float Quads{static_cast<float>(Brush->mQuadsPerTile)};
                const FVector2 Origin{static_cast<float>(Tile.mTileX) * Quads, static_cast<float>(Tile.mTileY) * Quads};
                BrushCenter = Brush->mCenterInQuads - Origin;
                const FVector2 Nearest{std::clamp(BrushCenter.x, 0.0f, Quads), std::clamp(BrushCenter.y, 0.0f, Quads)};
                if (Tile.mLandscapeId != Brush->mLandscapeId || (BrushCenter - Nearest).LengthSquared() >= Brush->mRadiusInQuads * Brush->mRadiusInQuads) {
                    ++First;

                    continue;
                }
            }

            const bool Receives{Command.mParticleInstance == nullptr && Command.mPrimitive->mProxy->mReceivesDecals};
            const Index_t End{GetMeshCommandBatchEnd(Commands, First, TranslucencyPass, MarkDecalReceivers)};
            const Uint32 InstanceCount{static_cast<Uint32>(End - First)};
            const Uint32 DrawOffset{ArgumentOffset};
            ArgumentOffset += sizeof(D3D11_DRAW_INDEXED_INSTANCED_INDIRECT_ARGS);

            if (OpaquePass && !mForwardShading) {
                const Uint32 SurfaceStencil{Command.mPipeline->WritesGBuffer() ? Renderer::GBuffer::Surface : Renderer::GBuffer::Prelit};
                const Uint32 Stencil{SurfaceStencil | (MarkDecalReceivers && Receives ? Renderer::GBuffer::ReceivesDecals : 0u)};

                if (LastStencil != Stencil) {
                    mContext->OMSetDepthStencilState(mGBufferDepth.Get(), Stencil);
                    LastStencil = Stencil;
                }
            }

            const Renderer::FVertexFactory& VertexFactory{Command.mPipeline->GetVertexFactory()};
            if (LastPipeline != Command.mPipeline) {
                if (LastPipeline != nullptr && &LastPipeline->GetVertexFactory() != &VertexFactory) {
                    LastPipeline->GetVertexFactory().UnbindResources(mContext.Get());
                }

                if (SurfacePass) {
                    Renderer::RendererStats::PipelineBinds.Add();
                }

                Command.mPipeline->Bind(mContext.Get(), Rasterizer);

                LastPipeline = Command.mPipeline;
                LastMaterial = nullptr;
            }

            if (Command.mMaterial != nullptr && LastMaterial != Command.mMaterial) {
                Renderer::RendererStats::MaterialBinds.Add();

                if (TranslucencyPass) {
                    mContext->OMSetBlendState(GetTranslucencyBlendState(Command.mMaterial), nullptr, 0xFFFFFFFFu);
                }

                Asset::UTexture2D* Texture{Command.mMaterial->GetBaseColorTexture()};
                ID3D11ShaderResourceView* Resource{Texture != nullptr ? Texture->GetShaderResourceView() : mDefaultMaterialTexture->GetShaderResourceView()};
                const bool Landscape{Command.mPrimitive->mProxy->GetVertexFactoryType() == Engine::EVertexFactoryType::Landscape};
                const bool GraphMaterial{Command.mMaterial->GetMaterialGraph().has_value()};
                ID3D11SamplerState* Sampler{
                    Landscape && !GraphMaterial ? mMaterialClampSampler.Get() : mMaterialSampler.Get(),
                };

                Command.mMaterial->BindConstants(mContext.Get(), RenderCore::EShaderStage::Vertex | RenderCore::EShaderStage::Pixel, 2);

                Asset::UTexture2D* NormalTexture{Command.mMaterial->GetNormalMapTexture()};
                ID3D11ShaderResourceView* NormalResource{NormalTexture != nullptr ? NormalTexture->GetShaderResourceView() : nullptr};

                mContext->PSSetShaderResources(0, 1, &Resource);
                mContext->VSSetShaderResources(1, 1, &NormalResource);
                mContext->PSSetShaderResources(1, 1, &NormalResource);

                const Core::TStaticArray<Asset::UTexture2D*, 6> LightingTextures{Command.mMaterial->GetSpecularTexture(), Command.mMaterial->GetEmissiveTexture(), Command.mMaterial->GetReflectionTexture(), Command.mMaterial->GetORMTexture(), Command.mMaterial->GetLayerMaskTexture(), Command.mMaterial->GetLayerColorTexture()};
                Core::TStaticArray<ID3D11ShaderResourceView*, 6> LightingResources{};
                for (Index_t Slot{}; Slot < LightingResources.size(); ++Slot) {
                    if (LightingTextures[Slot] != nullptr) {
                        LightingResources[Slot] = LightingTextures[Slot]->GetShaderResourceView();
                    }
                }

                mContext->PSSetShaderResources(7, static_cast<UINT>(LightingResources.size()), LightingResources.data());

                mContext->VSSetSamplers(0, 1, &Sampler);
                mContext->PSSetSamplers(0, 1, &Sampler);

                if (GraphMaterial) {
                    Command.mMaterial->BindMaterialGraph(mContext.Get(), mDefaultMaterialTexture->GetShaderResourceView(), Sampler, mMaterialClampSampler.Get());
                    GraphResourcesBound = true;
                } else if (GraphResourcesBound) {
                    UnbindMaterialGraph(mContext.Get());
                    GraphResourcesBound = false;
                }

                if (SurfacePass && Landscape && !GraphMaterial) {
                    const auto& Textures{Command.mMaterial->GetLandscapeLayerTextures()};
                    Core::TStaticArray<ID3D11ShaderResourceView*, Asset::UMaterial::LandscapeLayerCount * 2> Views{};
                    for (Index_t Index{}; Index < Views.size(); ++Index) {
                        const auto* LayerTexture{Textures[Index].Get()};
                        Views[Index] = LayerTexture != nullptr ? LayerTexture->GetShaderResourceView() : nullptr;
                    }

                    // 공용 레이어 텍스처는 머티리얼 전환 시 바인딩하고, 가중치는 타일별로 바인딩합니다.
                    ID3D11SamplerState* WeightmapSampler{mMaterialClampSampler.Get()};
                    ID3D11SamplerState* LayerSampler{mMaterialSampler.Get()};
                    mContext->PSSetShaderResources(LandscapeLayerTextureSlot, static_cast<UINT>(Views.size()), Views.data());
                    mContext->PSSetSamplers(WeightmapSamplerSlot, 1, &WeightmapSampler);
                    mContext->PSSetSamplers(LandscapeLayerSamplerSlot, 1, &LayerSampler);
                }

                LastMaterial = Command.mMaterial;
            }

            if (LastMesh != Command.mMesh) {
                if (SurfacePass) {
                    Renderer::RendererStats::MeshBinds.Add();
                }

                Command.mMesh->Bind(mContext.Get());

                LastMesh = Command.mMesh;
            }

            const UINT FirstIndex{static_cast<UINT>(Command.mFirstIndex)};
            // 프리미티브별 정점 리소스는 드로 직전에 바인딩하고 Vertex Factory가 바뀌거나 패스가 끝날 때 해제합니다.
            if (!VertexFactory.BindResources(mContext.Get(), *Command.mPrimitive, Command.mClothAssetIndex)) {
                First = End;

                continue;
            }

            // 위치·법선 슬롯을 다른 버퍼로 바꾼 팩토리 뒤에는 다음 명령이 메시를 다시 연결해야 합니다.
            if (VertexFactory.ReplacesMeshStreams()) {
                LastMesh = nullptr;
            }

            if (Command.mPrimitive->mProxy->GetVertexFactoryType() == Engine::EVertexFactoryType::Landscape) {
                FLandscapeLodConstants Constants{};
                if (const auto* TileLod{Command.mLandscapeLod}; TileLod != nullptr) {
                    Constants.mBaseQuads = TileLod->mBaseQuads;
                    Constants.mDrawLod = static_cast<Uint32>(TileLod->GetMeshLod());
                    Constants.mMaxLod = TileLod->mMaxLod;
                    Constants.mInteriorLod = TileLod->mInteriorLod;
                    Constants.mEdgeLods = TileLod->mEdgeLods;
                }

                // 표면, 그림자와 디버그 오버레이가 동일한 지형 LOD 데이터를 사용합니다.
                mLandscapeLodBuffer.Update(mContext.Get(), Constants);
                mLandscapeLodBuffer.Bind(mContext.Get(), LodStages, 7);

                if (SurfacePass) {
                    const auto& Landscape{static_cast<const Engine::FLandscapeComponentSceneProxy&>(*Command.mPrimitive->mProxy)};
                    const auto& Weightmap{Landscape.GetWeightmapData()};
                    const auto* Material{Weightmap.mMaterial.Get()};
                    ID3D11ShaderResourceView* View{};
                    FLandscapeWeightmapConstants WeightConstants{};

                    // 머티리얼을 공유하는 타일도 각각의 Weightmap과 채널 배치를 바인딩합니다.
                    if (!GraphResourcesBound && Weightmap.mTexture != nullptr &&
                        Material != nullptr && Command.mMaterial == Material) {
                        const auto& Layers{Material->GetLandscapeLayers()};
                        if (Layers.size() == WeightConstants.mLayerTilesPerMeter.size()) {
                            View = Weightmap.mTexture->GetShaderResourceView();
                            WeightConstants.mChannelsByMaterialLayer = Weightmap.mChannelsByMaterialLayer;
                            WeightConstants.mInverseWeightmapSize = {
                                1.0f / static_cast<float>(Weightmap.mTexture->GetSizeX()),
                                1.0f / static_cast<float>(Weightmap.mTexture->GetSizeY()),
                            };
                            WeightConstants.mEnabled = (View != nullptr ? 1u : 0u);

                            // 반복 배율은 채널 배치와 같은 머티리얼 레이어 순서로 전달합니다.
                            for (Index_t LayerIndex{}; LayerIndex < Layers.size(); ++LayerIndex) {
                                WeightConstants.mLayerTilesPerMeter[LayerIndex] = Layers[LayerIndex].mTilesPerMeter;
                            }
                        }
                    }

                    mContext->PSSetShaderResources(WeightmapTextureSlot, 1, &View);
                    mLandscapeWeightmapBuffer.Update(mContext.Get(), WeightConstants);
                    mLandscapeWeightmapBuffer.Bind(mContext.Get(), RenderCore::EShaderStage::Vertex | RenderCore::EShaderStage::Pixel, WeightmapConstantsSlot);
                }
            }

            const bool Instanced{Command.mPipeline->IsInstanced()};

            if (!Instanced) {
                if (Brush != nullptr) {
                    const Core::TStaticArray<FVector4, 2> Constants{{
                        {BrushCenter.x, BrushCenter.y, Brush->mRadiusInQuads, Brush->mInnerRadiusInQuads},
                        {Brush->mColor, 0.0f}
                    }};
                    mLandscapeBrushBuffer.Update(mContext.Get(), Constants);
                    mLandscapeBrushBuffer.Bind(mContext.Get(), EShaderStage::Pixel, BrushConstantsSlot);
                }
                Command.mPrimitive->mObjectBuffer.Bind(mContext.Get(), RenderCore::EShaderStage::Vertex | RenderCore::EShaderStage::Pixel, 0);

            }

            if (Arguments != nullptr) {
                mContext->DrawIndexedInstancedIndirect(Arguments, DrawOffset);
            } else if (Instanced) {
                mContext->DrawIndexedInstanced(Command.mIndexCount, InstanceCount, FirstIndex, 0, static_cast<UINT>(First));
            } else {
                mContext->DrawIndexed(Command.mIndexCount, FirstIndex, 0);
            }

            if (SurfacePass) {
                Renderer::RendererStats::Triangles.Add(static_cast<double>(Command.mIndexCount / 3) * InstanceCount);
            }

            ++DrawCalls;
            First = End;
        }

        mMeshInstanceBuffer.Unbind(mContext.Get(), 4);
        mLandscapeLodBuffer.Unbind(mContext.Get(), LodStages, 7);
        if (Brush != nullptr) {
            mLandscapeBrushBuffer.Unbind(mContext.Get(), EShaderStage::Pixel, BrushConstantsSlot);
        }

        if (LastPipeline != nullptr) {
            LastPipeline->GetVertexFactory().UnbindResources(mContext.Get());
        }

        if (SurfacePass) {
            ID3D11ShaderResourceView* Empty{};
            ID3D11SamplerState* EmptySampler{};
            const Core::TStaticArray<ID3D11ShaderResourceView*, Asset::UMaterial::LandscapeLayerCount * 2> EmptyLayerResources{};

            mContext->PSSetShaderResources(WeightmapTextureSlot, 1, &Empty);
            mContext->PSSetShaderResources(LandscapeLayerTextureSlot, static_cast<UINT>(EmptyLayerResources.size()), EmptyLayerResources.data());
            mContext->PSSetSamplers(WeightmapSamplerSlot, 1, &EmptySampler);
            mContext->PSSetSamplers(LandscapeLayerSamplerSlot, 1, &EmptySampler);
            mLandscapeWeightmapBuffer.Unbind(mContext.Get(), RenderCore::EShaderStage::Vertex | RenderCore::EShaderStage::Pixel, WeightmapConstantsSlot);
            mContext->PSSetShaderResources(0, 1, &Empty);
            mContext->VSSetShaderResources(1, 1, &Empty);
            mContext->PSSetShaderResources(1, 1, &Empty);

            const Core::TStaticArray<ID3D11ShaderResourceView*, 6> EmptyLightingResources{};

            mContext->PSSetShaderResources(7, static_cast<UINT>(EmptyLightingResources.size()), EmptyLightingResources.data());
        }

        if (GraphResourcesBound) {
            UnbindMaterialGraph(mContext.Get());
        }

        return DrawCalls;
    }

}
