/**
 * @file FTextureAssetData.cpp
 * @brief 텍스처 에셋의 바이너리 직렬화와 이미지 복원을 구현합니다.
 * @ingroup Asset
 */

#include "FTextureAssetData.h"
#include "Asset/FAssetFile.h"
#include "Asset/UTexture2D.h"
#include "Core/FilePath.h"
#include "Serialization/MemoryArchive.h"

#include <DirectXTex.h>
#include <algorithm>
#include <bit>
#include <cstring>
#include <fstream>
#include <utility>

namespace Asset {

    Uint32 FTextureMipSource::GetValidFirstMip(Uint32 Mip) const {
        Mip = std::min(Mip, mTailMip);

        while (Mip > 0 && !mRanges[Mip].mCanStart) {
            --Mip;
        }

        return Mip;
    }

    Uint64 FTextureMipSource::GetBytes(Uint32 FirstMip, Uint32 EndMip) const {
        if (FirstMip >= EndMip || EndMip > mRanges.size()) {
            return 0;
        }

        const auto& Last{mRanges[EndMip - 1]};

        return Last.mOffset + Last.mSize - mRanges[FirstMip].mOffset;
    }

    bool FTextureMipSource::IsCurrent() const {
        std::error_code Code{};
        const auto WriteTime{std::filesystem::last_write_time(mPath, Code)};

        return !Code && WriteTime == mWriteTime;
    }

    bool FTextureMipSource::ReadMips(Uint32 FirstMip, Uint32 EndMip, Core::TArray<Core::TArray<Uint8>>& Levels) const {
        if (FirstMip >= EndMip || EndMip > mRanges.size() || !IsCurrent()) {
            return false;
        }

        std::ifstream Input{mPath, std::ios::binary};
        Input.seekg(static_cast<std::streamoff>(mRanges[FirstMip].mOffset));
        Levels.resize(EndMip - FirstMip);

        for (Uint32 Mip{FirstMip}; Mip < EndMip; ++Mip) {
            auto& Level{Levels[Mip - FirstMip]};
            Level.resize(mRanges[Mip].mSize);

            if (!Input.read(reinterpret_cast<char*>(Level.data()), static_cast<std::streamsize>(Level.size()))) {
                return false;
            }
        }

        return IsCurrent();
    }

    bool FTextureMipSource::ReadDDS(Core::TArray<Uint8>& Bytes) const {
        if (!IsCurrent()) {
            return false;
        }

        std::ifstream Input{mPath, std::ios::binary};
        Input.seekg(static_cast<std::streamoff>(mDDSOffset));
        Core::TArray<Uint8> Data{};
        Data.resize(mDDSSize);

        if (!Input.read(reinterpret_cast<char*>(Data.data()), static_cast<std::streamsize>(Data.size())) || !IsCurrent()) {
            return false;
        }

        Bytes = std::move(Data);

        return true;
    }

    bool FTextureAssetData::PrepareStream(const std::filesystem::path& Path, std::filesystem::file_time_type WriteTime, bool Linear, Asset::FTextureAssetData::FPreparedTexture& Prepared, Core::FGuid& Guid) {
        constexpr Uint32 InitialSize{128};
        constexpr Uint64 DDSHeaderSize{128};
        constexpr Uint64 DX10HeaderSize{148};
        constexpr Uint64 TexturePrefixSize{sizeof(Uint32) * 4 + sizeof(Uint8) * 2};
        constexpr Uint64 MaxEditorData{1024 * 1024};
        auto Source{std::make_shared<Asset::FTextureMipSource>()};
        Source->mPath = Path;
        Source->mWriteTime = WriteTime;
        std::ifstream Input{};
        Asset::FTextureAssetData Data{};
        Core::FGuid Identity{Core::FGuid::Null()};
        const auto Extension{Core::FilePath::ToLowerExtension(Path)};

        if (Extension == L".masset") {
            Asset::EAssetType Type{};
            Uint64 Size{};
            Core::FString Error{};

            if (!Asset::FAssetFile::OpenPayload(Path, Input, Type, Identity, Size, Error) || Type != Asset::EAssetType::Texture || Size < TexturePrefixSize + DDSHeaderSize) {
                return false;
            }

            Core::TStaticArray<Uint8, TexturePrefixSize> Prefix{};

            if (!Input.read(reinterpret_cast<char*>(Prefix.data()), Prefix.size())) {
                return false;
            }

            Serialization::FMemoryArchive Archive{std::span<const Uint8>{Prefix}};
            Archive.Serialize("Width", Data.mWidth);
            Archive.Serialize("Height", Data.mHeight);
            Archive.Serialize("Format", Data.mFormat);
            Archive.Serialize("SRGB", Data.mSRGB);
            Archive.Serialize("DDS", Data.mDDS);
            Archive.Serialize("ImageData", Source->mDDSSize);

            if (Archive.HasError() || !Data.mDDS || Source->mDDSSize < DDSHeaderSize || Source->mDDSSize > Size - TexturePrefixSize) {
                return false;
            }

            Source->mDDSOffset = static_cast<Uint64>(Input.tellg());
            const Uint64 FooterSize{Size - TexturePrefixSize - Source->mDDSSize};

            if (FooterSize != 0) {
                if (FooterSize > MaxEditorData) {
                    return false;
                }

                Core::TArray<Uint8> Footer{};
                Footer.resize(static_cast<std::size_t>(FooterSize));
                Input.seekg(static_cast<std::streamoff>(Source->mDDSOffset + Source->mDDSSize));

                if (!Input.read(reinterpret_cast<char*>(Footer.data()), static_cast<std::streamsize>(Footer.size()))) {
                    return false;
                }

                Serialization::FMemoryArchive FooterArchive{std::as_const(Footer)};
                FooterArchive.Serialize("EditorLayerData", Data.mEditorLayerData);

                if (FooterArchive.GetRemainingBytes() != 0) {
                    FooterArchive.Serialize("AddressU", Data.mAddressU);
                    FooterArchive.Serialize("AddressV", Data.mAddressV);
                }

                if (FooterArchive.HasError() || FooterArchive.GetRemainingBytes() != 0 || Data.mAddressU > static_cast<Uint32>(Asset::ETextureAddressMode::Mirror) || Data.mAddressV > static_cast<Uint32>(Asset::ETextureAddressMode::Mirror)) {
                    return false;
                }
            }
        } else if (Extension == L".dds") {
            std::error_code Code{};
            const auto Size{std::filesystem::file_size(Path, Code)};

            if (Code || Size < DDSHeaderSize || Size > Asset::FAssetFile::GetMaximumPayloadSize()) {
                return false;
            }

            Input.open(Path, std::ios::binary);
            Source->mDDSSize = static_cast<Uint32>(Size);
            Data.mSRGB = true;
        } else {
            return false;
        }

        Core::TStaticArray<Uint8, DX10HeaderSize> Header{};
        const auto HeaderReadSize{std::min<Uint64>(Header.size(), Source->mDDSSize)};
        Input.seekg(static_cast<std::streamoff>(Source->mDDSOffset));

        if (!Input.read(reinterpret_cast<char*>(Header.data()), static_cast<std::streamsize>(HeaderReadSize))) {
            return false;
        }

        DirectX::TexMetadata Metadata{};

        if (FAILED(DirectX::GetMetadataFromDDSMemory(Header.data(), static_cast<std::size_t>(HeaderReadSize), DirectX::DDS_FLAGS_NONE, Metadata)) || Metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || Metadata.arraySize != 1 || Metadata.depth != 1 || Metadata.IsCubemap() || Metadata.width > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION || Metadata.height > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION || Metadata.mipLevels <= 1 || Metadata.mipLevels > std::bit_width(std::max(Metadata.width, Metadata.height))) {
            return false;
        }

        const Uint32 Width{static_cast<Uint32>(Metadata.width)};
        const Uint32 Height{static_cast<Uint32>(Metadata.height)};
        const DXGI_FORMAT NativeFormat{DirectX::MakeLinear(Metadata.format)};
        const Core::TStaticArray Formats{Asset::ETextureFormat::RGBA8, Asset::ETextureFormat::BGRA8, Asset::ETextureFormat::RGBA16Float, Asset::ETextureFormat::RGBA32Float, Asset::ETextureFormat::R32Float, Asset::ETextureFormat::BC7};
        const auto Match{std::ranges::find_if(Formats, [NativeFormat](Asset::ETextureFormat Format) {
            return Asset::UTexture2D::GetResourceFormat(Format, false) == NativeFormat;
        })};

        if (Match == Formats.end() || !Asset::UTexture2D::IsValidSize(Width, Height) || std::max(Width, Height) <= InitialSize || (Data.mDDS && (Data.mWidth != Width || Data.mHeight != Height || Data.mFormat != static_cast<Uint32>(*Match)))) {
            return false;
        }

        const bool SRGB{Data.mSRGB && !Linear && DirectX::MakeSRGB(NativeFormat) != NativeFormat};
        const bool Compressed{*Match == Asset::ETextureFormat::BC7};
        const Uint64 HeaderSize{std::memcmp(Header.data() + 84, "DX10", 4) == 0 ? DX10HeaderSize : DDSHeaderSize};
        Uint64 Offset{Source->mDDSOffset + HeaderSize};
        const auto MipCount{static_cast<Uint32>(Metadata.mipLevels)};
        Source->mRanges.reserve(MipCount);

        for (Uint32 Mip{}; Mip < MipCount; ++Mip) {
            const Uint32 MipWidth{std::max(Width >> Mip, 1u)};
            const Uint32 MipHeight{std::max(Height >> Mip, 1u)};
            const bool CanStart{!Compressed || (MipWidth % 4 == 0 && MipHeight % 4 == 0)};
            std::size_t RowPitch{};
            std::size_t SlicePitch{};

            if (FAILED(DirectX::ComputePitch(Metadata.format, MipWidth, MipHeight, RowPitch, SlicePitch)) || SlicePitch > Source->mDDSSize) {
                return false;
            }

            Source->mRanges.push_back({Offset, static_cast<Uint32>(RowPitch), static_cast<Uint32>(SlicePitch), CanStart});
            Offset += SlicePitch;

            if (CanStart && std::max(Width >> Source->mTailMip, Height >> Source->mTailMip) > InitialSize) {
                Source->mTailMip = Mip;
            }
        }

        if (!Source->mRanges.front().mCanStart || Source->mTailMip == 0 || Offset != Source->mDDSOffset + Source->mDDSSize) {
            return false;
        }

        Core::TArray<Core::TArray<Uint8>> Tail{};

        if (!Source->ReadMips(Source->mTailMip, MipCount, Tail)) {
            return false;
        }

        auto Streaming{std::make_unique<Asset::FTextureMipStreaming>()};
        Streaming->mSource = Source;
        Streaming->mResidentMip = Source->mTailMip;
        Streaming->mWantedMip = Source->mTailMip;
        Streaming->mLevels.resize(MipCount);
        std::move(Tail.begin(), Tail.end(), Streaming->mLevels.begin() + Source->mTailMip);

        Prepared.mImage.mSizeX = Width;
        Prepared.mImage.mSizeY = Height;
        Prepared.mImage.mMipLevels = MipCount;
        Prepared.mImage.mFormat = *Match;
        Prepared.mImage.mSRGB = SRGB;
        Prepared.mEditorLayerData = std::move(Data.mEditorLayerData);
        Prepared.mAddressU = static_cast<Asset::ETextureAddressMode>(Data.mAddressU);
        Prepared.mAddressV = static_cast<Asset::ETextureAddressMode>(Data.mAddressV);
        Prepared.mStreaming = std::move(Streaming);
        Guid = Identity;

        return true;
    }

    /**
     * @brief 텍스처의 저장 가능한 이미지와 메타데이터를 복사합니다.
     */
    Asset::FTextureAssetData::FTextureAssetData(const Asset::UTexture2D& Texture)
		: mWidth{Texture.GetSizeX()},
		  mHeight{Texture.GetSizeY()},
		  mFormat{static_cast<Uint32>(Texture.GetFormat())},
		  mSRGB{Texture.IsSRGB()},
		  mDDS{!Texture.GetDDSData().empty()},
		  mEditorLayerData{Texture.GetEditorLayerData()},
		  mAddressU{static_cast<Uint32>(Texture.GetAddressU())},
		  mAddressV{static_cast<Uint32>(Texture.GetAddressV())} {
        const auto& Data{mDDS ? Texture.GetDDSData() : Texture.GetPixels()};

        if (!Data.empty()) {
            mImageData.assign(reinterpret_cast<const char*>(Data.data()), Data.size());
        }
    }

    /**
     * @brief 크기, 포맷, 색 공간, DDS 여부와 이미지 바이트를 같은 순서로 직렬화합니다.
     */
    void Asset::FTextureAssetData::Serialize(Serialization::FMemoryArchive& Archive) {
        Archive.Serialize("Width", mWidth);
        Archive.Serialize("Height", mHeight);
        Archive.Serialize("Format", mFormat);
        Archive.Serialize("SRGB", mSRGB);
        Archive.Serialize("DDS", mDDS);
        Archive.Serialize("ImageData", mImageData);
        const bool HasAddressModes{mAddressU != 0 || mAddressV != 0};
        if (Archive.IsLoading() ? Archive.GetRemainingBytes() != 0 : !mEditorLayerData.empty() || HasAddressModes) {
            Archive.Serialize("EditorLayerData", mEditorLayerData);
        }

        if (Archive.IsLoading() ? Archive.GetRemainingBytes() != 0 : HasAddressModes) {
            Archive.Serialize("AddressU", mAddressU);
            Archive.Serialize("AddressV", mAddressV);
        }
    }

    /**
     * @brief 포맷과 이미지 메타데이터를 검증하여 텍스처에 적용합니다.
     */
    bool Asset::FTextureAssetData::ApplyTo(Asset::UTexture2D& Texture, Core::FString& Error) const {
        Error.clear();

        if (mFormat >= static_cast<Uint32>(Asset::ETextureFormat::D24S8) && !(mFormat == static_cast<Uint32>(Asset::ETextureFormat::BC7) && mDDS)) {
            Error = "Invalid texture asset data";

            return false;
        }

        Core::TArray<Uint8> Bytes{mImageData.begin(), mImageData.end()};
        const bool Loaded{mDDS ? Texture.SetDDSData(Bytes, mSRGB) : Texture.SetPixels(mWidth, mHeight, static_cast<Asset::ETextureFormat>(mFormat), std::move(Bytes)) && Texture.SetSRGB(mSRGB)};

        if (!Loaded || Texture.GetSizeX() != mWidth || Texture.GetSizeY() != mHeight || Texture.GetFormat() != static_cast<Asset::ETextureFormat>(mFormat) || !Texture.SetAddressModes(static_cast<Asset::ETextureAddressMode>(mAddressU), static_cast<Asset::ETextureAddressMode>(mAddressV))) {
            Error = "Invalid texture image data";

            return false;
        }

        Texture.SetEditorLayerData(mEditorLayerData);
        return true;
    }

    bool Asset::FTextureAssetData::Prepare(Asset::FTextureAssetData::FPreparedTexture& Prepared, bool Linear, Core::FString& Error) {
        if (mFormat >= static_cast<Uint32>(Asset::ETextureFormat::D24S8) && !(mFormat == static_cast<Uint32>(Asset::ETextureFormat::BC7) && mDDS)) {
            Error = "Invalid texture asset data";

            return false;
        }

        const auto Format{static_cast<Asset::ETextureFormat>(mFormat)};
        const bool SRGB{mSRGB && !Linear};
        const auto Bytes{std::span<const Uint8>{reinterpret_cast<const Uint8*>(mImageData.data()), mImageData.size()}};
        auto& Image{Prepared.mImage};

        if (mDDS) {
            if (!Asset::UTexture2D::DecodeImageData(Bytes, L"Image.dds", SRGB, Asset::ETextureUsage::ShaderResource, Image) || Image.mSizeX != mWidth || Image.mSizeY != mHeight || Image.mFormat != Format) {
                Error = "Invalid texture image data";

                return false;
            }
        } else {
            const Uint32 BytesPerPixel{Asset::UTexture2D::GetBytesPerPixel(Format)};
            const Uint64 Size{static_cast<Uint64>(mWidth) * mHeight * BytesPerPixel};

            if (!Asset::UTexture2D::IsValidSize(mWidth, mHeight) || !Asset::UTexture2D::ValidateUsage(Format, Asset::ETextureUsage::ShaderResource, SRGB) || Size != Bytes.size()) {
                Error = "Invalid texture pixel data";

                return false;
            }

            Image.mSizeX = mWidth;
            Image.mSizeY = mHeight;
            Image.mFormat = Format;
            Image.mSRGB = SRGB;
            Image.mPixels.assign(Bytes.begin(), Bytes.end());
        }

        if (mAddressU > static_cast<Uint32>(Asset::ETextureAddressMode::Mirror) || mAddressV > static_cast<Uint32>(Asset::ETextureAddressMode::Mirror)) {
            Error = "Invalid texture address mode";

            return false;
        }

        Prepared.mAddressU = static_cast<Asset::ETextureAddressMode>(mAddressU);
        Prepared.mAddressV = static_cast<Asset::ETextureAddressMode>(mAddressV);
        Prepared.mEditorLayerData = std::move(mEditorLayerData);

        return true;
    }

    bool Asset::FTextureAssetData::PrepareImage(std::span<const Uint8> Bytes, const std::filesystem::path& Path, bool Linear, Asset::FTextureAssetData::FPreparedTexture& Prepared, Core::FString& Error) {
        if (!Asset::UTexture2D::DecodeImageData(Bytes, Path, !Linear, Asset::ETextureUsage::ShaderResource, Prepared.mImage)) {
            Error = "Cannot load the material texture";

            return false;
        }

        return true;
    }

    void Asset::FTextureAssetData::ApplyPrepared(Asset::UTexture2D& Texture, Asset::FTextureAssetData::FPreparedTexture Prepared) {
        Texture.ApplyImageData(std::move(Prepared.mImage));
        Texture.mMipStreaming = std::move(Prepared.mStreaming);
        Texture.SetAddressModes(Prepared.mAddressU, Prepared.mAddressV);
        Texture.SetEditorLayerData(std::move(Prepared.mEditorLayerData));
    }

}
