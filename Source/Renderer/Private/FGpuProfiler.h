/**
 * @file FGpuProfiler.h
 * @brief 타임스탬프 쿼리로 구간별 GPU 실행 시간을 재고 몇 프레임 뒤에 통계로 기록합니다.
 * @ingroup Renderer
 */

#pragma once

#include "Core/Types.h"
#include "Core/Stats.h"

#include <d3d11.h>
#include <wrl/client.h>

namespace Renderer {

    /**
     * @brief 프레임마다 GPU 구간 시간을 타임스탬프 쿼리로 기록하고, GPU가 끝낸 이전 프레임의 결과를 "gpu" 통계로 옮깁니다.
     *
     * GPU는 CPU보다 1~3프레임 늦게 실행하므로 결과를 같은 프레임에 기다려 읽으면 CPU가 GPU를 붙잡게 됩니다.
     * 그래서 FrameSlots개의 쿼리 묶음을 돌려 쓰고, EndFrame에서 대기 없이(DONOTFLUSH) 끝난 묶음만 읽습니다.
     * 읽은 값은 Gauge 통계에 Set하므로 화면의 값은 항상 "가장 최근에 GPU가 끝낸 프레임"의 시간입니다.
     */
    class FGpuProfiler {
    public:
        /**
         * @brief 동시에 기록 중이거나 결과를 기다리는 프레임 수입니다.
         */
        static constexpr Uint32 FrameSlots{5};

        /**
         * @brief 한 프레임에서 열 수 있는 구간 수의 상한이며, 넘는 구간은 기록하지 않습니다.
         */
        static constexpr Uint32 MaxScopes{96};

    public:
        /**
         * @brief 모든 프레임 슬롯의 쿼리 객체를 만듭니다.
         * @return 하나라도 만들지 못하면 false이며, 이때 프로파일러는 아무것도 기록하지 않습니다.
         */
        bool Initialize(ID3D11Device* Device);

        /**
         * @brief 쿼리 객체를 해제합니다.
         */
        void Shutdown();

        /**
         * @brief 새 프레임의 기록을 시작합니다. 이 슬롯의 이전 결과가 아직 GPU에 남아 있으면 이 프레임은 기록하지 않습니다.
         */
        void BeginFrame(ID3D11DeviceContext* Context);

        /**
         * @brief 현재 프레임의 기록을 닫고, GPU가 끝낸 이전 프레임들의 결과를 통계에 기록합니다.
         */
        void EndFrame(ID3D11DeviceContext* Context);

        /**
         * @brief 구간 시작 타임스탬프를 기록합니다.
         * @param[in] Stat 결과를 기록할 통계이며 "gpu" 그룹의 Gauge·밀리초 통계여야 합니다. 같은 프레임에 여러 번 열면 합산합니다.
         * @return EndScope에 넘길 구간 번호이며, 기록하지 않는 프레임이거나 상한을 넘으면 InvalidIndex입니다.
         */
        Index_t BeginScope(ID3D11DeviceContext* Context, Core::FStat& Stat);

        /**
         * @brief 구간 끝 타임스탬프를 기록합니다. InvalidIndex는 무시합니다.
         */
        void EndScope(ID3D11DeviceContext* Context, Index_t Scope);

    private:
        struct FScope {
            Core::FStat* mStat{};
            bool mEnded{};
        };

        struct FFrame {
            Microsoft::WRL::ComPtr<ID3D11Query> mDisjoint{};
            Microsoft::WRL::ComPtr<ID3D11Query> mFrameBegin{};
            Microsoft::WRL::ComPtr<ID3D11Query> mFrameEnd{};
            Core::TStaticArray<Microsoft::WRL::ComPtr<ID3D11Query>, MaxScopes> mBegins{};
            Core::TStaticArray<Microsoft::WRL::ComPtr<ID3D11Query>, MaxScopes> mEnds{};
            Core::TStaticArray<FScope, MaxScopes> mScopes{};
            Uint32 mScopeCount{};
            Uint64 mFrameNumber{};
            bool mPending{};
        };

        /**
         * @brief 결과가 준비된 슬롯을 읽어 통계에 기록합니다.
         * @return 아직 준비되지 않았으면 false이며 슬롯은 대기 상태로 남습니다.
         */
        bool Collect(ID3D11DeviceContext* Context, FFrame& Frame);

    private:
        Core::TStaticArray<FFrame, FrameSlots> mFrames{};

        /**
         * @brief 한 번이라도 결과를 받은 통계이며, 다음 결과에 없으면 0으로 내립니다(예: 데칼이 사라진 프레임).
         */
        Core::TArray<Core::FStat*> mKnownStats{};

        FFrame* mCurrent{};
        Uint64 mFrameNumber{};
        bool mInitialized{};
    };

    /**
     * @brief 생성자에서 GPU 구간을 열고 소멸자에서 닫습니다. 프로파일러가 없으면 아무것도 하지 않습니다.
     */
    class FGpuScope {
    public:
        FGpuScope(FGpuProfiler* Profiler, ID3D11DeviceContext* Context, Core::FStat& Stat);

        ~FGpuScope();

        FGpuScope(const FGpuScope&) = delete;
        FGpuScope& operator=(const FGpuScope&) = delete;

    private:
        FGpuProfiler* mProfiler{};
        ID3D11DeviceContext* mContext{};
        Index_t mScope{InvalidIndex};
    };

}
