#pragma once

#include <PxPhysicsAPI.h>
#include <d3d11.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <span>
#include <type_traits>
#include <wrl/client.h>

namespace PhysicsRuntime {

    inline constexpr unsigned GpuCapsuleSweepMaxPairs{256};

    class FGpuCapsuleSweep {
    public:
        enum class ETarget : unsigned {
            Capsule,
            Box
        };

        enum class EStatus : unsigned {
            Uncertain,
            Miss,
            Hit
        };

        struct FPair {
            physx::PxVec3 mStartA{0.0f};
            float mRadius{};
            physx::PxVec3 mStartB{0.0f};
            float mTargetRadius{};
            physx::PxVec3 mDelta{0.0f};
            ETarget mTarget{};
            physx::PxVec3 mTargetA{0.0f};
            unsigned mCount{};
            physx::PxVec3 mTargetB{0.0f};
            float mPaddingB{};
        };

        struct FResult {
            physx::PxVec3 mNormal{0.0f};
            float mFraction{};
            physx::PxVec3 mPosition{0.0f};
            EStatus mStatus{};
        };

    private:
        using FLibrary = std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&FreeLibrary)>;

    public:
        FGpuCapsuleSweep();

    public:
        static PhysicsRuntime::FGpuCapsuleSweep& Get();
        bool IsEnabled() const;
        bool Sweep(std::span<const FPair> Pairs, std::span<FResult> Results);

    private:
        bool Initialize();

    private:
        std::atomic_bool mEnabled{};
        std::mutex mMutex{};
        FLibrary mLibrary{nullptr, &FreeLibrary};
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> mContext{};
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> mShader{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> mInput{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mInputView{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> mOutput{};
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> mOutputView{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> mReadback{};
    };

}
