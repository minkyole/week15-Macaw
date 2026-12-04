/**
 * @file
 * @brief 정점 팩토리별 셰이더 선택과 GPU 자원 연결 인터페이스를 선언합니다.
 * @ingroup Renderer
 */

#pragma once

#include "Core/Types.h"
#include "Engine/EVertexFactoryType.h"

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace Engine {
    struct FPrimitiveSceneProxy;
}

namespace Renderer {
    struct FScenePrimitive;

    /** @brief 정점 셰이더 선택, 인스턴싱 모드와 프리미티브별 GPU 자원 바인딩을 정의합니다. */
    class FVertexFactory {
    public:
        /**
         * @brief 표면과 깊이 단계에서 사용할 셰이더 경로와 정점 입력 특성을 지정합니다.
         * @param[in] SurfaceShader 표면 패스 정점 셰이더 경로입니다.
         * @param[in] DepthShader 깊이 패스 정점 셰이더 경로입니다.
         * @param[in] Instanced 인스턴스별 정점 입력을 사용하면 true입니다.
         * @param[in] Skinned 본과 가중치를 적용하는 정점 처리를 사용하면 true입니다.
         */
        FVertexFactory(const char* SurfaceShader, const char* DepthShader, bool Instanced, bool Skinned);
        /** @brief 파생 정점 팩토리 객체를 소멸시킵니다. */
        virtual ~FVertexFactory();

    public:
        /**
         * @brief 지오메트리 유형에 맞는 공유 정점 팩토리를 조회합니다.
         * @param[in] Type 프리미티브가 선택한 정점 팩토리 유형입니다.
         * @return 정적 수명을 갖는 공용 팩토리 참조입니다.
         */
        static const Renderer::FVertexFactory& Get(Engine::EVertexFactoryType Type);

        /**
         * @brief 표면 패스에서 컴파일할 정점 셰이더를 조회합니다.
         * @return 표면 정점 셰이더 경로입니다.
         */
        const char* GetSurfaceShader() const;
        /**
         * @brief 깊이 패스에서 컴파일할 정점 셰이더를 조회합니다.
         * @return 깊이 정점 셰이더 경로입니다.
         */
        const char* GetDepthShader() const;
        /**
         * @brief 이 정점 팩토리가 인스턴스 정점 입력을 사용하는지 확인합니다.
         * @return 인스턴싱 경로를 사용하면 true입니다.
         */
        bool IsInstanced() const;
        /**
         * @brief 이 정점 팩토리가 본 변환이 있는 입력을 사용하는지 확인합니다.
         * @return 스키닝 경로를 사용하면 true입니다.
         */
        bool IsSkinned() const;

        /**
         * @brief 씬 프록시에 필요한 정점 단계의 추가 GPU 자원을 준비합니다.
         * @param[in] Device 자원을 생성할 DX11 디바이스입니다.
         * @param[in] Proxy 이 팩토리 유형의 프리미티브 씬 프록시입니다.
         * @return 추가 자원이 준비되었거나 필요하지 않으면 true입니다.
         */
        virtual bool CreateResources(ID3D11Device* Device, const Engine::FPrimitiveSceneProxy& Proxy) const;
        /**
         * @brief 개별 그리기에 앞서 정점 팩토리 전용 리소스를 바인딩합니다.
         * @param[in] Context 바인딩을 수행할 DX11 컨텍스트입니다.
         * @param[in] Primitive 그릴 프리미티브와 그 GPU 상태입니다.
         * @param[in] ClothAssetIndex 바인딩할 천 섹션의 에셋 인덱스입니다. 천이 없으면 InvalidIndex입니다.
         * @return 그리기에 필요한 자원이 바인딩되었거나 별도 바인딩이 필요하지 않으면 true입니다.
         */
        virtual bool BindResources(ID3D11DeviceContext* Context, const Renderer::FScenePrimitive& Primitive, Index_t ClothAssetIndex) const;
        /**
         * @brief 정점 팩토리가 바인딩한 추가 리소스 슬롯을 비웁니다.
         * @param[in] Context 바인딩을 해제할 DX11 컨텍스트입니다.
         */
        virtual void UnbindResources(ID3D11DeviceContext* Context) const;

        /**
         * @brief BindResources가 메시의 위치·법선 입력 슬롯을 다른 버퍼로 덮어쓰는지 반환합니다.
         * @return 덮어쓰면 true이며, 드로 루프는 다음 명령에서 메시를 다시 연결해야 합니다.
         */
        virtual bool ReplacesMeshStreams() const;

    private:
        const char* mSurfaceShader{}; ///< 표면 패스가 사용하는 정점 셰이더 경로입니다.
        const char* mDepthShader{}; ///< 깊이 패스가 사용하는 정점 셰이더 경로입니다.
        bool mInstanced{}; ///< 인스턴싱 입력 레이아웃과 드로우 경로의 사용 여부입니다.
        bool mSkinned{}; ///< 가중치와 본 팔레트를 사용하는 스키닝 경로 여부입니다.
    };
}
