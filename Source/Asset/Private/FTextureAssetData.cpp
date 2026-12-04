/**
 * @file FTextureAssetData.cpp
 * @brief 텍스처 에셋의 바이너리 직렬화와 이미지 복원을 구현합니다.
 * @ingroup Asset
 */

#include "FTextureAssetData.h"
#include "Asset/UTexture2D.h"
#include "Serialization/MemoryArchive.h"

#include <utility>

namespace Asset {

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
        Texture.SetAddressModes(Prepared.mAddressU, Prepared.mAddressV);
        Texture.SetEditorLayerData(std::move(Prepared.mEditorLayerData));
    }

}
