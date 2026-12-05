/**
 * @file Main.cpp
 * @brief 게임 런타임의 Windows 실행 진입점입니다.
 * @ingroup Game
 */

#include "Core/Types.h"
#include "FGameApplication.h"
#include "GameRuntime.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/FilePath.h"

#include <cwchar>
#include <shellapi.h>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/**
 * @brief 명령행을 해석하고 게임 애플리케이션을 실행합니다.
 * @details 기본 프로젝트는 실행 파일 옆의 Game.mproject이며, `--project <경로>`로 다른 프로젝트를 지정할 수 있습니다.
 * @return 정상 종료하면 0, COM 초기화·명령행 해석·게임 실행에 실패하면 1입니다.
 */
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    Core::ErrorHandler::Initialize();

    const HRESULT ComResult{CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)};

    if (FAILED(ComResult)) {
        return 1;
    }

    int ArgumentCount{};
    wchar_t** Arguments{CommandLineToArgvW(GetCommandLineW(), &ArgumentCount)};

    if (Arguments == nullptr) {
        CoUninitialize();

        return 1;
    }

    Game::FCaptureOptions Capture{};
    std::vector<std::wstring> Bake{};
    std::filesystem::path LightmapScene{};
    std::vector<wchar_t*> LaunchArguments{Arguments[0]};
    bool ValidArguments{true};

    for (int Index{1}; Index < ArgumentCount; ++Index) {
        const std::wstring_view Argument{Arguments[Index]};

        if (Index + 1 >= ArgumentCount) {
            ValidArguments = false;
            break;
        }

        if (Argument == L"--capture") {
            Capture.mDirectory = Arguments[++Index];
        } else if (Argument == L"--views") {
            Capture.mViewsFile = Arguments[++Index];
        } else if (Argument == L"--bake-landscape" && Index + 7 < ArgumentCount) {
            Bake.assign(Arguments + Index + 1, Arguments + Index + 8);
            Index += 7;
        } else if (Argument == L"--bake-lightmap") {
            LightmapScene = Arguments[++Index];
        } else if (Argument == L"--warmup") {
            Capture.mWarmupFrames = static_cast<Uint32>(std::wcstoul(Arguments[++Index], nullptr, 10));
        } else {
            LaunchArguments.push_back(Arguments[Index]);
            LaunchArguments.push_back(Arguments[++Index]);
        }
    }

    Game::FLaunchOptions Options{};
    const bool ValidOptions{ValidArguments && Game::ParseLaunchOptions(static_cast<int>(LaunchArguments.size()), LaunchArguments.data(), false, Options)};
    LocalFree(Arguments);

    int Result{1};

    if (ValidOptions) {
        Game::FGameApplication Application{};

        if (!LightmapScene.empty()) {
            Result = Application.BakeStaticLighting(Options.mProjectFile, LightmapScene);
        } else if (!Bake.empty()) {
            Result = Application.BakeLandscape(Options.mProjectFile, Bake[0], Bake[1], Core::FilePath::ToGenericUtf8(std::filesystem::path{Bake[2]}), std::stoi(Bake[3]), std::stoi(Bake[4]), std::stof(Bake[5]), std::stof(Bake[6]));
        } else {
            Application.SetCaptureOptions(std::move(Capture));
            Result = Application.Run(Options);
        }
    } else {
        Core::ErrorHandler::Report("Game", "Usage: MacawGame.exe [--project Project.mproject] [--connect host[:port]] [--capture OutDir [--views Views.txt] [--warmup Frames]] [--bake-lightmap Scene] [--bake-landscape SceneIn SceneOut Heightmap ComponentsX ComponentsY X Y]", Core::ErrorHandler::EErrorLevel::Error);
    }

    CoUninitialize();

    return Result;
}
