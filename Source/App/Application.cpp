/**
 * @file Application.cpp
 * @brief 플랫폼, 렌더러와 에디터를 연결하는 애플리케이션 수명을 관리합니다.
 * @ingroup App
 */

#include "Application.h"
#include "AppReflection.h"
#include "CoreUObject/UObject.h"
#include "Core/Base/ErrorHandler.h"
#include "Core/FilePath.h"
#include "Core/LoadingStatus.h"
#include "Core/Log/Log.h"
#include "Core/Memory.h"
#include "Core/Stats.h"
#include "Editor/FProjectBrowser.h"
#include "Editor/FPlayInEditorSession.h"
#include "Platform/SplashWindow.h"
#include "RenderCore/Shader/UShader.h"
#include "Core/Types.h"

#include <chrono>

using namespace std::chrono_literals;

namespace App {

    DEFINE_LOG_CATEGORY_STATIC(LogApplication, Log, All);

    /**
     * @brief FApplication의 초기 상태와 전달받은 의존성을 구성합니다.
     */
    App::FApplication::FApplication() {
        App::ReflectionModules::RegisterAppTypes();
    }

    /**
     * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
     */
    App::FApplication::~FApplication() {
        Shutdown();
    }

    /**
     * @brief 창과 렌더러·에디터를 초기화하고 종료 요청까지 프레임 루프를 실행합니다.
     */
    int App::FApplication::Run() {
        if (!mPlatform.Create(L"Macaw", 1440, 900, false)) {
            Core::ErrorHandler::Fatal("Application", "Window creation failed");
        }

        MACAW_LOG(LogApplication, Log, "Editor window created ({}x{}).", mPlatform.GetWidth(), mPlatform.GetHeight());

        Core::TStaticArray<wchar_t, 32768> Executable{};
        const DWORD Length{GetModuleFileNameW(nullptr, Executable.data(), static_cast<DWORD>(Executable.size()))};

        if (Length == 0 || Length >= Executable.size()) {
            MACAW_LOG(LogApplication, Error, "Cannot locate the executable directory for project templates.");
            Core::ErrorHandler::Fatal("Application", "Cannot locate the project templates");
        }

        mTemplatesDirectory = std::filesystem::path{Executable.data()}.parent_path() / "Templates";
        mTemplateDirectory = mTemplatesDirectory / "Project";

        if (!BrowseProjects({}, false)) {
            Shutdown();

            return 0;
        }

        while (mPlatform.PumpMessages() && !mEngine.WantsExit()) {
            if (mPlatform.IsMinimized() && !mEngine.GetPlaySession()->IsPlayingInNewWindow() && !mEngine.GetPlaySession()->IsListenServerActive()) {
                mEngine.GetPlaySession()->UpdateMultiplayer();
                mPlatform.WaitForMessages(static_cast<Uint32>((16ms).count()));

                continue;
            }

            {
                const Core::FScopedStatFrame StatFrame{};

                if (mEngine.TickFrame(mTimer.Tick())) {
                    mRenderer.Present();
                }
            }

            if (mBrowseProjects) {
                const std::filesystem::path Requested{std::move(mPendingProject)};

                mPendingProject.clear();
                mBrowseProjects = false;

                if (!mPlatform.BeginPresentation()) {
                    break;
                }

                mEngine.Shutdown();
                mRenderer.Shutdown();
                mEngine.SetProject(nullptr);
                mProject.reset();

                if (!BrowseProjects(Requested, mCreateProject)) {
                    break;
                }
            }
        }

        Shutdown();
        Core::ErrorHandler::Report(Core::FMemory::GetStats().mHeapBytes != 0, "Application", "UObject allocations remain after application shutdown", Core::ErrorHandler::EErrorLevel::Critical);

        return 0;
    }

    /**
     * @brief 종속 객체를 역순으로 정리하고 여러 번 호출해도 안전한 종료 상태로 만듭니다.
     */
    void App::FApplication::Shutdown() {
        mEngine.Shutdown();
        mRenderer.Shutdown();
        mEngine.SetProject(nullptr);
        mProject.reset();
        RenderCore::UShader::ReleaseBuiltins();
        mPlatform.Shutdown();
    }

    /**
     * @brief 프로젝트 선택 화면을 반복 표시하고 선택한 프로젝트를 엽니다.
     */
    bool App::FApplication::BrowseProjects(std::filesystem::path Path, bool Create) {
        Editor::FProjectBrowser Browser{};
        Core::FString Error{};

        while (mPlatform.IsRunning() && Browser.Show(mPlatform, mRenderer, Path, Create, mTemplatesDirectory, mTemplateDirectory, Error)) {
            if (OpenProject(Path, Create, Error)) {
                return true;
            }
        }

        return false;
    }

    /**
     * @brief 메인 창 대신 스플래시 창을 띄운 채 프로젝트를 불러오고, 끝나면 메인 창을 다시 표시합니다.
     */
    bool App::FApplication::OpenProject(const std::filesystem::path& Path, bool Create, Core::FString& Error) {
        Platform::FSplashWindow Splash{};

        Splash.Show(mPlatform.GetWindowHandle(), Path.stem().wstring(), Path.parent_path());

        if (!mPlatform.BeginPresentation()) {
            Error = "Cannot hide the editor window during project loading.";
            MACAW_LOG(LogApplication, Error, "Cannot start loading project '{}'. {}", Core::FilePath::ToGenericUtf8(Path), Error);
            Splash.Close();

            return false;
        }

        Core::LoadingStatus::SetSink(&Splash);

        const bool Loaded{LoadProject(Path, Create, Error)};
        bool FrameReady{};

        if (Loaded) {
            mPlatform.SetMinimumClientSize(0, 0);
            mPlatform.Maximize();

            if (mPlatform.PumpMessages() && !mPlatform.IsMinimized() && !mEngine.WantsExit()) {
                FrameReady = mPlatform.RevealAfterFrame([this, &Splash]() {
                    const Core::FScopedStatFrame StatFrame{};

                    if (!mEngine.TickFrame(mTimer.Tick()) || !mRenderer.PresentFrame()) {
                        return false;
                    }

                    Splash.Finish();

                    return true;
                });
            }

            if (!FrameReady) {
                Error = "Cannot prepare the first editor frame.";
                MACAW_LOG(LogApplication, Error, "Cannot present the first editor frame for project '{}'.", Core::FilePath::ToGenericUtf8(Path));
                mEngine.Shutdown();
                mRenderer.Shutdown();
                mEngine.SetProject(nullptr);
                mProject.reset();
            }
        }

        Core::LoadingStatus::SetSink(nullptr);
        Splash.Close();

        if (FrameReady) {
            mPlatform.Activate();
            MACAW_LOG(LogApplication, Log, "Project '{}' is ready in the editor.", Core::FilePath::ToGenericUtf8(Path));
        }

        mTimer.Tick();

        return FrameReady;
    }

    /**
     * @brief 현재 실행을 정리하고 프로젝트를 생성하거나 열어 시작 장면을 연결합니다.
     */
    bool App::FApplication::LoadProject(const std::filesystem::path& Path, bool Create, Core::FString& Error) {
        Core::LoadingStatus::BeginStage(Create ? "Creating project from template..." : "Opening project...", 0.0f);
        MACAW_LOG(LogApplication, Log, "{} project '{}'.", Create ? "Creating" : "Opening", Core::FilePath::ToGenericUtf8(Path));

        auto Project{std::make_unique<Engine::FProject>()};

        if (!(Create ? Project->Create(Path, mTemplateDirectory, Error) : Project->Open(Path, Error))) {
            MACAW_LOG(LogApplication, Error, "Cannot {} project '{}'. {}", Create ? "create" : "open", Core::FilePath::ToGenericUtf8(Path), Error);

            return false;
        }

        mEngine.Shutdown();
        mRenderer.Shutdown();
        mProject = std::move(Project);
        mEngine.SetProject(mProject.get());
        mRenderer.SetProjectPaths(*mProject->GetAssets(), mProject->GetShaderCachePath(), mProject->UsesForwardShading());

        const bool RendererReady{mRenderer.Initialize(mPlatform.GetWindowHandle(), mPlatform.GetWidth(), mPlatform.GetHeight())};

        Core::LoadingStatus::BeginStage("Initializing editor...", 0.72f);

        if (!RendererReady || !mEngine.InitializeEditor(&mRenderer, &mPlatform)) {
            Core::ErrorHandler::Fatal("Project", "Cannot initialize the project editor");
        }

        mEngine.GetEditorContext()->SetProjectRequestHandler([this](const std::filesystem::path& Requested, bool CreateRequested) {
            mPendingProject = Requested;
            mCreateProject = CreateRequested;
            mBrowseProjects = true;
        });

        const std::u8string Name{reinterpret_cast<const char8_t*>(mProject->GetName().data()), mProject->GetName().size()};
        const std::wstring Title{L"Macaw - " + std::filesystem::path{Name}.wstring()};

        mPlatform.SetTitle(Title);
        Editor::FProjectBrowser::RememberProject(mProject->GetFilePath());
        mTimer.Tick();

        return true;
    }

}
