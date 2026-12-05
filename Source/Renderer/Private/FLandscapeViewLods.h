#pragma once

#include "Core/FRevision.h"
#include "Core/GuidHash.h"
#include "Core/Types.h"

namespace Renderer {

    struct FLandscapeTileLod {
        float mInteriorLod{};
        Uint32 mBaseQuads{};
        Uint32 mMaxLod{};
        Core::TStaticArray<float, 4> mEdgeLods{}; // -X, +X, -Y, +Y

        Index_t GetMeshLod() const {
            // 실수 LOD는 0 이상이므로 정수 변환으로 메시 인덱스를 구합니다.
            return static_cast<Index_t>(mInteriorLod);
        }

        // 정수 LOD가 같아도 내부나 에지의 모핑이 바뀌면 그림자 깊이가 달라집니다.
        bool operator==(const FLandscapeTileLod&) const = default;
    };

    /**
     * @brief 그림자 캐스터 지형 컴포넌트가 마지막으로 그림자 깊이를 바꾼 LOD와 그때의 리비전입니다.
     */
    struct FLandscapeShadowState {
        FLandscapeTileLod mLod{};
        Core::FRevision mRevision{};
    };

    struct FLandscapeViewLods {
        Core::TMap<Core::FGuid, FLandscapeTileLod, Core::FGuidHash> mByComponent{};

        // 컴포넌트마다 LOD가 바뀔 때만 올라가는 그림자 리비전입니다. 지역광 타일은 자기 절두체에 든 지형의 리비전만 봅니다.
        const Core::TMap<Core::FGuid, FLandscapeShadowState, Core::FGuidHash>* mShadowStates{};

        const FLandscapeTileLod* Find(const Core::FGuid& ComponentId) const {
            const auto Entry{mByComponent.find(ComponentId)};
            return Entry != mByComponent.end() ? &Entry->second : nullptr;
        }
    };

}
