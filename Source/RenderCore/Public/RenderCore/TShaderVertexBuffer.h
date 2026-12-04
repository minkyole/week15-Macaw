/**
 * @file TShaderVertexBuffer.h
 * @brief 입력 조립 단계와 컴퓨트 셰이더가 함께 쓰는 정점 버퍼를 정의합니다.
 * @ingroup RenderCore
 */

#pragma once

#include "Core/Types.h"
#include "RenderCore/TVertexBuffer.h"

#include <utility>

namespace RenderCore {

    /**
     * @brief 정점 버퍼로 그리면서 셰이더가 바이트 주소(raw) 뷰로 읽을 수 있는 버퍼입니다.
     * @details GPU 스킨 캐시가 바인드 포즈 정점을 컴퓨트 셰이더 입력으로 읽을 때 사용합니다. 원소 크기는 4바이트의 배수여야 합니다.
     * @tparam T 정점 하나의 타입입니다.
     * @tparam Update CPU 데이터를 기록하는 방식입니다.
     */
    template <typename T, RenderCore::EBufferUpdate Update = RenderCore::EBufferUpdate::Immutable>
    class TShaderVertexBuffer : public RenderCore::TVertexBuffer<T, Update> {
        static_assert(sizeof(T) % 4 == 0, "Raw buffer views address 4-byte words");

    public:
        /**
         * @brief 셰이더가 읽는 바이트 주소 뷰를 반환합니다.
         * @return 버퍼가 없으면 nullptr입니다.
         */
        ID3D11ShaderResourceView* GetShaderResourceView() const {
            return mShaderResourceView.Get();
        }

    protected:
        /**
         * @brief 정점 버퍼 플래그에 셰이더 리소스와 raw 뷰 허용을 더합니다.
         * @param[in] Description 크기와 사용 방식이 채워진 버퍼 설명입니다.
         */
        void FillDescription(D3D11_BUFFER_DESC& Description) const override {
            FBase::FillDescription(Description);

            Description.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
            Description.MiscFlags |= D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        }

        /**
         * @brief 버퍼 전체를 32비트 단어로 보는 raw 셰이더 리소스 뷰를 만듭니다.
         * @param[in] Device 뷰를 만들 장치입니다.
         * @param[in] Buffer 새로 만든 버퍼입니다.
         * @param[out] Error 실패 원인입니다.
         * @return 뷰를 만들었으면 true입니다.
         */
        bool CreateViews(ID3D11Device* Device, ID3D11Buffer* Buffer, Core::FString& Error) override {
            D3D11_BUFFER_DESC BufferDescription{};
            Buffer->GetDesc(&BufferDescription);

            D3D11_SHADER_RESOURCE_VIEW_DESC Description{};
            Description.Format = DXGI_FORMAT_R32_TYPELESS;
            Description.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
            Description.BufferEx.NumElements = BufferDescription.ByteWidth / 4;
            Description.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;

            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> View{};

            if (FAILED(Device->CreateShaderResourceView(Buffer, &Description, View.GetAddressOf()))) {
                Error = "Raw vertex buffer shader resource view creation failed";

                return false;
            }

            mShaderResourceView = std::move(View);

            return true;
        }

        /**
         * @brief 버퍼와 함께 셰이더 리소스 뷰를 해제합니다.
         */
        void ReleaseViews() override {
            FBase::ReleaseViews();
            mShaderResourceView.Reset();
        }

    private:
        using FBase = RenderCore::TVertexBuffer<T, Update>;

        /**
         * @brief 버퍼를 32비트 단어 배열로 보는 raw 뷰입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mShaderResourceView{};
    };

    /**
     * @brief 컴퓨트 셰이더가 raw 뷰로 쓰고 입력 조립 단계가 정점 버퍼로 읽는 버퍼입니다.
     * @details GPU 스킨 캐시의 출력이며, 디스패치 뒤 UAV 연결을 풀어야 같은 버퍼를 정점 입력으로 연결할 수 있습니다.
     * @tparam T 정점 하나의 타입입니다.
     */
    template <typename T>
    class TRWVertexBuffer : public RenderCore::TVertexBuffer<T, RenderCore::EBufferUpdate::Default> {
        static_assert(sizeof(T) % 4 == 0, "Raw buffer views address 4-byte words");

    public:
        /**
         * @brief 컴퓨트 셰이더가 쓰는 raw 순서 없는 접근 뷰를 반환합니다.
         * @return 버퍼가 없으면 nullptr입니다.
         */
        ID3D11UnorderedAccessView* GetUnorderedAccessView() const {
            return mUnorderedAccessView.Get();
        }

    protected:
        /**
         * @brief 정점 버퍼 플래그에 순서 없는 접근과 raw 뷰 허용을 더합니다.
         * @param[in] Description 크기와 사용 방식이 채워진 버퍼 설명입니다.
         */
        void FillDescription(D3D11_BUFFER_DESC& Description) const override {
            FBase::FillDescription(Description);

            Description.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
            Description.MiscFlags |= D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        }

        /**
         * @brief 정점 수가 메시마다 고정이므로 필요한 만큼만 할당합니다.
         * @param[in] Count 필요한 원소 수입니다.
         * @return Count입니다.
         */
        Uint64 GetGrowthCapacity(Uint64 Count) const override {
            return Count;
        }

        /**
         * @brief 버퍼 전체를 32비트 단어로 보는 raw 순서 없는 접근 뷰를 만듭니다.
         * @param[in] Device 뷰를 만들 장치입니다.
         * @param[in] Buffer 새로 만든 버퍼입니다.
         * @param[out] Error 실패 원인입니다.
         * @return 뷰를 만들었으면 true입니다.
         */
        bool CreateViews(ID3D11Device* Device, ID3D11Buffer* Buffer, Core::FString& Error) override {
            D3D11_BUFFER_DESC BufferDescription{};
            Buffer->GetDesc(&BufferDescription);

            D3D11_UNORDERED_ACCESS_VIEW_DESC Description{};
            Description.Format = DXGI_FORMAT_R32_TYPELESS;
            Description.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
            Description.Buffer.NumElements = BufferDescription.ByteWidth / 4;
            Description.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;

            Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> View{};

            if (FAILED(Device->CreateUnorderedAccessView(Buffer, &Description, View.GetAddressOf()))) {
                Error = "Raw vertex buffer unordered access view creation failed";

                return false;
            }

            mUnorderedAccessView = std::move(View);

            return true;
        }

        /**
         * @brief 버퍼와 함께 순서 없는 접근 뷰를 해제합니다.
         */
        void ReleaseViews() override {
            FBase::ReleaseViews();
            mUnorderedAccessView.Reset();
        }

    private:
        using FBase = RenderCore::TVertexBuffer<T, RenderCore::EBufferUpdate::Default>;

        /**
         * @brief 버퍼를 32비트 단어 배열로 쓰는 raw 뷰입니다.
         */
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> mUnorderedAccessView{};
    };

}
