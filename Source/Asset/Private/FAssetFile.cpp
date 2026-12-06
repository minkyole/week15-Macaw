/**
 * @file FAssetFile.cpp
 * @brief 에셋 파일의 종류, 버전, 무결성 검사와 바이너리 입출력에 대한 구현입니다.
 * @ingroup Asset
 */

#include "Asset/FAssetFile.h"
#include "Core/FAtomicFileWriter.h"
#include "Core/FilePath.h"
#include "Core/LoadingStatus.h"
#include "Core/Types.h"
#include "FAssetPayloadReader.h"

#include <zstd.h>
#include <algorithm>
#include <memory>

namespace Asset {

    /**
     * @brief 이 구현 파일에서만 사용하는 내부 상태와 보조 함수입니다.
     */
    namespace {
        /**
         * @brief Macaw 에셋 파일을 식별하는 헤더의 매직 바이트입니다.
         */
        constexpr Core::TStaticArray<char, 8> AssetMagic{'M', 'A', 'C', 'A', 'W', 'A', 'S', 'T'};

        /**
         * @brief 현재 지원하는 에셋 파일 형식 버전입니다.
         */
        constexpr Uint32 InitialAssetVersion{1};
        constexpr Uint32 GuidAssetVersion{2};
        constexpr Uint32 ThumbnailAssetVersion{3};
        constexpr Uint32 CompressedAssetVersion{4};

        /**
         * @brief 에셋 파일에서 허용하는 최대 페이로드 바이트 수입니다.
         */
        constexpr Uint64 MaximumPayload{512ULL * 1024 * 1024};
        constexpr Uint32 MaximumThumbnail{1024 * 1024};
        constexpr Uint64 MaximumRedirectorPayload{128 * 1024};
        constexpr std::size_t PayloadChunkSize{256 * 1024};
        constexpr Uint64 MaximumStoredPayload{MaximumPayload / PayloadChunkSize * (sizeof(Uint32) + ZSTD_COMPRESSBOUND(PayloadChunkSize))};

        /**
         * @brief 페이로드 앞에 저장하는 에셋 헤더의 바이트 수입니다.
         */
        constexpr Uint64 HeaderSize{24};
        constexpr Uint64 GuidHeaderSize{HeaderSize + 16};
        constexpr Uint64 ThumbnailHeaderSize{GuidHeaderSize + sizeof(Uint32)};
        constexpr Uint64 CompressedHeaderSize{ThumbnailHeaderSize + sizeof(Uint64)};

        struct FAssetHeader {
            Uint32 mVersion{};
            Asset::EAssetType mType{};
            Uint64 mSize{};
            Core::FGuid mGuid{Core::FGuid::Null()};
            Uint32 mThumbnailSize{};
            Uint64 mStoredSize{};
        };

        bool IsValidAssetType(Asset::EAssetType Type) {
            return Type >= Asset::EAssetType::Scene && Type <= Asset::EAssetType::StateTree;
        }

        std::size_t GetChunkCount(Uint64 Size) {
            return static_cast<std::size_t>((Size + PayloadChunkSize - 1) / PayloadChunkSize);
        }

        /**
         * @brief 에셋 파일을 열고 매직·버전·종류·데이터 크기를 검증합니다.
         * @param[in] Path 열 에셋 파일의 경로입니다.
         * @param[in,out] Input 검증할 에셋 파일을 열고 헤더를 읽을 입력 스트림입니다.
         * @param[out] Header 읽을 에셋의 헤더입니다.
         * @param[out] Error 실패 원인을 받을 오류 문자열입니다.
         * @return 요청한 처리를 완료하면 true, 실패하면 false입니다.
         */
        bool ReadHeader(const std::filesystem::path& Path, std::ifstream& Input, FAssetHeader& Header, Core::FString& Error) {
            Error.clear();
            if (Core::FilePath::ToLowerExtension(Path) != L".masset") {
                Error = "Cannot read asset file or invalid asset size";
                return false;
            }

            Input.open(Path, std::ios::binary | std::ios::ate);
            const Uint64 FileSize{static_cast<Uint64>(Input.tellg())};
            if (!Input || FileSize < HeaderSize || FileSize > CompressedHeaderSize + MaximumStoredPayload + MaximumThumbnail) {
                Error = "Cannot read asset file or invalid asset size";
                return false;
            }

            Input.seekg(0);
            Core::TStaticArray<char, 8> Magic{};
            Uint32 TypeValue{};

            Input.read(Magic.data(), Magic.size());
            Input.read(reinterpret_cast<char*>(&Header.mVersion), sizeof(Header.mVersion));
            Input.read(reinterpret_cast<char*>(&TypeValue), sizeof(TypeValue));
            Input.read(reinterpret_cast<char*>(&Header.mSize), sizeof(Header.mSize));

            if (!Input || Magic != AssetMagic || Header.mVersion < InitialAssetVersion || Header.mVersion > CompressedAssetVersion || Header.mSize == 0 || Header.mSize > MaximumPayload) {
                Error = "Invalid asset header, version or type";
                return false;
            }

            if (Header.mVersion >= GuidAssetVersion) {
                Input.read(reinterpret_cast<char*>(Header.mGuid.mBytes.data()), Header.mGuid.mBytes.size());
            }

            if (Header.mVersion >= ThumbnailAssetVersion) {
                Input.read(reinterpret_cast<char*>(&Header.mThumbnailSize), sizeof(Header.mThumbnailSize));
            }

            Header.mStoredSize = Header.mSize;
            if (Header.mVersion == CompressedAssetVersion) {
                Input.read(reinterpret_cast<char*>(&Header.mStoredSize), sizeof(Header.mStoredSize));
            }

            Header.mType = static_cast<Asset::EAssetType>(TypeValue);
            const Uint64 ActualHeaderSize{static_cast<Uint64>(Input.tellg())};
            const bool InvalidRedirector{Header.mType == Asset::EAssetType::Redirector && (Header.mSize > MaximumRedirectorPayload || Header.mGuid.IsValid() || Header.mThumbnailSize != 0)};
            if (!Input || !IsValidAssetType(Header.mType) || InvalidRedirector || (Header.mVersion == GuidAssetVersion && !Header.mGuid.IsValid()) || Header.mStoredSize == 0 || Header.mStoredSize > MaximumStoredPayload || Header.mThumbnailSize > MaximumThumbnail || FileSize != ActualHeaderSize + Header.mStoredSize + Header.mThumbnailSize) {
                Error = "Invalid asset header, version or type";
                return false;
            }

            return true;
        }

        void WriteHeader(std::ostream& Output, const FAssetHeader& Header) {
            const Uint32 TypeValue{static_cast<Uint32>(Header.mType)};
            Output.write(AssetMagic.data(), AssetMagic.size());
            Output.write(reinterpret_cast<const char*>(&Header.mVersion), sizeof(Header.mVersion));
            Output.write(reinterpret_cast<const char*>(&TypeValue), sizeof(TypeValue));
            Output.write(reinterpret_cast<const char*>(&Header.mSize), sizeof(Header.mSize));
            Output.write(reinterpret_cast<const char*>(Header.mGuid.mBytes.data()), Header.mGuid.mBytes.size());
            Output.write(reinterpret_cast<const char*>(&Header.mThumbnailSize), sizeof(Header.mThumbnailSize));

            if (Header.mVersion == CompressedAssetVersion) {
                Output.write(reinterpret_cast<const char*>(&Header.mStoredSize), sizeof(Header.mStoredSize));
            }
        }

        bool WriteCompressedPayload(std::ostream& Output, FAssetHeader& Header, std::span<const Uint8> Payload, Core::FString& Error) {
            std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> Context{ZSTD_createCCtx(), ZSTD_freeCCtx};
            if (!Context || ZSTD_isError(ZSTD_CCtx_setParameter(Context.get(), ZSTD_c_checksumFlag, 1))) {
                Error = "Cannot initialize Zstandard compression";
                return false;
            }

            Core::TArray<Uint32> ChunkSizes{};
            ChunkSizes.resize(GetChunkCount(Payload.size()));
            const auto TableSize{static_cast<std::streamsize>(ChunkSizes.size() * sizeof(Uint32))};
            Output.seekp(static_cast<std::streamoff>(CompressedHeaderSize) + TableSize);

            Core::TArray<Uint8> Compressed{};
            Compressed.resize(ZSTD_compressBound(std::min(Payload.size(), PayloadChunkSize)));
            Header.mStoredSize = static_cast<Uint64>(TableSize);

            for (Uint32& ChunkSize : ChunkSizes) {
                const auto Chunk{Payload.first(std::min(Payload.size(), PayloadChunkSize))};
                const std::size_t StoredSize{ZSTD_compress2(Context.get(), Compressed.data(), Compressed.size(), Chunk.data(), Chunk.size())};
                if (ZSTD_isError(StoredSize)) {
                    Error = Core::FString{"Cannot compress asset payload: "} + ZSTD_getErrorName(StoredSize);
                    return false;
                }

                if (!Output.write(reinterpret_cast<const char*>(Compressed.data()), static_cast<std::streamsize>(StoredSize))) {
                    Error = "Cannot write compressed asset payload";
                    return false;
                }

                ChunkSize = static_cast<Uint32>(StoredSize);
                Header.mStoredSize += StoredSize;
                Payload = Payload.subspan(Chunk.size());
            }

            Output.seekp(0);
            WriteHeader(Output, Header);
            if (!Output.write(reinterpret_cast<const char*>(ChunkSizes.data()), TableSize)) {
                Error = "Cannot write compressed asset header";
                return false;
            }

            return true;
        }

        bool RewriteAssetFile(const std::filesystem::path& Path, std::ifstream& Input, FAssetHeader Header, std::span<const Uint8> Thumbnail, std::filesystem::file_time_type SavedTime, Core::FString& Error) {
            Core::FAtomicFileWriter Writer{};
            if (!Writer.Open(Path, Error)) {
                return false;
            }

            Header.mVersion = std::max(Header.mVersion, ThumbnailAssetVersion);
            Header.mThumbnailSize = static_cast<Uint32>(Thumbnail.size());
            std::ostream& Output{Writer.GetStream()};
            WriteHeader(Output, Header);

            Core::TStaticArray<char, 64 * 1024> Buffer{};
            for (Uint64 Remaining{Header.mStoredSize}; Remaining != 0;) {
                const Uint64 Bytes{std::min<Uint64>(Remaining, Buffer.size())};
                const auto Count{static_cast<std::streamsize>(Bytes)};
                if (!Input.read(Buffer.data(), Count) || !Output.write(Buffer.data(), Count)) {
                    Error = "Cannot copy the asset payload";
                    return false;
                }

                Remaining -= Bytes;
            }

            if (!Thumbnail.empty()) {
                Output.write(reinterpret_cast<const char*>(Thumbnail.data()), static_cast<std::streamsize>(Thumbnail.size()));
            }
            Input.close();

            std::error_code Code{};
            if (std::filesystem::last_write_time(Path, Code) != SavedTime || Code) {
                Error = "Asset changed before its file could be updated";
                return false;
            }

            return Writer.Commit(Error);
        }
    }

    bool FAssetPayloadReader::OpenAsset(const std::filesystem::path& Path, Asset::EAssetType& Type, Core::FGuid& Guid, Core::FString& Error) {
        Reset();
        Guid = Core::FGuid::Null();

        FAssetHeader Header{};
        if (!ReadHeader(Path, mInput, Header, Error)) {
            return false;
        }

        mPayloadOffset = static_cast<Uint64>(mInput.tellg());
        if (Header.mVersion == CompressedAssetVersion) {
            const std::size_t ChunkCount{GetChunkCount(Header.mSize)};
            Core::TArray<Uint32> ChunkSizes{};
            ChunkSizes.resize(ChunkCount);
            const Uint64 TableSize{ChunkSizes.size() * sizeof(Uint32)};
            if (Header.mStoredSize <= TableSize || !mInput.read(reinterpret_cast<char*>(ChunkSizes.data()), static_cast<std::streamsize>(TableSize))) {
                Error = "Invalid compressed asset chunk table";
                return false;
            }

            mChunkOffsets.reserve(ChunkCount + 1);
            Uint64 StoredOffset{TableSize};
            Uint64 Remaining{Header.mSize};
            for (const Uint32 ChunkSize : ChunkSizes) {
                const Uint64 DecodedSize{std::min<Uint64>(Remaining, PayloadChunkSize)};
                if (ChunkSize == 0 || ChunkSize > ZSTD_compressBound(static_cast<std::size_t>(DecodedSize)) || ChunkSize > Header.mStoredSize - StoredOffset) {
                    Error = "Invalid compressed asset chunk size";
                    return false;
                }

                mChunkOffsets.push_back(mPayloadOffset + StoredOffset);
                StoredOffset += ChunkSize;
                Remaining -= DecodedSize;
            }

            if (StoredOffset != Header.mStoredSize) {
                Error = "Invalid compressed asset payload size";
                return false;
            }

            mChunkOffsets.push_back(mPayloadOffset + StoredOffset);
        }

        mSize = Header.mSize;
        Type = Header.mType;
        Guid = Header.mGuid;
        return true;
    }

    bool FAssetPayloadReader::OpenRaw(const std::filesystem::path& Path) {
        Reset();
        mInput.open(Path, std::ios::binary | std::ios::ate);
        const Uint64 Size{static_cast<Uint64>(mInput.tellg())};
        if (!mInput || Size == 0 || Size > MaximumPayload) {
            return false;
        }

        mSize = Size;
        return true;
    }

    Uint64 FAssetPayloadReader::GetSize() const {
        return mSize;
    }

    bool FAssetPayloadReader::Read(Uint64 Offset, std::span<Uint8> Bytes) {
        if (mSize == 0 || Offset > mSize || Bytes.size() > mSize - Offset) {
            return false;
        }

        if (Bytes.empty()) {
            return true;
        }

        if (mChunkOffsets.empty()) {
            return ReadAt(mPayloadOffset + Offset, Bytes);
        }

        while (!Bytes.empty()) {
            const auto ChunkIndex{static_cast<std::size_t>(Offset / PayloadChunkSize)};
            const auto ChunkOffset{static_cast<std::size_t>(Offset % PayloadChunkSize)};
            if (!ReadChunk(ChunkIndex)) {
                return false;
            }

            const std::size_t Count{std::min(Bytes.size(), mDecodedChunk.size() - ChunkOffset)};
            std::copy_n(mDecodedChunk.data() + ChunkOffset, Count, Bytes.data());
            Bytes = Bytes.subspan(Count);
            Offset += Count;
        }

        return true;
    }

    void FAssetPayloadReader::Reset() {
        mInput = std::ifstream{};
        mSize = 0;
        mPayloadOffset = 0;
        mChunkOffsets.clear();
        mCachedChunkOffset = 0;
    }

    bool FAssetPayloadReader::ReadAt(Uint64 Offset, std::span<Uint8> Bytes) {
        mInput.seekg(static_cast<std::streamoff>(Offset));
        return static_cast<bool>(mInput.read(reinterpret_cast<char*>(Bytes.data()), static_cast<std::streamsize>(Bytes.size())));
    }

    bool FAssetPayloadReader::ReadChunk(std::size_t ChunkIndex) {
        const Uint64 Offset{mChunkOffsets[ChunkIndex]};
        if (mCachedChunkOffset == Offset) {
            return true;
        }

        mCachedChunkOffset = 0;
        mCompressedChunk.resize(static_cast<std::size_t>(mChunkOffsets[ChunkIndex + 1] - Offset));
        const auto DecodedSize{static_cast<std::size_t>(std::min<Uint64>(PayloadChunkSize, mSize - ChunkIndex * PayloadChunkSize))};
        if (!ReadAt(Offset, mCompressedChunk) || ZSTD_getFrameContentSize(mCompressedChunk.data(), mCompressedChunk.size()) != DecodedSize || ZSTD_findFrameCompressedSize(mCompressedChunk.data(), mCompressedChunk.size()) != mCompressedChunk.size()) {
            return false;
        }

        mDecodedChunk.resize(DecodedSize);
        if (ZSTD_decompress(mDecodedChunk.data(), mDecodedChunk.size(), mCompressedChunk.data(), mCompressedChunk.size()) != DecodedSize) {
            return false;
        }

        mCachedChunkOffset = Offset;
        return true;
    }

    /**
     * @brief 에셋 파일 헤더를 검사하여 저장된 에셋 종류를 읽습니다.
     */
    bool Asset::FAssetFile::GetType(const std::filesystem::path& Path, Asset::EAssetType& Type, Core::FString& Error) {
        Core::FGuid Guid{Core::FGuid::Null()};

        return GetIdentity(Path, Type, Guid, Error);
    }

    bool FAssetFile::GetIdentity(const std::filesystem::path& Path, Asset::EAssetType& Type, Core::FGuid& Guid, Core::FString& Error) {
        std::ifstream Input{};
        FAssetHeader Header{};
        Guid = Core::FGuid::Null();
        if (!ReadHeader(Path, Input, Header, Error)) {
            return false;
        }

        Type = Header.mType;
        Guid = Header.mGuid;
        return true;
    }

    /**
     * @brief 에셋 종류와 바이트 수를 담은 헤더 및 페이로드를 원자적으로 저장합니다.
     */
    bool Asset::FAssetFile::Save(const std::filesystem::path& Path, Asset::EAssetType Type, std::span<const Uint8> Payload, Core::FString& Error, const Core::FGuid& Guid) {
        Error.clear();

        const bool InvalidRedirector{Type == Asset::EAssetType::Redirector && (Payload.size() > MaximumRedirectorPayload || Guid.IsValid())};
        const bool InvalidType{!IsValidAssetType(Type)};
        if (Path.extension() != L".masset" || Payload.empty() || Payload.size() > MaximumPayload || InvalidType || InvalidRedirector) {
            Error = "Invalid asset path, type or payload";

            return false;
        }

        std::error_code Code{};
        const std::filesystem::path Target{std::filesystem::absolute(Path, Code)};

        if (Code) {
            Error = "Invalid asset path: " + Code.message();

            return false;
        }

        Asset::EAssetType ExistingType{Type};
        Core::FString ExistingError{};
        Core::FGuid ExistingGuid{Core::FGuid::Null()};

        if (GetIdentity(Target, ExistingType, ExistingGuid, ExistingError) && ExistingType != Type) {
            Error = "Cannot overwrite an asset with a different asset type";

            return false;
        }

        Core::FAtomicFileWriter Writer{};

        if (!Writer.Open(Target, Error)) {
            return false;
        }

        const Core::FGuid Identity{Guid.IsValid() ? Guid : ExistingGuid};
        FAssetHeader Header{CompressedAssetVersion, Type, Payload.size(), Identity, 0, 0};

        return WriteCompressedPayload(Writer.GetStream(), Header, Payload, Error) && Writer.Commit(Error);
    }

    Uint64 Asset::FAssetFile::GetMaximumPayloadSize() {
        return MaximumPayload;
    }

    /**
     * @brief 에셋 종류와 데이터 무결성을 검사하여 페이로드를 읽습니다.
     */
    bool Asset::FAssetFile::Load(const std::filesystem::path& Path, Asset::EAssetType Type, Core::TArray<Uint8>& Payload, Core::FString& Error) {
        Core::LoadingStatus::ReportFile("Loading", Path);

        Asset::EAssetType ActualType{Type};
        Core::FGuid Guid{Core::FGuid::Null()};

        return ReadPayload(Path, ActualType, Guid, Payload, Error, &Type);
    }

    bool Asset::FAssetFile::ReadPayload(const std::filesystem::path& Path, Asset::EAssetType& Type, Core::FGuid& Guid, Core::TArray<Uint8>& Payload, Core::FString& Error, const Asset::EAssetType* ExpectedType) {
        Asset::FAssetPayloadReader Reader{};
        if (!Reader.OpenAsset(Path, Type, Guid, Error)) {
            return false;
        }

        if (ExpectedType != nullptr && Type != *ExpectedType) {
            Error = "The asset type does not match the requested type";

            return false;
        }

        Core::TArray<Uint8> Candidate{};
        Candidate.resize(static_cast<std::size_t>(Reader.GetSize()));
        if (!Reader.Read(0, Candidate)) {
            Error = "Cannot read or decompress asset payload";

            return false;
        }

        Payload = std::move(Candidate);

        return true;
    }

    bool FAssetFile::Migrate(const std::filesystem::path& Path, Asset::EAssetType& Type, bool& Migrated, Core::FString& Error) {
        Migrated = false;

        std::error_code Code{};
        const auto SavedTime{std::filesystem::last_write_time(Path, Code)};
        if (Code) {
            Error = "Cannot read asset modification time: " + Code.message();
            return false;
        }

        std::ifstream Input{};
        FAssetHeader Header{};
        if (!ReadHeader(Path, Input, Header, Error)) {
            return false;
        }

        Type = Header.mType;
        if (Header.mVersion >= ThumbnailAssetVersion) {
            return true;
        }

        Migrated = RewriteAssetFile(Path, Input, Header, {}, SavedTime, Error);
        return Migrated;
    }

    bool FAssetFile::LoadThumbnail(const std::filesystem::path& Path, Asset::EAssetType Type, Core::TArray<Uint8>& Thumbnail) {
        std::ifstream Input{};
        FAssetHeader Header{};
        Core::FString Error{};

        if (!ReadHeader(Path, Input, Header, Error) || Header.mType != Type || Header.mThumbnailSize == 0) {
            return false;
        }

        Core::TArray<Uint8> Candidate{};
        Candidate.resize(Header.mThumbnailSize);
        Input.seekg(static_cast<std::streamoff>(Header.mStoredSize), std::ios::cur);
        Input.read(reinterpret_cast<char*>(Candidate.data()), static_cast<std::streamsize>(Header.mThumbnailSize));

        if (!Input) {
            return false;
        }

        Thumbnail = std::move(Candidate);
        return true;
    }

    bool FAssetFile::SaveThumbnail(const std::filesystem::path& Path, Asset::EAssetType Type, std::span<const Uint8> Thumbnail, std::filesystem::file_time_type SavedTime, Core::FString& Error) {
        if (Type == Asset::EAssetType::Redirector) {
            Error = "Cannot save a thumbnail for an asset redirector";
            return false;
        }

        if (Thumbnail.empty() || Thumbnail.size() > MaximumThumbnail) {
            Error = "Invalid asset thumbnail size";
            return false;
        }

        std::error_code Code{};
        if (std::filesystem::last_write_time(Path, Code) != SavedTime || Code) {
            Error = "Asset changed before saving its thumbnail";
            return false;
        }

        std::ifstream Input{};
        FAssetHeader Header{};

        if (!ReadHeader(Path, Input, Header, Error)) {
            return false;
        }

        if (Header.mType != Type) {
            Error = "The asset type does not match the thumbnail";
            return false;
        }

        return RewriteAssetFile(Path, Input, Header, Thumbnail, SavedTime, Error);
    }

}
