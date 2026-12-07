/**
 * @file FShadowAtlasAllocator.cpp
 * @brief 정사각형 영역을 사분할하여 그림자 아틀라스의 공간을 할당합니다.
 * @ingroup Renderer
 */

#include "Core/Types.h"
#include "FShadowAtlasAllocator.h"

#include <algorithm>
#include <bit>

namespace Renderer {

    /**
     * @brief 두 블록의 픽셀 영역이 겹치는지 검사합니다.
     */
    bool Renderer::FShadowAtlasBlock::Overlaps(const Renderer::FShadowAtlasBlock& Other) const {
        return mX < Other.mX + Other.mSize && Other.mX < mX + mSize && mY < Other.mY + Other.mSize && Other.mY < mY + mSize;
    }

    /**
     * @brief 지정한 크기의 아틀라스 전체를 빈 영역으로 초기화합니다.
     */
    Renderer::FShadowAtlasAllocator::FShadowAtlasAllocator(Uint32 Size)
        : mSize{Size} {
        Reset();
    }

    /**
     * @brief 모든 할당을 해제하고 아틀라스 전체를 하나의 빈 영역으로 되돌립니다.
     */
    void Renderer::FShadowAtlasAllocator::Reset() {
        mNodes.clear();
        mUndo.clear();
        mNodes.push_back({{0, 0, mSize}, {}, mSize});
    }

    /**
     * @brief 크기를 검증한 뒤 빈 공간이 있으면 루트부터 빈 블록을 찾습니다.
     */
    std::optional<Renderer::FShadowAtlasBlock> Renderer::FShadowAtlasAllocator::Allocate(Uint32 Size) {
        if (Size == 0 || Size > mSize || !std::has_single_bit(Size) || mNodes[0].mLargestFree < Size) {
            return std::nullopt;
        }

        return AllocateNode(0, Size);
    }

    /**
     * @brief 현재 노드 수와 되돌리기 기록 수를 지점으로 반환합니다.
     */
    Renderer::FShadowAtlasAllocator::FCheckpoint Renderer::FShadowAtlasAllocator::Checkpoint() const {
        return {mNodes.size(), mUndo.size()};
    }

    /**
     * @brief 기록을 뒤에서부터 되돌린 뒤 지점 이후에 만든 노드를 지웁니다.
     */
    void Renderer::FShadowAtlasAllocator::Rollback(const FCheckpoint& Point) {
        while (mUndo.size() > Point.mUndoCount) {
            mNodes[mUndo.back().mIndex] = mUndo.back().mNode;
            mUndo.pop_back();
        }

        mNodes.resize(Point.mNodeCount);
    }

    /**
     * @brief 노드의 바뀌기 전 값을 기록합니다.
     */
    void Renderer::FShadowAtlasAllocator::RecordUndo(Index_t Index) {
        mUndo.push_back({Index, mNodes[Index]});
    }

    /**
     * @brief 빈 공간이 있는 첫 자식으로 내려가 할당하고, 돌아오며 하위 트리의 가장 큰 빈 블록을 갱신합니다.
     * @details 호출하는 쪽은 이 노드의 mLargestFree가 Size 이상일 때만 부릅니다. 자식을 0~3 순서로 보고
     *          빈 공간이 있는 첫 자식을 고르므로, 꽉 찬 하위 트리까지 모두 내려가던 예전 탐색과 같은 블록을 고릅니다.
     */
    std::optional<Renderer::FShadowAtlasBlock> Renderer::FShadowAtlasAllocator::AllocateNode(Index_t Index, Uint32 Size) {
        RecordUndo(Index);

        if (!mNodes[Index].mSplit) {
            const Renderer::FShadowAtlasBlock Block{mNodes[Index].mBlock};

            if (Block.mSize == Size) {
                mNodes[Index].mOccupied = true;
                mNodes[Index].mLargestFree = 0;

                return Block;
            }

            SplitNode(Index);
        }

        std::optional<Renderer::FShadowAtlasBlock> Result{};
        Uint32 LargestFree{};

        // 자식 할당이 mNodes에 노드를 추가하면 배열이 재할당되므로, 자식 인덱스를 먼저 복사해 둡니다.
        const Core::TStaticArray<Index_t, 4> Children{mNodes[Index].mChildren};

        for (const Index_t Child : Children) {
            if (!Result.has_value() && mNodes[Child].mLargestFree >= Size) {
                Result = AllocateNode(Child, Size);
            }

            LargestFree = std::max(LargestFree, mNodes[Child].mLargestFree);
        }

        mNodes[Index].mLargestFree = LargestFree;

        return Result;
    }

    /**
     * @brief 노드를 같은 크기의 네 자식으로 나눕니다.
     */
    void Renderer::FShadowAtlasAllocator::SplitNode(Index_t Index) {
        const Renderer::FShadowAtlasBlock Block{mNodes[Index].mBlock};
        const Uint32 Half{Block.mSize / 2};
        const Index_t First{static_cast<Index_t>(mNodes.size())};

        for (Uint32 Child{}; Child < 4; ++Child) {
            mNodes.push_back({{Block.mX + (Child & 1) * Half, Block.mY + (Child >> 1) * Half, Half}, {}, Half});
        }

        mNodes[Index].mChildren = {First, First + 1, First + 2, First + 3};
        mNodes[Index].mSplit = true;
    }

    /**
     * @brief 크기와 정렬을 검증한 뒤 루트부터 그 자리로 내려가 할당합니다.
     */
    bool Renderer::FShadowAtlasAllocator::AllocateAt(const Renderer::FShadowAtlasBlock& Block) {
        if (Block.mSize == 0 || Block.mSize > mSize || !std::has_single_bit(Block.mSize) || Block.mX % Block.mSize != 0 || Block.mY % Block.mSize != 0 || Block.mX + Block.mSize > mSize || Block.mY + Block.mSize > mSize) {
            return false;
        }

        return AllocateAtNode(0, Block);
    }

    /**
     * @brief 블록을 담은 자식으로만 내려가며, 같은 크기 노드가 통째로 비어 있을 때만 차지합니다.
     */
    bool Renderer::FShadowAtlasAllocator::AllocateAtNode(Index_t Index, const Renderer::FShadowAtlasBlock& Block) {
        const FNode& Node{mNodes[Index]};

        if (Node.mOccupied || Node.mBlock.mSize < Block.mSize) {
            return false;
        }

        if (Node.mBlock.mSize == Block.mSize) {
            if (Node.mSplit || !(Node.mBlock == Block)) {
                return false;
            }

            RecordUndo(Index);
            mNodes[Index].mOccupied = true;
            mNodes[Index].mLargestFree = 0;

            return true;
        }

        RecordUndo(Index);

        if (!mNodes[Index].mSplit) {
            SplitNode(Index);
        }

        const Renderer::FShadowAtlasBlock Parent{mNodes[Index].mBlock};
        const Uint32 Half{Parent.mSize / 2};
        const Index_t Slot{static_cast<Index_t>((Block.mX - Parent.mX >= Half ? 1 : 0) + (Block.mY - Parent.mY >= Half ? 2 : 0))};
        const Core::TStaticArray<Index_t, 4> Children{mNodes[Index].mChildren};
        const bool Allocated{AllocateAtNode(Children[Slot], Block)};
        Uint32 LargestFree{};

        for (const Index_t Child : Children) {
            LargestFree = std::max(LargestFree, mNodes[Child].mLargestFree);
        }

        mNodes[Index].mLargestFree = LargestFree;

        return Allocated;
    }

}
