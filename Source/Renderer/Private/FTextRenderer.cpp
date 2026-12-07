/**
 * @file FTextRenderer.cpp
 * @brief 텍스트 배치, 정점 업로드와 거리 필드 렌더링을 구현합니다.
 * @ingroup Renderer
 */

#include "Core/Types.h"
#include "FTextRenderer.h"
#include "RendererStats.h"
#include "Engine/FDrawText.h"
#include "Engine/FSceneView.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Core/Base/ErrorHandler.h"

#include <algorithm>
#include <cmath>

namespace Renderer {

    /**
     * @brief 폰트 아틀라스, 텍스처, 샘플러와 상수 버퍼를 준비합니다.
     */
    bool Renderer::FTextRenderer::Initialize(ID3D11Device* Device, const std::filesystem::path& FontPath) {
        auto Texture{CoreUObject::NewObject<Asset::UTexture2D>()};
        std::filesystem::path ImagePath{FontPath};
        ImagePath.replace_extension(L".png");

        if (!mAtlas.Load(FontPath) || !Texture->LoadFromFile(ImagePath, false) || Texture->GetSizeX() != mAtlas.GetWidth() || Texture->GetSizeY() != mAtlas.GetHeight() || !Texture->CreateResources(Device)) {
            return false;
        }

        D3D11_SAMPLER_DESC Sampler{};
        Sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        Sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        Sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        Sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        Sampler.MaxLOD = D3D11_FLOAT32_MAX;

        Core::FString Error{};

        if (!mConstants.Create(Device, Error) || FAILED(Device->CreateSamplerState(&Sampler, mSampler.GetAddressOf()))) {
            return false;
        }

        mTexture = std::move(Texture);

        return true;
    }

    /**
     * @brief 컴파일한 바이트코드로 셰이더와 입력 레이아웃을 교체합니다.
     */
    bool Renderer::FTextRenderer::CreateShaders(ID3D11Device* Device, std::span<const Uint8> VertexCode, std::span<const Uint8> PixelCode) {
        Microsoft::WRL::ComPtr<ID3D11VertexShader> Vertex{};
        Microsoft::WRL::ComPtr<ID3D11PixelShader> Pixel{};
        Microsoft::WRL::ComPtr<ID3D11InputLayout> Layout{};
        const Core::TStaticArray<D3D11_INPUT_ELEMENT_DESC, 2> Elements{{{"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Renderer::FTextVertex, mPosition), D3D11_INPUT_PER_VERTEX_DATA, 0}, {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Renderer::FTextVertex, mUV), D3D11_INPUT_PER_VERTEX_DATA, 0}}};

        if (FAILED(Device->CreateVertexShader(VertexCode.data(), VertexCode.size(), nullptr, Vertex.GetAddressOf())) || FAILED(Device->CreatePixelShader(PixelCode.data(), PixelCode.size(), nullptr, Pixel.GetAddressOf())) || FAILED(Device->CreateInputLayout(Elements.data(), static_cast<UINT>(Elements.size()), VertexCode.data(), VertexCode.size(), Layout.GetAddressOf()))) {
            return false;
        }

        mVertexShader = std::move(Vertex);
        mPixelShader = std::move(Pixel);
        mLayout = std::move(Layout);

        return true;
    }

    /**
     * @brief 문자 정점을 공통 동적 버퍼에 업로드하고 텍스트를 그립니다.
     */
    bool Renderer::FTextRenderer::Draw(ID3D11DeviceContext* Context, const Engine::FDrawText& Text, const Engine::FSceneView& View) {
        if (Text.mText.empty() || Text.mText.size() > 65536 || !std::isfinite(Text.mSize) || Text.mSize <= 0.0f || !Text.mPosition.IsFinite() || !Text.mScale.IsFinite() || !Text.mColor.IsFinite() || Text.mColor.w <= 0.0f || View.mSize.x <= 0.0f || View.mSize.y <= 0.0f) {
            return false;
        }

        const FVector4 Clip{Text.mScreenSpace ? FVector4{2.0f * Text.mPosition.x / View.mSize.x - 1.0f, 1.0f - 2.0f * Text.mPosition.y / View.mSize.y, Text.mPosition.z, 1.0f} : FVector4{Text.mPosition, 1.0f} * View.mViewProjection};

        if (Clip.w <= 0.0001f) {
            return false;
        }

        FTextConstants Constants{};

        if (Text.mScreenSpace) {
            if (Clip.z < 0.0f || Clip.z > Clip.w) {
                return false;
            }

            Constants.mTransform(0, 0) = 2.0f * Text.mSize * Text.mScale.x * Clip.w / View.mSize.x;
            Constants.mTransform(1, 1) = 2.0f * Text.mSize * Text.mScale.y * Clip.w / View.mSize.y;
            Constants.mTransform(3, 0) = Clip.x;
            Constants.mTransform(3, 1) = Clip.y;
            Constants.mTransform(3, 2) = Clip.z;
            Constants.mTransform(3, 3) = Clip.w;
        } else {
            FMatrix World{};

            for (Index_t Column{}; Column < 3; ++Column) {
                World(0, Column) = View.mView(Column, 0) * Text.mSize * Text.mScale.x;
                World(1, Column) = View.mView(Column, 1) * Text.mSize * Text.mScale.y;
            }

            World(3, 0) = Text.mPosition.x;
            World(3, 1) = Text.mPosition.y;
            World(3, 2) = Text.mPosition.z;
            Constants.mTransform = World * View.mViewProjection;
        }

        Constants.mColor = Text.mColor;
        Constants.mParameters = {mAtlas.GetDistanceRange(), static_cast<float>(mAtlas.GetWidth()), static_cast<float>(mAtlas.GetHeight()), 0.0f};

		return SubmitText(Context, Text.mText, Constants);
    }

	// 씬 뷰 없이 뷰포트 크기만으로 화면 공간 텍스트를 렌더링
	bool Renderer::FTextRenderer::DrawScreenSpace(ID3D11DeviceContext* Context, const Engine::FDrawText& Text, const FVector2& ViewportSize) {
		if (Context == nullptr || Text.mText.empty() || Text.mText.size() > 65536 || !std::isfinite(Text.mSize) || Text.mSize <= 0.0f || !Text.mPosition.IsFinite() || !Text.mScale.IsFinite() || !Text.mColor.IsFinite() || Text.mColor.w <= 0.0f || ViewportSize.x <= 0.0f || ViewportSize.y <= 0.0f) {
			return false;
		}

		const FVector4 Clip{2.0f * Text.mPosition.x / ViewportSize.x - 1.0f, 1.0f - 2.0f * Text.mPosition.y / ViewportSize.y, Text.mPosition.z, 1.0f};

		if (Clip.w <= 0.0001f || Clip.z < 0.0f || Clip.z > Clip.w) {
			return false;
		}

		FTextConstants Constants{};
		Constants.mTransform(0, 0) = 2.0f * Text.mSize * Text.mScale.x * Clip.w / ViewportSize.x;
		Constants.mTransform(1, 1) = 2.0f * Text.mSize * Text.mScale.y * Clip.w / ViewportSize.y;
		Constants.mTransform(3, 0) = Clip.x;
		Constants.mTransform(3, 1) = Clip.y;
		Constants.mTransform(3, 2) = Clip.z;
		Constants.mTransform(3, 3) = Clip.w;
		Constants.mColor = Text.mColor;
		Constants.mParameters = {mAtlas.GetDistanceRange(), static_cast<float>(mAtlas.GetWidth()), static_cast<float>(mAtlas.GetHeight()), 0.0f};

		return SubmitText(Context, Text.mText, Constants);
	}

	// 캐시된 텍스트 정점을 업로드하고 파이프라인에 제출
	bool Renderer::FTextRenderer::SubmitText(ID3D11DeviceContext* Context, const Core::FString& Text, const FTextConstants& Constants) {
		if (Context == nullptr || mTexture == nullptr || mVertexShader == nullptr || mPixelShader == nullptr || mLayout == nullptr) {
			return false;
		}

		if (!mLayouts.contains(Text)) {
			if (mLayouts.size() >= 128) {
				mLayouts.clear();
			}

			mLayouts.emplace(Text, mAtlas.BuildVertices(Text));
		}

		const Core::TArray<Renderer::FTextVertex>& Vertices{mLayouts.at(Text)};

		if (Vertices.empty()) {
			return false;
		}

		const Uint32 Count{static_cast<Uint32>(Vertices.size())};
		Core::FString Error{};

		if (!mVertices.Upload(Context, Vertices, Error)) {
			Core::ErrorHandler::Report("Text", Error, Core::ErrorHandler::EErrorLevel::Error);

			return false;
		}

		mConstants.Update(Context, Constants);

		ID3D11ShaderResourceView* Atlas{mTexture->GetShaderResourceView()};
		ID3D11SamplerState* Sampler{mSampler.Get()};

		Context->IASetInputLayout(mLayout.Get());
		Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		mVertices.Bind(Context, 0);
		Context->VSSetShader(mVertexShader.Get(), nullptr, 0);
		Context->PSSetShader(mPixelShader.Get(), nullptr, 0);
		mConstants.Bind(Context, RenderCore::EShaderStage::Vertex | RenderCore::EShaderStage::Pixel, 0);
		Context->PSSetShaderResources(0, 1, &Atlas);
		Context->PSSetSamplers(0, 1, &Sampler);
		Context->Draw(Count, 0);
		Renderer::RendererStats::Triangles.Add(Count / 3);

		ID3D11ShaderResourceView* Empty{};

		Context->PSSetShaderResources(0, 1, &Empty);

		return true;
	}

    /**
     * @brief 아틀라스와 정점 및 상수 버퍼의 사용량을 반환합니다.
     */
    std::size_t Renderer::FTextRenderer::GetResourceBytes() const {
        return (mTexture != nullptr ? mTexture->GetResourceBytes() : 0) + mVertices.GetResourceBytes() + sizeof(FTextConstants);
    }

    /**
     * @brief 문자 평면에서 문자열이 차지하는 경계 사각형을 계산합니다.
     */
    bool Renderer::FTextRenderer::GetBounds(const Core::FString& Text, FVector2& Minimum, FVector2& Maximum) const {
        if (Text.size() > 65536) {
            return false;
        }

        const Core::TArray<Renderer::FTextVertex> Vertices{mAtlas.BuildVertices(Text)};

        if (Vertices.empty()) {
            return false;
        }

        Minimum = Vertices.front().mPosition;
        Maximum = Minimum;

        for (const Renderer::FTextVertex& Vertex : Vertices) {
            Minimum = {std::min(Minimum.x, Vertex.mPosition.x), std::min(Minimum.y, Vertex.mPosition.y)};
            Maximum = {std::max(Maximum.x, Vertex.mPosition.x), std::max(Maximum.y, Vertex.mPosition.y)};
        }

        return true;
    }

    Core::TArray<float> FTextRenderer::GetLineCaretOffsets(const Core::FString& Text, float& VisibleLeft) const {
        return mAtlas.GetLineCaretOffsets(Text, VisibleLeft);
    }

}
