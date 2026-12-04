/**
 * @file FGpuProfiler.cpp
 * @brief 타임스탬프 쿼리로 구간별 GPU 실행 시간을 재고 몇 프레임 뒤에 통계로 기록합니다.
 * @ingroup Renderer
 */

#include "Core/Types.h"
#include "FGpuProfiler.h"

#include <algorithm>
#include <utility>

namespace Renderer {

    namespace {

        Core::FStat& GetFrameStat() {
            static Core::FStat Stat{"gpu", "Frame total", Core::EStatUnit::Milliseconds, Core::EStatMode::Gauge};

            return Stat;
        }

        Core::FStat& GetLatencyStat() {
            static Core::FStat Stat{"gpu", "Result latency (frames)", Core::EStatUnit::Count, Core::EStatMode::Gauge};

            return Stat;
        }

        Core::FStat& GetUnmeasuredStat() {
            static Core::FStat Stat{"gpu", "Unmeasured frames", Core::EStatUnit::Count};

            return Stat;
        }

        bool CreateQuery(ID3D11Device* Device, D3D11_QUERY Type, Microsoft::WRL::ComPtr<ID3D11Query>& Query) {
            const D3D11_QUERY_DESC Description{Type, 0};

            return SUCCEEDED(Device->CreateQuery(&Description, Query.ReleaseAndGetAddressOf()));
        }

        /**
         * @brief 결과가 준비된 쿼리만 대기 없이 읽습니다. 명령 버퍼를 강제로 비우지 않으므로 CPU가 멈추지 않습니다.
         */
        template <typename T>
        bool ReadQuery(ID3D11DeviceContext* Context, ID3D11Query* Query, T& Value) {
            return Context->GetData(Query, &Value, sizeof(T), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
        }

    }

    bool FGpuProfiler::Initialize(ID3D11Device* Device) {
        Shutdown();

        if (Device == nullptr) {
            return false;
        }

        for (FFrame& Frame : mFrames) {
            if (!CreateQuery(Device, D3D11_QUERY_TIMESTAMP_DISJOINT, Frame.mDisjoint) || !CreateQuery(Device, D3D11_QUERY_TIMESTAMP, Frame.mFrameBegin) || !CreateQuery(Device, D3D11_QUERY_TIMESTAMP, Frame.mFrameEnd)) {
                Shutdown();

                return false;
            }

            for (Index_t Index{}; Index < MaxScopes; ++Index) {
                if (!CreateQuery(Device, D3D11_QUERY_TIMESTAMP, Frame.mBegins[Index]) || !CreateQuery(Device, D3D11_QUERY_TIMESTAMP, Frame.mEnds[Index])) {
                    Shutdown();

                    return false;
                }
            }
        }

        mInitialized = true;

        return true;
    }

    void FGpuProfiler::Shutdown() {
        mFrames = {};
        mKnownStats.clear();
        mCurrent = nullptr;
        mFrameNumber = 0;
        mInitialized = false;
    }

    void FGpuProfiler::BeginFrame(ID3D11DeviceContext* Context) {
        if (!mInitialized || Context == nullptr) {
            return;
        }

        // Present 없이 다음 프레임이 시작되면 이전 프레임을 여기서 닫습니다.
        if (mCurrent != nullptr) {
            EndFrame(Context);
        }

        FFrame& Frame{mFrames[mFrameNumber % FrameSlots]};
        ++mFrameNumber;

        // GPU가 FrameSlots 프레임 넘게 밀려 이 슬롯을 아직 읽지 못했으면, 덮어쓰지 않고 이번 프레임은 재지 않습니다.
        if (Frame.mPending && !Collect(Context, Frame)) {
            GetUnmeasuredStat().Add();

            return;
        }

        Frame.mScopeCount = 0;
        Frame.mFrameNumber = mFrameNumber;
        Frame.mPending = false;

        Context->Begin(Frame.mDisjoint.Get());
        Context->End(Frame.mFrameBegin.Get());
        mCurrent = &Frame;
    }

    void FGpuProfiler::EndFrame(ID3D11DeviceContext* Context) {
        if (!mInitialized || Context == nullptr) {
            return;
        }

        if (FFrame* Frame{std::exchange(mCurrent, nullptr)}; Frame != nullptr) {
            // 닫히지 않은 구간은 프레임 끝에서 닫아 결과가 항상 짝을 이루게 합니다.
            for (Index_t Index{}; Index < Frame->mScopeCount; ++Index) {
                if (!Frame->mScopes[Index].mEnded) {
                    Context->End(Frame->mEnds[Index].Get());
                    Frame->mScopes[Index].mEnded = true;
                }
            }

            Context->End(Frame->mFrameEnd.Get());
            Context->End(Frame->mDisjoint.Get());
            Frame->mPending = true;
        }

        // 오래된 프레임부터 읽어서 마지막에 기록되는 값이 가장 최근 결과가 되게 합니다.
        Core::TStaticArray<FFrame*, FrameSlots> Pending{};
        Index_t PendingCount{};

        for (FFrame& Frame : mFrames) {
            if (Frame.mPending) {
                Pending[PendingCount++] = &Frame;
            }
        }

        std::sort(Pending.begin(), Pending.begin() + PendingCount, [](const FFrame* First, const FFrame* Second) {
            return First->mFrameNumber < Second->mFrameNumber;
        });

        for (Index_t Index{}; Index < PendingCount; ++Index) {
            // 앞 프레임이 안 끝났으면 뒤 프레임도 안 끝났으므로 더 볼 필요가 없습니다.
            if (!Collect(Context, *Pending[Index])) {
                break;
            }
        }
    }

    Index_t FGpuProfiler::BeginScope(ID3D11DeviceContext* Context, Core::FStat& Stat) {
        if (mCurrent == nullptr || Context == nullptr || mCurrent->mScopeCount >= MaxScopes) {
            return InvalidIndex;
        }

        const Index_t Scope{mCurrent->mScopeCount++};
        mCurrent->mScopes[Scope] = {&Stat, false};
        Context->End(mCurrent->mBegins[Scope].Get());

        return Scope;
    }

    void FGpuProfiler::EndScope(ID3D11DeviceContext* Context, Index_t Scope) {
        if (mCurrent == nullptr || Context == nullptr || Scope >= mCurrent->mScopeCount || mCurrent->mScopes[Scope].mEnded) {
            return;
        }

        Context->End(mCurrent->mEnds[Scope].Get());
        mCurrent->mScopes[Scope].mEnded = true;
    }

    bool FGpuProfiler::Collect(ID3D11DeviceContext* Context, FFrame& Frame) {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT Disjoint{};

        if (!ReadQuery(Context, Frame.mDisjoint.Get(), Disjoint)) {
            return false;
        }

        Uint64 FrameBegin{};
        Uint64 FrameEnd{};
        Core::TStaticArray<Uint64, MaxScopes> Begins{};
        Core::TStaticArray<Uint64, MaxScopes> Ends{};

        if (!ReadQuery(Context, Frame.mFrameBegin.Get(), FrameBegin) || !ReadQuery(Context, Frame.mFrameEnd.Get(), FrameEnd)) {
            return false;
        }

        for (Index_t Index{}; Index < Frame.mScopeCount; ++Index) {
            if (!ReadQuery(Context, Frame.mBegins[Index].Get(), Begins[Index]) || !ReadQuery(Context, Frame.mEnds[Index].Get(), Ends[Index])) {
                return false;
            }
        }

        Frame.mPending = false;

        // 측정 중 GPU 클럭이 바뀌었으면 tick을 시간으로 바꿀 수 없으므로 버립니다.
        if (Disjoint.Disjoint || Disjoint.Frequency == 0) {
            GetUnmeasuredStat().Add();

            return true;
        }

        const double MillisecondsPerTick{1000.0 / static_cast<double>(Disjoint.Frequency)};
        const auto ToMilliseconds{[MillisecondsPerTick](Uint64 Begin, Uint64 End) {
            return End > Begin ? static_cast<double>(End - Begin) * MillisecondsPerTick : 0.0;
        }};

        // 같은 통계를 여러 번 연 구간(뷰포트 여러 개 등)은 합산합니다.
        Core::TArray<std::pair<Core::FStat*, double>> Totals{};

        for (Index_t Index{}; Index < Frame.mScopeCount; ++Index) {
            Core::FStat* Stat{Frame.mScopes[Index].mStat};
            const double Milliseconds{ToMilliseconds(Begins[Index], Ends[Index])};
            const auto Found{std::find_if(Totals.begin(), Totals.end(), [Stat](const auto& Entry) {
                return Entry.first == Stat;
            })};

            if (Found != Totals.end()) {
                Found->second += Milliseconds;
            } else {
                Totals.emplace_back(Stat, Milliseconds);
            }
        }

        for (Core::FStat* Known : mKnownStats) {
            if (std::none_of(Totals.begin(), Totals.end(), [Known](const auto& Entry) {
                return Entry.first == Known;
            })) {
                Known->Set(0.0);
            }
        }

        for (const auto& [Stat, Milliseconds] : Totals) {
            Stat->Set(Milliseconds);

            if (std::find(mKnownStats.begin(), mKnownStats.end(), Stat) == mKnownStats.end()) {
                mKnownStats.push_back(Stat);
            }
        }

        GetFrameStat().Set(ToMilliseconds(FrameBegin, FrameEnd));
        GetLatencyStat().Set(static_cast<double>(mFrameNumber - Frame.mFrameNumber));

        return true;
    }

    FGpuScope::FGpuScope(FGpuProfiler* Profiler, ID3D11DeviceContext* Context, Core::FStat& Stat)
        : mProfiler{Profiler},
          mContext{Context} {
        if (mProfiler != nullptr) {
            mScope = mProfiler->BeginScope(mContext, Stat);
        }
    }

    FGpuScope::~FGpuScope() {
        if (mProfiler != nullptr) {
            mProfiler->EndScope(mContext, mScope);
        }
    }

}
