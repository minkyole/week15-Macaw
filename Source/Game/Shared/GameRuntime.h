#pragma once

#include "Engine/ENetMode.h"

#include <filesystem>

namespace Engine {
    class FProject;
    class UEngine;
}

namespace Game {
    std::filesystem::path ResolveProjectFile(int ArgumentCount, wchar_t* const* Arguments);
    void RegisterRuntimeTypes();
    bool LoadStartupWorld(Engine::UEngine& Engine, const Engine::FProject& Project, Engine::ENetMode NetMode, Core::FString& Error);
}
