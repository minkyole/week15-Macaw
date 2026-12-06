/**
 * @file FShadowAtlasAllocator.h
 * @brief 정사각형 영역을 사분할하여 그림자 아틀라스의 공간을 할당합니다.
 * @ingroup Renderer
 */

#pragma once

#include "Core/ReflectionMacros.h"

#include "Core/Types.h"

#include <optional>

namespace Renderer {

    /**
     * @brief 그림자 아틀라스에 할당된 정사각형 영역의 픽셀 좌표와 크기입니다.
     * @ingroup Renderer
     */
    struct FShadowAtlasBlock {
    public:
        /**
         * @brief 두 블록이 같은 위치와 크기인지 비교합니다.
         * @param[in] Other 비교할 블록입니다.
         * @return 위치와 크기가 모두 같으면 true입니다.
         */
        bool operator==(const Renderer::FShadowAtlasBlock& Other) const = default;

        /**
         * @brief 두 블록의 픽셀 영역이 겹치는지 검사합니다.
         * @param[in] Other 검사할 블록입니다.
         * @return 한 픽셀이라도 겹치면 true입니다.
         */
        bool Overlaps(const Renderer::FShadowAtlasBlock& Other) const;

    public:
        /**
         * @brief 할당 블록 왼쪽 가장자리의 픽셀 좌표입니다.
         */
        Uint32 mX{};

        /**
         * @brief 할당 블록 위쪽 가장자리의 픽셀 좌표입니다.
         */
        Uint32 mY{};

        /**
         * @brief 할당 블록 한 변의 픽셀 수입니다.
         */
        Uint32 mSize{};
    };

    /**
     * @brief 정사각형 영역을 사분할하여 그림자 아틀라스의 공간을 할당합니다.
     * @ingroup Renderer
     */
    class FShadowAtlasAllocator {
    private:
        /**
         * @brief 그림자 아틀라스의 영역과 네 자식 노드의 점유 상태입니다.
         */
        struct FNode {
        public:
            /**
             * @brief 이 노드가 담당하는 아틀라스 정사각형 영역입니다.
             */
            Renderer::FShadowAtlasBlock mBlock{};

            /**
             * @brief 사분할된 네 자식 노드의 배열 인덱스입니다.
             */
            Core::TStaticArray<Index_t, 4> mChildren{};

            /**
             * @brief 이 하위 트리에서 아직 할당할 수 있는 가장 큰 블록의 한 변 픽셀 수이며, 0이면 빈 공간이 없습니다.
             * @details 꽉 찬 하위 트리를 내려가지 않고 건너뛰려고 둡니다. 자식 순서는 그대로 두므로 고르는 블록은 전체를 훑을 때와 같습니다.
             */
            Uint32 mLargestFree{};

            /**
             * @brief 이 노드가 네 자식 영역으로 분할되었는지 나타냅니다.
             */
            bool mSplit{};

            /**
             * @brief 이 노드의 전체 영역이 할당되었는지 나타냅니다.
             */
            bool mOccupied{};
        };

        /**
         * @brief Rollback으로 되돌리기 위해 바꾸기 전 노드를 기록한 항목입니다.
         */
        struct FUndo {
        public:
            /**
             * @brief 바뀐 노드의 인덱스입니다.
             */
            Index_t mIndex{};

            /**
             * @brief 바뀌기 전 노드 값입니다.
             */
            FNode mNode{};
        };

    public:
        /**
         * @brief 할당 상태를 되돌릴 지점이며 Checkpoint가 반환합니다.
         */
        struct FCheckpoint {
        public:
            /**
             * @brief 그 시점의 노드 수입니다.
             */
            std::size_t mNodeCount{};

            /**
             * @brief 그 시점의 되돌리기 기록 수입니다.
             */
            std::size_t mUndoCount{};
        };

    public:
        /**
         * @brief 지정한 크기의 아틀라스 전체를 빈 영역으로 초기화합니다.
         * @param[in] Size 아틀라스 한 변의 픽셀 수이며 2의 거듭제곱 크기를 사용합니다.
         */
        explicit FShadowAtlasAllocator(Uint32 Size = 16384);

    public:
        /**
         * @brief 모든 할당을 해제하고 아틀라스 전체를 하나의 빈 영역으로 되돌립니다.
         */
        void Reset();

        /**
         * @brief 요청한 크기의 비어 있는 정사각형 아틀라스 영역을 할당합니다.
         * @param[in] Size 할당할 한 변의 픽셀 수이며 0이 아닌 2의 거듭제곱이어야 합니다.
         * @return 할당된 블록이며 크기가 유효하지 않거나 공간이 없으면 std::nullopt입니다.
         */
        std::optional<Renderer::FShadowAtlasBlock> Allocate(Uint32 Size);

        /**
         * @brief 지정한 위치와 크기의 블록이 비어 있으면 그 자리를 그대로 할당합니다.
         * @details 지난 프레임에 쓴 타일 자리를 지켜, 다른 광원의 변화로 타일이 밀려 캐시가 모두 깨지지 않게 할 때 씁니다.
         * @param[in] Block 할당할 블록이며 크기는 2의 거듭제곱이고 위치는 크기의 배수여야 합니다.
         * @return 그 자리를 할당했으면 true입니다.
         */
        bool AllocateAt(const Renderer::FShadowAtlasBlock& Block);

        /**
         * @brief 이후 할당을 되돌릴 수 있는 지점을 반환합니다.
         * @details 할당기 전체를 복사해 두는 대신 바뀐 노드만 기록하므로, 광원마다 지점을 잡아도 노드 수만큼의 복사가 없습니다.
         * @return Rollback에 넘길 지점입니다.
         */
        FCheckpoint Checkpoint() const;

        /**
         * @brief Checkpoint 이후의 할당을 모두 되돌립니다.
         * @param[in] Point 같은 Reset 이후에 Checkpoint가 반환한 지점입니다.
         */
        void Rollback(const FCheckpoint& Point);

    private:
        /**
         * @brief 지정한 노드에서 빈 영역을 찾고 필요하면 사분할하여 할당합니다.
         * @param[in] Index 할당을 시도할 쿼드트리 노드의 인덱스입니다.
         * @param[in] Size 할당할 한 변의 픽셀 수이며 0이 아닌 2의 거듭제곱이어야 합니다.
         * @return 할당된 블록이며 해당 하위 트리에 공간이 없으면 std::nullopt입니다.
         */
        std::optional<Renderer::FShadowAtlasBlock> AllocateNode(Index_t Index, Uint32 Size);

        /**
         * @brief 노드를 바꾸기 전 값을 되돌리기 기록에 남깁니다.
         * @param[in] Index 바꿀 노드의 인덱스입니다.
         */
        void RecordUndo(Index_t Index);

        /**
         * @brief 지정한 노드 아래에서 정확히 그 블록 자리를 찾아 할당합니다.
         * @param[in] Index 탐색할 쿼드트리 노드의 인덱스입니다.
         * @param[in] Block 할당할 블록입니다.
         * @return 그 자리를 할당했으면 true입니다.
         */
        bool AllocateAtNode(Index_t Index, const Renderer::FShadowAtlasBlock& Block);

        /**
         * @brief 분할되지 않은 노드를 네 자식으로 나눕니다.
         * @param[in] Index 나눌 노드의 인덱스입니다.
         */
        void SplitNode(Index_t Index);

    private:
        /**
         * @brief 아틀라스 한 변의 픽셀 수입니다.
         */
        Uint32 mSize{};

        /**
         * @brief 아틀라스 사분할 트리의 노드 저장소입니다.
         */
        Core::TArray<FNode> mNodes{};

        /**
         * @brief Reset 이후 바뀐 노드의 이전 값이며, Rollback이 뒤에서부터 되돌립니다.
         */
        Core::TArray<FUndo> mUndo{};
    };

}
