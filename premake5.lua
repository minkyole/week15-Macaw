--[[!
@file premake5.lua
@brief 모듈 의존성과 UObject 코드 생성 단계를 반영해 Visual Studio 프로젝트를 생성합니다.
@details 모듈 의존성 및 문서용 설명은 별도 JSON 설정을 사용합니다.
@see ModuleDependencies.json
@see Docs/Modules.json
]]

--[[!
@brief 모듈별 리플렉션 생성 코드의 출력 폴더를 반환합니다.
@param[in] Module 생성 코드를 사용하는 모듈 이름입니다.
@return 작업 공간 기준 Intermediate 하위 경로입니다.
]]
local function GetGeneratedDirectory(Module)
    return "Intermediate/" .. (Module == "App" and "Macaw" or Module) .. "/Generated"
end

-- 헤더 툴은 엔진에 의존하지 않는 단독 실행 파일입니다. 각 모듈은 빌드 전에 이 툴로 자기 generated.h와 등록 코드를 만듭니다.
local HeaderTool = '"%{wks.location}/Binaries/%{cfg.buildcfg}/MacawHeaderTool.exe" "%{wks.location}."'

--[[!
@brief UObject 매크로를 사용하는 모듈에 헤더 툴 의존성과 빌드 전 생성 명령을 연결합니다.
@param[in] Module 생성할 모듈 이름입니다.
]]
local function UseHeaderTool(Module)
    dependson { "MacawHeaderTool" }
    prebuildcommands { HeaderTool .. " " .. Module }
end

workspace "Macaw"
    location "."
    configurations { "Debug", "Release", "ObjViewerDebug", "ObjViewerRelease", "ServerDebug", "ServerRelease" }
    platforms { "x64" }
    defaultplatform "x64"
    startproject "Macaw"
    system "windows"
    architecture "x86_64"

filter "configurations:*Debug"
    symbols "On"
    debugformat "c7"
    runtime "Debug"
    defines { "_DEBUG" }

filter "configurations:*Release"
    optimize "Speed"
    linktimeoptimization "On"
    runtime "Release"
    defines { "NDEBUG" }

filter {}

filter "configurations:ObjViewer*"
    defines { "MACAW_OBJ_VIEWER=1" }
filter {}

local Modules = json.decode(io.readfile("ModuleDependencies.json"))
local DesktopProjects = { Editor = true, Macaw = true, MacawGame = true, NativeIDE = true, Platform = true, Renderer = true, Shaders = true, TGL = true, Viewer = true }

--[[!
@brief 모듈과 공개 의존 모듈의 공개·생성 헤더 경로를 중복 없이 추가합니다.
@param[in] Name 포함 경로를 추가할 모듈 이름입니다.
@param[in,out] Visited 이미 처리한 모듈을 기록하는 이름 집합입니다.
]]
local function AddIncludes(Name, Visited)
    if Visited[Name] then
        return
    end
    Visited[Name] = true
    includedirs { "Source/" .. Name .. "/Public" }

    if Name == "Asset" then
        defines { "FBXSDK_SHARED" }
    end

    includedirs { GetGeneratedDirectory(Name) }

    for _, Dependency in ipairs(Modules[Name].Public) do
        AddIncludes(Dependency, Visited)
    end
end

--[[!
@brief C++20 모듈과 실행 파일에 공통 출력 경로·컴파일러·런타임 설정을 적용합니다.
@param[in] Name 프로젝트 이름입니다.
@param[in] Kind 정적 라이브러리 또는 실행 파일 등의 Premake 프로젝트 종류입니다.
]]
local function Configure(Name, Kind)
    project(Name)
        kind(Kind)
        language "C++"
        cppdialect "C++20"
        characterset "Unicode"
        systemversion "latest"
        staticruntime "Off"
        targetdir "Binaries/%{cfg.buildcfg}"
        objdir "Intermediate/%{prj.name}/%{cfg.buildcfg}"
        defines { "NOMINMAX", "WIN32_LEAN_AND_MEAN" }
        buildoptions { "/utf-8", "/Zc:preprocessor", "/permissive-" }
        multiprocessorcompile "On"
        warnings "Extra"

    if DesktopProjects[Name] then
        filter "configurations:Server*"
            excludefrombuild "On"
        filter {}
    else
        configmap { ServerDebug = "Debug", ServerRelease = "Release" }
    end
end

Configure("MacawHeaderTool", "ConsoleApp")
    files { "Source/Programs/MacawHeaderTool/**.h", "Source/Programs/MacawHeaderTool/**.cpp" }
    includedirs { "Source/Core/Public" }
    -- 빌드마다 모듈 수만큼 실행되므로 Debug 구성에서도 최적화합니다. 디버그 CRT로는 열 배 가까이 느립니다.
    optimize "Speed"
    runtime "Release"
    removedefines { "_DEBUG" }
    defines { "NDEBUG" }

--[[!
@var ModuleNames
@brief 정적 라이브러리와 리플렉션 코드를 생성할 모듈 목록입니다.
]]
local ModuleNames = { "Core", "CoreUObject", "Serialization", "Asset", "RenderCore", "PhysicsRuntime", "Engine", "Renderer", "Platform", "Viewer", "Editor" }

for _, Name in ipairs(ModuleNames) do
    Configure(Name, "StaticLib")
    files { "Source/" .. Name .. "/Public/**.h", "Source/" .. Name .. "/Private/**.h", "Source/" .. Name .. "/Private/**.cpp" }
    includedirs { "Source/" .. Name .. "/Private" }
    UseHeaderTool(Name)

    -- Core 타입은 CoreUObject가 등록하므로 Core에는 등록 소스가 없습니다.
    if Name ~= "Core" then
        files { GetGeneratedDirectory(Name) .. "/" .. Name .. "Reflection.cpp" }
    end

    local Visited = {}
    AddIncludes(Name, Visited)
    for _, Dependency in ipairs(Modules[Name].Private) do
        AddIncludes(Dependency, Visited)
    end
    links(Modules[Name].Public)
    links(Modules[Name].Private)

    if Name == "Asset" or Name == "Editor" then
        defines { "DIRECTX_TEX_IMPORT" }
    end

    if Name == "Editor" then
        includedirs { "Source/Game/Shared" }
        links { "GameRuntime" }
        local ImageEditor = "Source/Editor/ThirdParty/ImGuiImageEditor"
        local TextureInspector = "Source/Editor/ThirdParty/ImGuiTexInspect"
        files { ImageEditor .. "/**.h", ImageEditor .. "/addons/imguiyesaddons/imguiimageeditor.cpp", TextureInspector .. "/**.h", TextureInspector .. "/**.cpp" }
        filter ("files:" .. ImageEditor .. "/addons/imguiyesaddons/imguiimageeditor.cpp")
            defines { "IMGUIIMAGEEDITOR_ENABLE_NON_STB_PLUGINS" }
            warnings "Off"
        filter {}
    end

    if Name == "Platform" then
        links { "SDL3" }
    end

    if Name == "Engine" then
        includedirs { "vcpkg_installed/x64-windows/include/luajit" }
        defines { "SOL_ALL_SAFETIES_ON=1" }
        -- sol2 바인딩은 템플릿 인스턴스가 많아 기본 COFF 섹션 한도(65,279)를 넘습니다.
        buildoptions { "/bigobj" }
        filter "files:Source/Engine/Private/Landscape/FLandscapeHeightmapSource.cpp"
            defines { "DIRECTX_TEX_IMPORT" }
        filter {}
    end
end

Configure("Script", "StaticLib")
    local Bootstrap = "Source/Script/Private/Lua/Bootstrap.lua"
    local BootstrapDirectory = "$(IntDir)Lua"
    local BootstrapHeader = BootstrapDirectory .. "/LuaBootstrap.generated.h"
    files { "Source/Script/Public/**.h", "Source/Script/Private/**.cpp", Bootstrap }
    AddIncludes("Script", {})
    for _, Dependency in ipairs(Modules.Script.Private) do
        AddIncludes(Dependency, {})
    end
    links(Modules.Script.Private)
    includedirs { "vcpkg_installed/x64-windows/include/luajit", BootstrapDirectory }
    defines { "SOL_ALL_SAFETIES_ON=1" }

    filter ("files:" .. Bootstrap)
        buildmessage "Embedding Lua runtime bootstrap"
        buildcommands { 'powershell -NoProfile -ExecutionPolicy Bypass -File "%{wks.location}/Scripts/EmbedLuaBootstrap.ps1" -SourcePath "%{file.abspath}" -HeaderPath "' .. BootstrapHeader .. '"' }
        buildinputs { "Scripts/EmbedLuaBootstrap.ps1" }
        buildoutputs { BootstrapHeader }
    filter {}

Configure("NativeIDE", "StaticLib")
    files { "Source/NativeIDE/Public/**.h", "Source/NativeIDE/Private/**.h", "Source/NativeIDE/Private/**.cpp" }
    AddIncludes("NativeIDE", {})
    for _, Dependency in ipairs(Modules.NativeIDE.Private) do
        AddIncludes(Dependency, {})
    end
    links(Modules.NativeIDE.Private)

Configure("TGL", "StaticLib")
    files { "Source/TGL/Public/**.h", "Source/TGL/Private/**.h", "Source/TGL/Private/**.cpp" }
    AddIncludes("TGL", {})
    links { "imgui-node-editor" }

Configure("Shaders", "Utility")
    files { "Engine/Shaders/**.hlsl", "Engine/Shaders/**.hlsli" }
    vpaths { ["*"] = "Engine/Shaders" }
    filter "files:**"
        buildaction "None"
    filter {}

--[[!
@brief 런타임 실행 파일에 엔진·렌더러 모듈의 헤더와 링크 의존성을 연결합니다.
@param[in] Name 실행 파일 프로젝트 이름입니다.
@param[in] Kind Premake 실행 파일 종류입니다.
@param[in] Directory 실행 파일의 원본 소스 폴더입니다.
]]
local function ConfigureRuntimeExecutable(Name, Kind, Directory)
    Configure(Name, Kind)
    files { Directory .. "/**.h", Directory .. "/**.cpp" }
    includedirs { Directory }

    for _, Module in ipairs({ "Engine", "Renderer", "Platform", "PhysicsRuntime" }) do
        AddIncludes(Module, {})
    end

    links { "Engine", "Renderer", "Platform", "Asset", "Serialization", "RenderCore", "PhysicsRuntime", "CoreUObject", "Core", "lua51", "d3d11", "dxgi", "d3dcompiler", "bcrypt", "user32", "gdi32", "dwmapi", "imm32", "ole32", "windowscodecs", "comdlg32", "shell32" }
    links { "SDL3" }
    postbuildcommands { 'powershell -NoProfile -ExecutionPolicy Bypass -File "%{wks.location}/Scripts/StageGamepadRuntime.ps1" -RuntimeDirectory "%{cfg.targetdir}" -WorkspaceRoot "%{wks.location}." -Configuration "%{cfg.buildcfg}"' }
    debugdir "%{wks.location}"
end

Configure("GameRuntime", "StaticLib")
    files { "Source/Game/Shared/**.h", "Source/Game/Shared/**.cpp" }
    files { GetGeneratedDirectory("Game") .. "/GameReflection.cpp" }
    includedirs { "Source/Game/Shared", GetGeneratedDirectory("Game") }
    AddIncludes("Engine", {})
    UseHeaderTool("Game")
    links { "Engine" }

ConfigureRuntimeExecutable("MacawGame", "WindowedApp", "Source/Game")
    removefiles { "Source/Game/Shared/**" }
    includedirs { "Source/Game/Shared", GetGeneratedDirectory("Game") }
    AddIncludes("Serialization", {})
    links { "GameRuntime", "ws2_32", "winhttp" }
    targetdir "Binaries/%{cfg.buildcfg}/GameRuntime"
    files { "Source/App/**.rc", "Macaw.ico" }
    resincludedirs { "." }
    postbuildcommands { 'powershell -NoProfile -ExecutionPolicy Bypass -File "%{wks.location}/Scripts/StageRuntimeContent.ps1" -RuntimeDirectory "%{cfg.targetdir}" -WorkspaceRoot "%{wks.location}."' }
    postbuildcommands { 'powershell -NoProfile -ExecutionPolicy Bypass -File "%{wks.location}/Scripts/StageGameRuntime.ps1" -RuntimeDirectory "%{cfg.targetdir}" -RedistDirectory "$(VCToolsRedistInstallDir)." -Configuration "%{cfg.buildcfg}"' }

Configure("MacawServer", "ConsoleApp")
    files { "Source/Server/**.h", "Source/Server/**.cpp" }
    includedirs { "Source/Game/Shared" }
    AddIncludes("Engine", {})
    links { "GameRuntime", "Engine", "Asset", "Serialization", "RenderCore", "PhysicsRuntime", "CoreUObject", "Core", "lua51", "bcrypt", "ole32", "windowscodecs", "ws2_32" }
    targetdir "Binaries/%{cfg.buildcfg}/ServerRuntime"
    debugdir "%{wks.location}"
    postbuildcommands { 'powershell -NoProfile -ExecutionPolicy Bypass -File "%{wks.location}/Scripts/StageRuntimeContent.ps1" -RuntimeDirectory "%{cfg.targetdir}" -WorkspaceRoot "%{wks.location}." -SkipShaders' }
    postbuildcommands { 'powershell -NoProfile -ExecutionPolicy Bypass -File "%{wks.location}/Scripts/StageGameRuntime.ps1" -RuntimeDirectory "%{cfg.targetdir}" -RedistDirectory "$(VCToolsRedistInstallDir)." -Configuration "%{cfg.buildcfg}"' }

ConfigureRuntimeExecutable("Macaw", "WindowedApp", "Source/App")
    -- 앱 등록 코드는 모든 모듈의 등록 헤더를 포함합니다.
    for _, Module in ipairs(ModuleNames) do
        AddIncludes(Module, {})
    end

    files { GetGeneratedDirectory("App") .. "/AppReflection.cpp" }
    includedirs { GetGeneratedDirectory("App") }
    UseHeaderTool("App")
    links { "Editor", "GameRuntime", "oleaut32", "ws2_32" }
    dependson { "MacawGame", "MacawServer" }
    files { "Source/App/**.rc", "Resources/Editor.rc", "Macaw.ico" }
    resincludedirs { "." }
    postbuildcommands { 'powershell -NoProfile -ExecutionPolicy Bypass -File "%{wks.location}/Scripts/StageRuntimeContent.ps1" -RuntimeDirectory "%{cfg.targetdir}" -WorkspaceRoot "%{wks.location}." -IncludeTemplates' }
    postbuildcommands { 'powershell -NoProfile -ExecutionPolicy Bypass -File "%{wks.location}/Scripts/StageLanguageServers.ps1" -RuntimeDirectory "%{cfg.targetdir}" -WorkspaceRoot "%{wks.location}."' }
