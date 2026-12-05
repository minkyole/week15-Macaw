/**
 * @file HzbBuild.hlsl
 * @brief 불투명 깊이를 블록별 최댓값으로 줄여 가림 판정용 HZB를 만듭니다.
 */

/**
 * @brief 원본 깊이 크기와 출력 블록 수입니다.
 */
cbuffer HzbConstants : register(b0) {
    uint2 InputSize;
    uint2 OutputSize;
};

/**
 * @brief 불투명 패스가 기록한 장면 깊이(0 가까움, 1 멂)입니다.
 */
Texture2D<float> InputDepth : register(t0);

/**
 * @brief 블록마다 가장 먼 깊이입니다. 이보다 가까운 점이 하나라도 있는 물체는 이 블록에서 보입니다.
 */
RWTexture2D<float> FurthestDepth : register(u0);

/**
 * @brief 그룹이 줄이는 블록의 최댓값이며, 음이 아닌 float는 비트를 uint로 읽어도 순서가 같아 정수 원자 연산으로 비교합니다.
 */
groupshared uint BlockFurthest;

/**
 * @brief 그룹 하나가 8×8 픽셀 블록 하나를 맡고, 스레드마다 한 픽셀을 읽습니다.
 * @details 화면 오른쪽·아래 가장자리 블록은 화면 밖 픽셀을 마지막 픽셀로 당겨 읽어 블록 전체를 화면 안 값으로 채웁니다.
 */
[numthreads(8, 8, 1)]
void ComputeMain(uint3 GroupId : SV_GroupID, uint3 GroupThreadId : SV_GroupThreadID, uint GroupIndex : SV_GroupIndex) {
    if (GroupIndex == 0) {
        BlockFurthest = 0;
    }

    GroupMemoryBarrierWithGroupSync();

    const uint2 Pixel = min(GroupId.xy * 8 + GroupThreadId.xy, InputSize - 1);
    InterlockedMax(BlockFurthest, asuint(InputDepth.Load(int3(Pixel, 0))));

    GroupMemoryBarrierWithGroupSync();

    if (GroupIndex == 0) {
        FurthestDepth[GroupId.xy] = asfloat(BlockFurthest);
    }
}

[numthreads(8, 8, 1)]
void ReduceMain(uint3 ThreadId : SV_DispatchThreadID) {
    if (any(ThreadId.xy >= OutputSize)) {
        return;
    }

    const uint2 First = ThreadId.xy * 2;
    const uint2 Last = min(First + 1, InputSize - 1);
    const float Depth00 = InputDepth.Load(int3(First, 0));
    const float Depth10 = InputDepth.Load(int3(Last.x, First.y, 0));
    const float Depth01 = InputDepth.Load(int3(First.x, Last.y, 0));
    const float Depth11 = InputDepth.Load(int3(Last, 0));
    FurthestDepth[ThreadId.xy] = max(max(Depth00, Depth10), max(Depth01, Depth11));
}
