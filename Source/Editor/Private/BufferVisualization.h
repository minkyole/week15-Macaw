/**
 * @file BufferVisualization.h
 * @brief 버퍼 시각화 메뉴의 모드와 표시 이름 대응을 정의합니다.
 * @ingroup Editor
 */

#pragma once

#include "Engine/EViewMode.h"
#include "Core/Types.h"

/**
 * @brief 버퍼 시각화 메뉴의 렌더 모드와 표시 이름 대응입니다.
 */
namespace Editor::BufferVisualization {

    /**
     * @brief 버퍼 시각화 메뉴에 표시할 렌더 모드 목록입니다.
     */
    inline constexpr Core::TStaticArray<Engine::EViewMode, 15> Modes{
        Engine::EViewMode::Lit_Phong,
        Engine::EViewMode::BaseColor,
        Engine::EViewMode::WorldNormal,
        Engine::EViewMode::Specular,
        Engine::EViewMode::Emissive,
        Engine::EViewMode::AmbientColor,
        Engine::EViewMode::AmbientOcclusion,
        Engine::EViewMode::Reflection,
        Engine::EViewMode::BaseColorAlpha,
        Engine::EViewMode::Shininess,
        Engine::EViewMode::ReceiveShadows,
        Engine::EViewMode::SceneDepth,
        Engine::EViewMode::SceneStencil,
        Engine::EViewMode::DepthOfFieldWeights,
		Engine::EViewMode::WorldPartitionCells
    };

    /**
     * @brief 시각화 모드와 같은 순서로 배치한 메뉴 표시 이름입니다.
     */
    inline constexpr Core::TStaticArray<const char*, Modes.size()> Names{
        "Scene Color",
        "Base Color",
        "World Normal",
        "Specular",
        "Emissive",
        "Ambient Color",
        "Ambient Occlusion",
        "Reflection",
        "Base Color Alpha",
        "Shininess",
        "Receive Shadows",
        "Scene Depth",
        "Scene Stencil",
        "Depth of Field Weights",
		"World Partition Cells"
    };

}
