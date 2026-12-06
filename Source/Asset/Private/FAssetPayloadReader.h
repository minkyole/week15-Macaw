#pragma once

#include "Asset/FAssetFile.h"

#include <fstream>

namespace Asset {

    class FAssetPayloadReader {
    public:
        bool OpenAsset(const std::filesystem::path& Path, Asset::EAssetType& Type, Core::FGuid& Guid, Core::FString& Error);
        bool OpenRaw(const std::filesystem::path& Path);

        Uint64 GetSize() const;
        bool Read(Uint64 Offset, std::span<Uint8> Bytes);

    private:
        void Reset();
        bool ReadAt(Uint64 Offset, std::span<Uint8> Bytes);
        bool ReadChunk(std::size_t ChunkIndex);

    private:
        std::ifstream mInput{};
        Core::TArray<std::ifstream> mPartInputs{};
        Uint64 mSize{};
        Uint64 mPayloadOffset{};
        Core::TArray<Uint64> mChunkOffsets{};
        Core::TArray<Uint8> mCompressedChunk{};
        Core::TArray<Uint8> mDecodedChunk{};
        Uint64 mCachedChunkOffset{~Uint64{}};
    };

}
