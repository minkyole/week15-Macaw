#pragma once

#include "Core/Types.h"

#include <chrono>
#include <filesystem>

namespace Asset {

    class FAssetPayloadReader;

    struct FTextureMipRange {
        Uint64 mOffset{};
        Uint32 mRowPitch{};
        Uint32 mSize{};
        bool mCanStart{};
    };

    struct FTextureMipSource {
        std::filesystem::path mPath{};
        std::filesystem::file_time_type mWriteTime{};
        Uint64 mDDSOffset{};
        Uint32 mDDSSize{};
        Uint32 mTailMip{};
        Core::TArray<Asset::FTextureMipRange> mRanges{};

        Uint32 GetValidFirstMip(Uint32 Mip) const;
        Uint64 GetBytes(Uint32 FirstMip, Uint32 EndMip) const;
        bool IsCurrent() const;
        bool ReadMips(Uint32 FirstMip, Uint32 EndMip, Core::TArray<Core::TArray<Uint8>>& Levels) const;
        bool ReadDDS(Core::TArray<Uint8>& Bytes) const;

    private:
        bool OpenReader(Asset::FAssetPayloadReader& Reader) const;
    };

    struct FTextureMipStreaming {
        std::shared_ptr<const Asset::FTextureMipSource> mSource{};
        Core::TArray<Core::TArray<Uint8>> mLevels{};
        std::chrono::steady_clock::time_point mLastUse{};
        std::chrono::steady_clock::time_point mWantedSince{};
        Uint32 mResidentMip{};
        Uint32 mGPUMip{~Uint32{}};
        Uint32 mRequestedMip{~Uint32{}};
        Uint32 mWantedMip{};
        bool mFailed{};
    };

}
