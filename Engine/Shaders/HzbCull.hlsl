cbuffer CullConstants : register(b0) {
    row_major float4x4 ViewProjection;
    uint2 DepthSize;
    uint MipCount;
    uint DrawCount;
};

struct FDraw {
    uint mFirst;
    uint mCount;
    uint mFirstIndex;
    uint mIndexCount;
    uint mInstanced;
};

static const uint InstanceWordCount = {11};

struct FInstance {
    float4 mMinimum;
    float4 mMaximum;
    uint4 mData[InstanceWordCount];
};

Texture2D<float> Hzb : register(t0);
StructuredBuffer<FDraw> Draws : register(t1);
StructuredBuffer<FInstance> Instances : register(t2);
RWByteAddressBuffer Arguments : register(u0);
RWByteAddressBuffer VisibleInstances : register(u1);

static const uint GroupSize = 64;
static const uint DispatchWidth = 256;
static const uint OccludedIndex = 0xffffffffu;

groupshared uint Destinations[GroupSize];
groupshared uint VisibleCount;

bool IsVisible(float4 Minimum, float3 Maximum) {
    if (Minimum.w == 0.0f || any(Minimum.xyz > Maximum)) {
        return true;
    }

    float2 NdcMin = 1.0f;
    float2 NdcMax = -1.0f;
    float Nearest = 1.0f;

    [unroll]
    for (uint Corner = 0; Corner < 8; ++Corner) {
        const float3 Point = float3((Corner & 1) ? Maximum.x : Minimum.x, (Corner & 2) ? Maximum.y : Minimum.y, (Corner & 4) ? Maximum.z : Minimum.z);
        const float4 Clip = mul(float4(Point, 1.0f), ViewProjection);

        if (!all(isfinite(Clip)) || Clip.w <= 1e-6f || Clip.z <= 0.0f) {
            return true;
        }

        const float3 Ndc = Clip.xyz / Clip.w;
        NdcMin = min(NdcMin, Ndc.xy);
        NdcMax = max(NdcMax, Ndc.xy);
        Nearest = min(Nearest, Ndc.z);
    }

    if (any(NdcMax < -1.0f) || any(NdcMin > 1.0f) || Nearest >= 1.0f) {
        return true;
    }

    const float2 PixelMin = float2(NdcMin.x * 0.5f + 0.5f, 0.5f - NdcMax.y * 0.5f) * DepthSize;
    const float2 PixelMax = float2(NdcMax.x * 0.5f + 0.5f, 0.5f - NdcMin.y * 0.5f) * DepthSize;
    uint2 First = (uint2)clamp(PixelMin - 1.0f, 0.0f, (float2)DepthSize - 1.0f) / 8;
    uint2 Last = (uint2)clamp(PixelMax + 1.0f, 0.0f, (float2)DepthSize - 1.0f) / 8;
    uint Mip = 0;

    while (Mip + 1 < MipCount && any(Last - First >= 4)) {
        First >>= 1;
        Last >>= 1;
        ++Mip;
    }

    float Furthest = 0.0f;

    for (uint Y = First.y; Y <= Last.y; ++Y) {
        for (uint X = First.x; X <= Last.x; ++X) {
            Furthest = max(Furthest, Hzb.Load(int3(X, Y, Mip)));
        }
    }

    return Nearest <= Furthest + 1e-6f;
}

void WriteArguments(uint DrawIndex, FDraw Draw, uint Count, uint StartInstance) {
    const uint Offset = DrawIndex * 20;
    Arguments.Store4(Offset, uint4(Draw.mIndexCount, Count, Draw.mFirstIndex, 0));
    Arguments.Store(Offset + 16, StartInstance);
}

[numthreads(GroupSize, 1, 1)]
void ComputeMain(uint3 GroupId : SV_GroupID, uint GroupIndex : SV_GroupIndex) {
    const uint DrawIndex = GroupId.x + GroupId.y * DispatchWidth;

    if (DrawIndex >= DrawCount) {
        return;
    }

    const FDraw Draw = Draws[DrawIndex];

    if (Draw.mInstanced == 0) {
        if (GroupIndex == 0) {
            const FInstance Instance = Instances[Draw.mFirst];
            const uint Count = IsVisible(Instance.mMinimum, Instance.mMaximum.xyz) ? 1 : 0;
            WriteArguments(DrawIndex, Draw, Count, 0);
        }

        return;
    }

    if (GroupIndex == 0) {
        VisibleCount = 0;
    }

    for (uint First = Draw.mFirst; First < Draw.mFirst + Draw.mCount; First += GroupSize) {
        const uint Index = First + GroupIndex;
        bool Visible = false;

        if (Index < Draw.mFirst + Draw.mCount) {
            Visible = IsVisible(Instances[Index].mMinimum, Instances[Index].mMaximum.xyz);
        }

        Destinations[GroupIndex] = Visible ? 0 : OccludedIndex;

        GroupMemoryBarrierWithGroupSync();

        if (GroupIndex == 0) {
            const uint ChunkCount = min(GroupSize, Draw.mFirst + Draw.mCount - First);

            for (uint Lane = 0; Lane < ChunkCount; ++Lane) {
                if (Destinations[Lane] != OccludedIndex) {
                    Destinations[Lane] = Draw.mFirst + VisibleCount;
                    ++VisibleCount;
                }
            }
        }

        GroupMemoryBarrierWithGroupSync();

        const uint Destination = Destinations[GroupIndex];

        if (Destination != OccludedIndex) {
            [unroll]
            for (uint Word = {0}; Word < InstanceWordCount; ++Word) {
                VisibleInstances.Store4((Destination * InstanceWordCount + Word) * 16, Instances[Index].mData[Word]);
            }
        }

        GroupMemoryBarrierWithGroupSync();
    }

    if (GroupIndex == 0) {
        WriteArguments(DrawIndex, Draw, VisibleCount, Draw.mFirst);
    }
}
