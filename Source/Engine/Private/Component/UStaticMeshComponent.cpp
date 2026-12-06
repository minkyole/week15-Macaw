/**
 * @file UStaticMeshComponent.cpp
 * @brief 기본 프리미티브 또는 정적 메시 에셋을 머티리얼과 함께 표시하는 컴포넌트입니다.
 * @ingroup Engine
 */

#include "Engine/Component/UStaticMeshComponent.h"
#include "Core/FilePath.h"
#include "Core/Base/ErrorHandler.h"
#include "Engine/EPrimitiveType.h"
#include "Engine/FStaticMeshSceneProxy.h"
#include "Engine/PrimitiveBodySetup.h"
#include "Asset/FAssetManager.h"
#include "Asset/UStaticMesh.h"
#include "Engine/UWorld.h"

#include <algorithm>
#include <bit>

namespace Engine {

    /**
     * @brief UStaticMeshComponent의 초기 상태와 전달받은 의존성을 구성합니다.
     */
    Engine::UStaticMeshComponent::UStaticMeshComponent() {
        Engine::USceneComponent::SetMobility(Engine::EComponentMobility::Static);
    }

    /**
     * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
     */
    Engine::UStaticMeshComponent::~UStaticMeshComponent() = default;

    std::unique_ptr<Engine::FPrimitiveSceneProxy> Engine::UStaticMeshComponent::CreateSceneProxy() const {
        auto Proxy{std::make_unique<Engine::FStaticMeshSceneProxy>()};
        InitializeMeshSceneProxy(*Proxy);

        return Proxy;
    }

    /**
     * @brief 표시할 프리미티브 메시 종류를 반환합니다.
     */
    Engine::EPrimitiveType Engine::UStaticMeshComponent::GetPrimitiveType() const {
        return mPrimitive;
    }

    /**
     * @brief 지원되는 프리미티브 종류를 검증하고 렌더 상태 갱신을 예약합니다.
     */
    bool Engine::UStaticMeshComponent::SetPrimitiveType(Engine::EPrimitiveType Type) {
        if (Type >= Engine::EPrimitiveType::Count) {
            return false;
        }

        if (mPrimitive != Type) {
            mPrimitive = Type;
            mPrimitiveBodySetup.reset();
            Engine::UWorld::MarkRaycastStructureChanged();

            MarkRenderStateDirty();
            RecreatePhysicsState();
        }

        return true;
    }

    /**
     * @brief 이 컴포넌트에 설정된 프로젝트 상대 메시 에셋 경로를 반환합니다.
     */
    const Core::FString& Engine::UStaticMeshComponent::GetMeshPath() const {
        return mMeshPath;
    }

    /**
     * @brief 프로젝트의 메시 에셋 경로를 검증하고 컴포넌트의 렌더 상태를 갱신합니다.
     */
    bool Engine::UStaticMeshComponent::SetMeshPath(const Core::FString& Path) {
        if (Path.find('\0') != Core::FString::npos) {
            return false;
        }

        const std::filesystem::path AssetPath{Core::FilePath::FromUtf8(Path)};

        if (!Path.empty() && (Core::FilePath::GetContentMount(AssetPath) == Core::FilePath::EContentMount::Invalid || AssetPath.extension() != L".masset")) {
            return false;
        }

        if (mMeshPath == Path && (Path.empty() || mStaticMesh != nullptr)) {
            return true;
        }

        const bool Changed{mMeshPath != Path};
        const auto* Previous{mStaticMesh.Get()};

        if (Changed) {
            ClearMaterialOverrides();
            mPrimitiveBodySetup.reset();
            mMeshLoad.Reset();
            mMeshPath = Path;
            MarkRenderStateDirty();
        }

        ResolveMesh();

        if (Changed && Previous == mStaticMesh.Get()) {
            RecreatePhysicsState();
        }

        return true;
    }

    Uint32 Engine::UStaticMeshComponent::GetLightmapResolution() const {
        return mLightmapResolution;
    }

    void Engine::UStaticMeshComponent::SetLightmapResolution(Uint32 Resolution) {
        mLightmapResolution = Resolution == 0 ? 0 : std::bit_ceil(std::clamp(Resolution, 8u, 128u));
    }

    /**
     * @brief 프리미티브가 사용하는 정적 메시의 비소유 주소를 반환합니다.
     */
    Asset::UStaticMesh* Engine::UStaticMeshComponent::GetStaticMesh() const {
        return mStaticMesh;
    }

    /**
     * @brief 메시의 CPU 정점 속성·인덱스 데이터 참조를 반환합니다.
     */
    const Asset::FMeshData& Engine::UStaticMeshComponent::GetMeshData() const {
        if (mStaticMesh != nullptr) {
            return mStaticMesh->GetMeshData();
        }

        if (mMeshPath.empty()) {
            return Engine::UPrimitiveComponent::GetMeshData();
        }

        static const Asset::FMeshData EmptyMesh{};

        return EmptyMesh;
    }

    /**
     * @brief 등록된 렌더 상태와 월드 연결을 해제합니다.
     */
    void Engine::UStaticMeshComponent::UnregisterComponent() {
        Engine::UWorld::FDispatchScope Scope{GetWorld()};

        Engine::UMeshComponent::UnregisterComponent();

        mMeshLoad.Reset();
        mStaticMesh = nullptr;
    }

    /**
     * @brief 저장된 메시 경로를 에셋 관리자에서 해석하고 렌더 상태를 갱신합니다.
     */
    bool Engine::UStaticMeshComponent::ResolveMesh() {
        Asset::UStaticMesh* Mesh{LoadMesh(mMeshPath)};

        if (mStaticMesh != Mesh) {
            mStaticMesh = Mesh;
            Engine::UWorld::MarkRaycastStructureChanged();

            MarkRenderStateDirty();
            RecreatePhysicsState();
        }

        return mMeshPath.empty() || mStaticMesh != nullptr;
    }

    bool Engine::UStaticMeshComponent::IsVisualAssetPending() const {
        return UMeshComponent::IsVisualAssetPending() || mMeshLoad.IsPending();
    }

    bool Engine::UStaticMeshComponent::IsCollisionAssetPending() const {
        return mCollisionEnabled && mMeshLoad.IsPending();
    }

    /**
     * @brief 현재 표시·에셋 상태에서 렌더 프록시를 생성할지 판정합니다.
     */
    bool Engine::UStaticMeshComponent::ShouldCreateRenderState() const {
        return mMeshPath.empty() || mStaticMesh != nullptr;
    }

    bool Engine::UStaticMeshComponent::IsCollisionEnabled() const {
        return mCollisionEnabled;
    }

    void Engine::UStaticMeshComponent::SetCollisionEnabled(bool Enabled) {
        if (mCollisionEnabled != Enabled) {
            mCollisionEnabled = Enabled;
            RecreatePhysicsState();
        }
    }

    /**
     * @brief 충돌이 켜져 있으면 표시 중인 메시에 맞는 충돌 형상을 반환합니다.
     */
    const PhysicsRuntime::UBodySetup* Engine::UStaticMeshComponent::GetBodySetup() const {
        if (!mCollisionEnabled) {
            return nullptr;
        }

        if (mMeshPath.empty()) {
            if (mPrimitiveBodySetup == nullptr) {
                mPrimitiveBodySetup = Engine::AcquirePrimitiveBodySetup(mPrimitive);
            }

            return mPrimitiveBodySetup.get();
        }

        return mStaticMesh != nullptr ? mStaticMesh->GetBodySetup() : nullptr;
    }

    /**
     * @brief Content 상대 경로의 메시를 에셋 관리자에서 조회합니다.
     */
    Asset::UStaticMesh* Engine::UStaticMeshComponent::LoadMesh(const Core::FString& Path) {
        Asset::FAssetManager* Assets{GetWorld() != nullptr ? GetWorld()->GetAssets() : nullptr};
        const auto Weak{CoreUObject::MakeObjectRef(this)};

        return mMeshLoad.Resolve<Asset::UStaticMesh>(Assets, Path, [Weak] {
            if (auto* Component{Weak.Get()}; Component != nullptr && Component->IsRegistered()) {
                Component->ResolveMesh();
            }
        });
    }

}
