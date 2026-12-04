#pragma once

#include "Core/FRevision.h"
#include "Core/Types.h"

#include <functional>
#include <memory>
#include <utility>

namespace CoreUObject {
    class UClass;
    class UObject;
}

namespace Asset {

    class FAssetLoadHandle;
    class FAssetManager;
    class UTexture2D;

    class FDeferredAssetLoad {
    public:
        using FCompletion = std::function<void()>;

    public:
        FDeferredAssetLoad() = default;
        ~FDeferredAssetLoad();
        FDeferredAssetLoad(const Asset::FDeferredAssetLoad&) = delete;
        Asset::FDeferredAssetLoad& operator=(const Asset::FDeferredAssetLoad&) = delete;

    public:
        template <typename T>
        T* Resolve(Asset::FAssetManager* Assets, const Core::FString& Path, Asset::FDeferredAssetLoad::FCompletion Completion = {});

        Asset::UTexture2D* ResolveLinearTexture(Asset::FAssetManager* Assets, const Core::FString& Path, Asset::FDeferredAssetLoad::FCompletion Completion = {});
        bool IsPending() const;
        void Reset();

    private:
        CoreUObject::UObject* ResolveAsset(Asset::FAssetManager* Assets, const Core::FString& Path, const CoreUObject::UClass* Class, Asset::FDeferredAssetLoad::FCompletion Completion, bool Linear = false);

    private:
        Asset::FAssetManager* mAssets{};
        Core::FString mPath{};
        Core::FRevision mRevision{};
        std::shared_ptr<Asset::FAssetLoadHandle> mRequest{};
    };

    template <typename T>
    T* FDeferredAssetLoad::Resolve(Asset::FAssetManager* Assets, const Core::FString& Path, Asset::FDeferredAssetLoad::FCompletion Completion) {
        return static_cast<T*>(ResolveAsset(Assets, Path, T::StaticClass(), std::move(Completion)));
    }

}
