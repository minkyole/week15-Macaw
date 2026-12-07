/**
 * @file UMeshComponent.cpp
 * @brief 메시의 공통 머티리얼 참조와 슬롯별 덮어쓰기를 관리합니다.
 * @ingroup Engine
 */

#include "Core/Types.h"
#include "Engine/Component/UMeshComponent.h"
#include "Asset/FAssetManager.h"
#include "Asset/UMaterial.h"
#include "Asset/UStaticMesh.h"
#include "Core/Archive.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/FilePath.h"
#include "Engine/FPrimitiveSceneProxy.h"
#include "Engine/UWorld.h"
#include <algorithm>

namespace Engine {

    /**
     * @brief 전체 덮어쓰기 머티리얼의 프로젝트 상대 경로를 반환합니다.
     */
    const Core::FString& Engine::UMeshComponent::GetMaterialPath() const {
        return mMaterialPath;
    }

    /**
     * @brief 전체 덮어쓰기 머티리얼 경로를 검증·해석하고 렌더 상태를 갱신합니다.
     */
    bool Engine::UMeshComponent::SetMaterialPath(const Core::FString& Path) {
        if (Path.find('\0') != Core::FString::npos) {
            return false;
        }

        const std::filesystem::path AssetPath{Core::FilePath::FromUtf8(Path)};

        if (!Path.empty() && (Core::FilePath::GetContentMount(AssetPath) == Core::FilePath::EContentMount::Invalid || AssetPath.extension() != L".masset")) {
            return false;
        }

        for (const auto& Part : AssetPath) {
            if (Part == L"..") {
                return false;
            }
        }

        if (mMaterialPath == Path && (Path.empty() || mMaterial != nullptr)) {
            return true;
        }

        mMaterialPath = Path;
        ResolveMaterial();

        return true;
    }

    /**
     * @brief 메시 전체에 적용할 덮어쓰기 머티리얼의 비소유 주소를 반환합니다.
     */
    Asset::UMaterial* Engine::UMeshComponent::GetMaterial() const {
        return mMaterial;
    }

    /**
     * @brief 저장한 전체 덮어쓰기 머티리얼 경로를 에셋 참조로 해석합니다.
     */
    bool Engine::UMeshComponent::ResolveMaterial() {
        Asset::UMaterial* Material{LoadMaterial(mMaterialPath)};

        if (mMaterial != Material) {
            mMaterial = Material;

            MarkRenderStateDirty();
        }

        return mMaterialPath.empty() || mMaterial != nullptr;
    }

    bool Engine::UMeshComponent::IsVisualAssetPending() const {
        return std::ranges::any_of(mMaterialLoads, [](const auto& Pair) { return Pair.second.IsPending(); });
    }

    bool Engine::UMeshComponent::IsCollisionAssetPending() const {
        return false;
    }

    bool Engine::UMeshComponent::HasPendingRenderAssets() const {
        bool TexturesPending{};
        if (const auto* Material{GetMaterial()}) {
            TexturesPending = !Material->AreTexturesReady();
        } else if (const auto* Mesh{GetStaticMesh()}) {
            for (Index_t Slot{}; Slot < Mesh->GetMeshData().GetMaterialSlots().size(); ++Slot) {
                if (const auto* SlotMaterial{GetSlotMaterial(Slot)}) {
                    TexturesPending |= !SlotMaterial->AreTexturesReady();
                }
            }
        }

        return TexturesPending || IsVisualAssetPending();
    }

    /**
     * @brief 컴포넌트의 공통 상태와 머티리얼 슬롯을 메시 프록시에 복사합니다.
     */
    void Engine::UMeshComponent::InitializeMeshSceneProxy(Engine::FPrimitiveSceneProxy& Proxy) const {
        Asset::UStaticMesh* Mesh{GetStaticMesh()};

        InitializeSceneProxy(Proxy);
        Proxy.mMaterial = mMaterial;

        if (Mesh != nullptr) {
            for (Index_t Slot{}; Slot < Mesh->GetMeshData().GetMaterialSlots().size(); ++Slot) {
                Proxy.mMaterials.push_back(GetSlotMaterial(Slot));
            }
        }
    }

    /**
     * @brief 지정 슬롯의 덮어쓰기 머티리얼 경로를 반환합니다.
     */
    const Core::FString& Engine::UMeshComponent::GetSlotMaterialPath(Index_t Slot) const {
        static const Core::FString Empty{};

        return Slot < mMaterialOverrides.size() ? mMaterialOverrides[Slot] : Empty;
    }

    /**
     * @brief 전체 덮어쓰기·슬롯 덮어쓰기·메시 기본값 순으로 슬롯 머티리얼을 구합니다.
     */
    Asset::UMaterial* Engine::UMeshComponent::GetSlotMaterial(Index_t Slot) const {
        Asset::UStaticMesh* Mesh{GetStaticMesh()};

        if (mMaterial != nullptr) {
            return mMaterial;
        }

        if (!GetSlotMaterialPath(Slot).empty()) {
            return LoadMaterial(GetSlotMaterialPath(Slot));
        }

        return Mesh != nullptr && Slot < Mesh->GetMeshData().GetMaterialSlots().size() ? LoadMaterial(Mesh->GetMeshData().GetMaterialSlots()[Slot].GetMaterialPath()) : nullptr;
    }

    /**
     * @brief 지정 슬롯의 머티리얼 경로를 검증해 덮어쓰기에 반영합니다.
     */
    bool Engine::UMeshComponent::SetSlotMaterialPath(Index_t Slot, const Core::FString& Path) {
        Asset::UStaticMesh* Mesh{GetStaticMesh()};

        if (Mesh == nullptr || Slot >= Mesh->GetMeshData().GetMaterialSlots().size()) {
            return false;
        }

        const std::filesystem::path AssetPath{Core::FilePath::FromUtf8(Path)};

        if (Path.find('\0') != Core::FString::npos || (!Path.empty() && (Core::FilePath::GetContentMount(AssetPath) == Core::FilePath::EContentMount::Invalid || AssetPath.extension() != L".masset"))) {
            return false;
        }

        for (const auto& Part : AssetPath) {
            if (Part == L"..") {
                return false;
            }
        }

        if (mMaterialOverrides.size() <= Slot) {
            mMaterialOverrides.resize(Slot + 1);
        }

        mMaterialOverrides[Slot] = Path;

        MarkRenderStateDirty();

        return true;
    }

    /**
     * @brief 슬롯별 머티리얼 덮어쓰기 경로 배열을 반환합니다.
     */
    const Core::TArray<Core::FString>& Engine::UMeshComponent::GetSlotMaterialPaths() const {
        return mMaterialOverrides;
    }

    /**
     * @brief 슬롯별 머티리얼 경로 배열을 검증해 덮어쓰기를 교체합니다.
     */
    bool Engine::UMeshComponent::SetSlotMaterialPaths(const Core::TArray<Core::FString>& Paths) {
        for (const Core::FString& Override : Paths) {
            const auto Path{Core::FilePath::FromUtf8(Override)};
            bool Valid{Override.find('\0') == Core::FString::npos && (Path.empty() || (Core::FilePath::GetContentMount(Path) != Core::FilePath::EContentMount::Invalid && Path.extension() == L".masset"))};

            for (const auto& Part : Path) {
                Valid = Valid && Part != L"..";
            }

            if (!Valid) {
                return false;
            }
        }

        mMaterialOverrides = Paths;

        MarkRenderStateDirty();

        return true;
    }

    /**
     * @brief 월드의 에셋 관리자에서 지정한 머티리얼을 조회합니다.
     */
    Asset::UMaterial* Engine::UMeshComponent::LoadMaterial(const Core::FString& Path) const {
        Asset::FAssetManager* Assets{GetWorld() != nullptr ? GetWorld()->GetAssets() : nullptr};

        if (Assets == nullptr || Path.empty()) {
            return nullptr;
        }

        const auto Weak{CoreUObject::MakeObjectRef(const_cast<Engine::UMeshComponent*>(this))};

        return mMaterialLoads[Path].Resolve<Asset::UMaterial>(Assets, Path, [Weak] {
            if (auto* Component{Weak.Get()}; Component != nullptr && Component->IsRegistered()) {
                Component->ResolveMaterial();
                Component->MarkRenderStateDirty();
            }
        });
    }

    /**
     * @brief 월드에 등록된 컴포넌트가 참조하는 에셋과 렌더 상태를 준비합니다.
     */
    void Engine::UMeshComponent::OnRegister() {
        ResolveMesh();
        ResolveMaterial();
    }

    /**
     * @brief 슬롯별 머티리얼 경로를 비우고 렌더 상태를 갱신 대상으로 표시합니다.
     */
    void Engine::UMeshComponent::ClearMaterialOverrides() {
        if (!mMaterialOverrides.empty()) {
            mMaterialOverrides.clear();
            MarkRenderStateDirty();
        }
    }

    /**
     * @brief 등록된 렌더 상태와 월드 연결을 해제합니다.
     */
    void Engine::UMeshComponent::UnregisterComponent() {
        Engine::UWorld::FDispatchScope Scope{GetWorld()};

        Engine::UPrimitiveComponent::UnregisterComponent();

        mMaterialLoads.clear();
        mMaterial = nullptr;
    }

}
