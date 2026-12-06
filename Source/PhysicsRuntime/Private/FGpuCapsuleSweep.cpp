#include "FGpuCapsuleSweep.h"

#include <d3dcompiler.h>
#include <array>
#include <bit>
#include <cstddef>
#include <cstring>

using namespace PhysicsRuntime;
using namespace Microsoft::WRL;

namespace {

    constexpr unsigned ThreadCount{64};
    constexpr char ShaderSource[]{R"(
struct FPair {
    float3 mStartA;
    float mRadius;
    float3 mStartB;
    float mTargetRadius;
    float3 mDelta;
    uint mTarget;
    float3 mTargetA;
    uint mCount;
    float3 mTargetB;
    float mPaddingB;
};

struct FResult {
    float3 mNormal;
    float mFraction;
    float3 mPosition;
    uint mStatus;
};

StructuredBuffer<FPair> Pairs : register(t0);
RWStructuredBuffer<FResult> Results : register(u0);

void ClosestSegments(float3 A, float3 B, float3 C, float3 D, out float3 PointA, out float3 PointB) {
    float3 First = B - A;
    float3 Second = D - C;
    float3 Offset = A - C;
    float LengthA = dot(First, First);
    float LengthB = dot(Second, Second);
    float CrossTerm = dot(First, Second);
    float ProjectionA = dot(First, Offset);
    float ProjectionB = dot(Second, Offset);
    float Denominator = LengthA * LengthB - CrossTerm * CrossTerm;
    float S = 0.0;
    float T = 0.0;
    if (LengthA >= 1e-12 && LengthB >= 1e-12) {
        if (Denominator > 1e-7 * LengthA * LengthB) {
            S = saturate((CrossTerm * ProjectionB - ProjectionA * LengthB) / Denominator);
        }
        T = (CrossTerm * S + ProjectionB) / LengthB;
        if (T < 0.0 || T > 1.0) {
            T = saturate(T);
            S = saturate((CrossTerm * T - ProjectionA) / LengthA);
        }
    } else if (LengthA >= 1e-12) {
        S = saturate(-ProjectionA / LengthA);
    } else if (LengthB >= 1e-12) {
        T = saturate(ProjectionB / LengthB);
    }
    PointA = A + S * First;
    PointB = C + T * Second;
}

void ClosestBox(float3 A, float3 B, float3 Extents, out float3 PointA, out float3 PointB) {
    float3 Direction = B - A;
    float Knots[8] = {0.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0};
    [unroll]
    for (uint Axis = 0; Axis < 3; ++Axis) {
        if (abs(Direction[Axis]) > 1e-8) {
            Knots[2 + Axis * 2] = saturate((-Extents[Axis] - A[Axis]) / Direction[Axis]);
            Knots[3 + Axis * 2] = saturate((Extents[Axis] - A[Axis]) / Direction[Axis]);
        }
    }
    [loop]
    for (uint I = 1; I < 8; ++I) {
        [loop]
        for (uint J = I; J > 0 && Knots[J] < Knots[J - 1]; --J) {
            float Next = Knots[J - 1];
            Knots[J - 1] = Knots[J];
            Knots[J] = Next;
        }
    }
    float Best = 3.402823e38;
    PointA = A;
    PointB = clamp(A, -Extents, Extents);
    [loop]
    for (uint I = 0; I < 7; ++I) {
        float First = Knots[I];
        float Last = Knots[I + 1];
        float3 Mid = A + Direction * (First + Last) * 0.5;
        float3 Outside = float3(abs(Mid.x) > Extents.x, abs(Mid.y) > Extents.y, abs(Mid.z) > Extents.z);
        float3 Slope = Direction * Outside;
        float3 Offset = (A - clamp(Mid, -Extents, Extents)) * Outside;
        float Quadratic = dot(Slope, Slope);
        float T = Quadratic > 1e-16 ? clamp(-dot(Slope, Offset) / Quadratic, First, Last) : First;
        float3 SegmentPoint = A + T * Direction;
        float3 BoxPoint = clamp(SegmentPoint, -Extents, Extents);
        float3 Difference = SegmentPoint - BoxPoint;
        float SquaredDistance = dot(Difference, Difference);
        if (SquaredDistance < Best) {
            Best = SquaredDistance;
            PointA = SegmentPoint;
            PointB = BoxPoint;
        }
    }
}

FResult SweepPair(FPair Pair) {
    FResult Result = (FResult)0;
    bool Box = Pair.mTarget == 1;
    float Radius = Pair.mRadius + Pair.mTargetRadius;
    float Scale = max(length(Pair.mStartA), max(length(Pair.mStartB), length(Pair.mTargetA) + length(Pair.mTargetB)));
    float Tolerance = 0.00002 * (1.0 + Scale + Radius + length(Pair.mDelta));
    if (Tolerance > 0.001) {
        return Result;
    }
    float Fraction = 0.0;
    [loop]
    for (uint Iteration = 0; Iteration < 24; ++Iteration) {
        float3 A = Pair.mStartA + Fraction * Pair.mDelta;
        float3 B = Pair.mStartB + Fraction * Pair.mDelta;
        float3 PointA = 0.0;
        float3 PointB = 0.0;
        if (Box) {
            ClosestBox(A, B, Pair.mTargetA, PointA, PointB);
        } else {
            ClosestSegments(A, B, Pair.mTargetA, Pair.mTargetB, PointA, PointB);
        }
        float3 Difference = PointA - PointB;
        float Distance = length(Difference);
        if (Distance <= Tolerance) {
            return Result;
        }

        float3 Normal = Difference / Distance;
        float Closing = -dot(Pair.mDelta, Normal);
        float Gap = Distance - Radius;
        if (Gap <= Tolerance) {
            if (Iteration == 0 || Gap < -Tolerance || Closing <= Tolerance) {
                return Result;
            }
            float StepToOverlap = (max(Gap, 0.0) + 2.0 * Tolerance) / Closing;
            if (Fraction + StepToOverlap > 1.0 || length(Difference + StepToOverlap * Pair.mDelta) > Radius) {
                return Result;
            }
            Result.mStatus = 2;
            Result.mFraction = Fraction;
            Result.mNormal = Normal;
            Result.mPosition = PointB + Pair.mTargetRadius * Normal;
            return Result;
        }

        float Support = Box ? dot(abs(Normal), Pair.mTargetA) : max(dot(Normal, Pair.mTargetA), dot(Normal, Pair.mTargetB));
        float Separation = min(dot(Normal, A), dot(Normal, B)) - Support - Radius;
        if (Separation - max(Closing, 0.0) * (1.0 - Fraction) > Tolerance) {
            Result.mStatus = 1;
            return Result;
        }
        if (Separation <= Tolerance * 0.5 || Closing <= Tolerance) {
            return Result;
        }
        float Next = Fraction + (Separation - Tolerance * 0.25) / Closing;
        if (Next <= Fraction || Next >= 1.0) {
            return Result;
        }
        Fraction = Next;
    }
    return Result;
}

[numthreads(64, 1, 1)]
void Main(uint3 Id : SV_DispatchThreadID) {
    if (Id.x < Pairs[0].mCount) {
        Results[Id.x] = SweepPair(Pairs[Id.x]);
    }
}
)"};

    bool EnableGpuCapsuleSweep() {
        wchar_t Value[2]{};
        return GetEnvironmentVariableW(L"MACAW_GPU_CAPSULE_SWEEPS", Value, ARRAYSIZE(Value)) != 1 || Value[0] != L'0';
    }

}

FGpuCapsuleSweep::FGpuCapsuleSweep()
    : mEnabled{EnableGpuCapsuleSweep()} {
}

FGpuCapsuleSweep& FGpuCapsuleSweep::Get() {
    static FGpuCapsuleSweep Instance{};
    return Instance;
}

bool FGpuCapsuleSweep::IsEnabled() const {
    return mEnabled.load(std::memory_order_relaxed);
}

bool FGpuCapsuleSweep::Sweep(std::span<const FPair> Pairs, std::span<FResult> Results) {
    if (!IsEnabled() || Pairs.empty() || Pairs.size() > GpuCapsuleSweepMaxPairs || Pairs.size() != Results.size()) {
        return false;
    }

    const std::scoped_lock Lock{mMutex};
    if (!IsEnabled()) {
        return false;
    }
    if (!mContext && !Initialize()) {
        mContext.Reset();
        mEnabled.store(false, std::memory_order_relaxed);
        return false;
    }

    const unsigned Count{static_cast<unsigned>(Pairs.size())};
    std::array<std::byte, GpuCapsuleSweepMaxPairs * sizeof(FPair)> Upload{};
    std::memcpy(Upload.data(), Pairs.data(), Pairs.size_bytes());
    std::memcpy(Upload.data() + offsetof(FPair, mCount), &Count, sizeof(Count));
    const D3D11_BOX InputRegion{0, 0, 0, static_cast<UINT>(Pairs.size_bytes()), 1, 1};
    mContext->UpdateSubresource(mInput.Get(), 0, &InputRegion, Upload.data(), 0, 0);

    ID3D11ShaderResourceView* Input{mInputView.Get()};
    ID3D11UnorderedAccessView* Output{mOutputView.Get()};
    mContext->CSSetShader(mShader.Get(), nullptr, 0);
    mContext->CSSetShaderResources(0, 1, &Input);
    mContext->CSSetUnorderedAccessViews(0, 1, &Output, nullptr);
    mContext->Dispatch((Count + ThreadCount - 1) / ThreadCount, 1, 1);
    Input = nullptr;
    Output = nullptr;
    mContext->CSSetShaderResources(0, 1, &Input);
    mContext->CSSetUnorderedAccessViews(0, 1, &Output, nullptr);

    const D3D11_BOX Region{0, 0, 0, static_cast<UINT>(Results.size_bytes()), 1, 1};
    mContext->CopySubresourceRegion(mReadback.Get(), 0, 0, 0, 0, mOutput.Get(), 0, &Region);
    D3D11_MAPPED_SUBRESOURCE Mapped{};
    if (FAILED(mContext->Map(mReadback.Get(), 0, D3D11_MAP_READ, 0, &Mapped))) {
        mContext.Reset();
        mEnabled.store(false, std::memory_order_relaxed);
        return false;
    }
    std::memcpy(Results.data(), Mapped.pData, Results.size_bytes());
    mContext->Unmap(mReadback.Get(), 0);
    return true;
}

bool FGpuCapsuleSweep::Initialize() {
    static_assert(sizeof(FPair) == 80);
    static_assert(sizeof(FResult) == 32);
    mLibrary.reset(LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32));
    FLibrary Compiler{LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), &FreeLibrary};
    if (!mLibrary || !Compiler) {
        return false;
    }

    const auto CreateDevice{std::bit_cast<decltype(&D3D11CreateDevice)>(GetProcAddress(mLibrary.get(), "D3D11CreateDevice"))};
    const auto Compile{std::bit_cast<decltype(&D3DCompile)>(GetProcAddress(Compiler.get(), "D3DCompile"))};
    if (CreateDevice == nullptr || Compile == nullptr) {
        return false;
    }

    const D3D_FEATURE_LEVEL FeatureLevel{D3D_FEATURE_LEVEL_11_0};
    ComPtr<ID3D11Device> Device{};
    if (FAILED(CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &FeatureLevel, 1, D3D11_SDK_VERSION, Device.GetAddressOf(), nullptr, mContext.GetAddressOf()))) {
        return false;
    }

    ComPtr<ID3DBlob> Shader{};
    if (FAILED(Compile(ShaderSource, sizeof(ShaderSource) - 1, "GpuCapsuleSweep", nullptr, nullptr, "Main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, Shader.GetAddressOf(), nullptr)) || FAILED(Device->CreateComputeShader(Shader->GetBufferPointer(), Shader->GetBufferSize(), nullptr, mShader.GetAddressOf()))) {
        return false;
    }

    const D3D11_BUFFER_DESC InputDesc{GpuCapsuleSweepMaxPairs * sizeof(FPair), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(FPair)};
    const D3D11_BUFFER_DESC OutputDesc{GpuCapsuleSweepMaxPairs * sizeof(FResult), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(FResult)};
    const D3D11_BUFFER_DESC ReadbackDesc{GpuCapsuleSweepMaxPairs * sizeof(FResult), D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    return SUCCEEDED(Device->CreateBuffer(&InputDesc, nullptr, mInput.GetAddressOf())) && SUCCEEDED(Device->CreateShaderResourceView(mInput.Get(), nullptr, mInputView.GetAddressOf())) && SUCCEEDED(Device->CreateBuffer(&OutputDesc, nullptr, mOutput.GetAddressOf())) && SUCCEEDED(Device->CreateUnorderedAccessView(mOutput.Get(), nullptr, mOutputView.GetAddressOf())) && SUCCEEDED(Device->CreateBuffer(&ReadbackDesc, nullptr, mReadback.GetAddressOf()));
}
