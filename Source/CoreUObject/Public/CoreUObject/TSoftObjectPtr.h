#pragma once

#include "Core/Types.h"

#include <type_traits>
#include <utility>

namespace CoreUObject {

    template <typename T>
    class TSoftObjectPtr {
    public:
        TSoftObjectPtr() = default;
        explicit TSoftObjectPtr(Core::FString Path);

    public:
        const Core::FString& GetPath() const;
        bool IsNull() const;
        void Reset();

    private:
        Core::FString mPath{};
    };

    template <typename T>
    struct TIsSoftObjectPtr : std::false_type {
    };

    template <typename T>
    struct TIsSoftObjectPtr<CoreUObject::TSoftObjectPtr<T>> : std::true_type {
    };

    template <typename T>
    TSoftObjectPtr<T>::TSoftObjectPtr(Core::FString Path)
        : mPath{std::move(Path)} {
    }

    template <typename T>
    const Core::FString& TSoftObjectPtr<T>::GetPath() const {
        return mPath;
    }

    template <typename T>
    bool TSoftObjectPtr<T>::IsNull() const {
        return mPath.empty();
    }

    template <typename T>
    void TSoftObjectPtr<T>::Reset() {
        mPath.clear();
    }

}
