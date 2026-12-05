#include "FVersionControlPanel.h"
#include "Core/FilePath.h"
#include "Platform/WindowResources.h"
#include <Windows.h>
#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <memory>
#include <ranges>
#include <string_view>

using namespace Editor;

namespace {
    using FJson = rapidjson::Value;

    struct FCloseHandle {
        void operator()(void* Handle) const;
    };

    using FHandle = std::unique_ptr<void, FCloseHandle>;

    void FCloseHandle::operator()(void* Handle) const {
        CloseHandle(Handle);
    }

    const FJson& Field(const FJson& Object, const char* Name) {
        static const FJson Empty{};
        if (Object.IsObject()) {
            const auto Found{Object.FindMember(Name)};
            if (Found != Object.MemberEnd()) {
                return Found->value;
            }
        }

        return Empty;
    }

    const char* Text(const FJson& Object, const char* Name) {
        const auto& Value{Field(Object, Name)};

        return Value.IsString() ? Value.GetString() : "";
    }

    bool Flag(const FJson& Object, const char* Name) {
        const auto& Value{Field(Object, Name)};

        return Value.IsBool() && Value.GetBool();
    }

    bool AnyChange(const FJson& Snapshot, const char* Name) {
        const auto& Changes{Field(Snapshot, "Changes")};

        return Changes.IsArray() && std::ranges::any_of(Changes.GetArray(), [Name](const FJson& Item) {
            return Flag(Item, Name);
        });
    }

    std::filesystem::path FindPython() {
        const DWORD Capacity{GetEnvironmentVariableW(L"PATH", nullptr, 0)};
        std::wstring Paths{};
        Paths.resize(Capacity);
        if (Capacity == 0 || GetEnvironmentVariableW(L"PATH", Paths.data(), Capacity) != Capacity - 1) {
            return {};
        }
        Paths.pop_back();

        for (const auto Part : Paths | std::views::split(L';')) {
            std::wstring_view Directory{Part.begin(), Part.end()};
            if (Directory.size() > 1 && Directory.front() == L'"' && Directory.back() == L'"') {
                Directory = Directory.substr(1, Directory.size() - 2);
            }
            const std::filesystem::path Root{Directory};
            if (!Root.is_absolute()) {
                continue;
            }
            const auto Candidate{Root / "python.exe"};
            const DWORD Attributes{GetFileAttributesW(Candidate.c_str())};
            if (Attributes != INVALID_FILE_ATTRIBUTES && !(Attributes & FILE_ATTRIBUTE_DIRECTORY)) {
                return Candidate;
            }
        }

        return {};
    }

    void AppendArgument(std::wstring& Command, std::wstring_view Argument) {
        if (!Command.empty()) {
            Command += L' ';
        }
        Command += L'"';
        size_t Slashes{};
        for (const wchar_t Character : Argument) {
            if (Character == L'\\') {
                ++Slashes;
                continue;
            }
            Command.append(Character == L'"' ? Slashes * 2 + 1 : Slashes, L'\\');
            Command += Character;
            Slashes = 0;
        }
        Command.append(Slashes * 2, L'\\');
        Command += L'"';
    }

    std::string RunOperation(const std::filesystem::path& Directory, const std::string& Action, const std::string& Argument, const std::string& Store) {
        const auto Python{FindPython()};
        if (Python.empty()) {
            return "Install Python 3.11 or later and add python.exe to PATH.";
        }
        const HMODULE Module{GetModuleHandleW(nullptr)};
        const HRSRC Resource{FindResourceW(Module, MAKEINTRESOURCEW(MacawEditorVersionControlResource), RT_RCDATA)};
        const HGLOBAL Data{Resource == nullptr ? nullptr : LoadResource(Module, Resource)};
        const auto* const Script{Data == nullptr ? nullptr : static_cast<const char*>(LockResource(Data))};
        if (Script == nullptr) {
            return "The editor version control resource is missing.";
        }

        std::wstring Command{};
        AppendArgument(Command, Python.native());
        AppendArgument(Command, L"-X");
        AppendArgument(Command, L"utf8");
        AppendArgument(Command, L"-c");
        AppendArgument(Command, Core::FilePath::FromUtf8(std::string_view{Script, SizeofResource(Module, Resource)}).native());
        for (const auto* Value : {&Action, &Argument, &Store}) {
            AppendArgument(Command, Core::FilePath::FromUtf8(*Value).native());
        }

        SECURITY_ATTRIBUTES Attributes{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        const HANDLE Null{CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Attributes, OPEN_EXISTING, 0, nullptr)};
        if (Null == INVALID_HANDLE_VALUE) {
            return "Could not open process input.";
        }
        const FHandle Input{Null};
        HANDLE Read{};
        HANDLE Write{};
        if (!CreatePipe(&Read, &Write, &Attributes, 0)) {
            return "Could not open process output.";
        }
        const FHandle Reader{Read};
        FHandle Writer{Write};
        if (!SetHandleInformation(Reader.get(), HANDLE_FLAG_INHERIT, 0)) {
            return "Could not configure process output.";
        }

        SIZE_T Size{};
        InitializeProcThreadAttributeList(nullptr, 1, 0, &Size);
        const auto Storage{std::make_unique<std::byte[]>(Size)};
        auto* const List{reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(Storage.get())};
        if (!InitializeProcThreadAttributeList(List, 1, 0, &Size)) {
            return "Could not initialize process attributes.";
        }

        std::array<HANDLE, 2> Handles{Input.get(), Writer.get()};
        STARTUPINFOEXW Startup{};
        Startup.StartupInfo.cb = sizeof(Startup);
        Startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        Startup.StartupInfo.hStdInput = Input.get();
        Startup.StartupInfo.hStdOutput = Writer.get();
        Startup.StartupInfo.hStdError = Writer.get();
        Startup.lpAttributeList = List;
        PROCESS_INFORMATION Process{};
        const bool Started{UpdateProcThreadAttribute(List, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, Handles.data(), sizeof(Handles), nullptr, nullptr) && CreateProcessW(Python.c_str(), Command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, Directory.c_str(), &Startup.StartupInfo, &Process)};
        const DWORD Error{Started ? ERROR_SUCCESS : GetLastError()};
        DeleteProcThreadAttributeList(List);
        if (!Started) {
            return std::format("Could not start Python (Win32 error {}).", Error);
        }

        const FHandle ProcessHandle{Process.hProcess};
        CloseHandle(Process.hThread);
        Writer.reset();
        std::array<char, 8192> Buffer{};
        std::string Output{};
        DWORD Count{};
        bool Truncated{};
        constexpr size_t Capacity{8 * 1024 * 1024};
        while (ReadFile(Reader.get(), Buffer.data(), static_cast<DWORD>(Buffer.size()), &Count, nullptr) && Count != 0) {
            const size_t Append{std::min<size_t>(Count, Capacity - Output.size())};
            Output.append(Buffer.data(), Append);
            Truncated |= Append != Count;
        }
        WaitForSingleObject(ProcessHandle.get(), INFINITE);

        return Truncated ? "Version control output exceeded 8 MiB." : std::move(Output);
    }

    void InputRow(const char* Label, const char* Id, char* Buffer, size_t Capacity) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(Label);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputText(Id, Buffer, Capacity);
    }

    bool Button(const char* Label, bool Enabled = true) {
        ImGui::BeginDisabled(!Enabled);
        const bool Pressed{ImGui::Button(Label)};
        ImGui::EndDisabled();

        return Pressed;
    }
}

FVersionControlPanel::FVersionControlPanel() {
    constexpr std::string_view DefaultStore{"macaw-drive:"};
    std::ranges::copy(DefaultStore, mStore.begin());
}

void FVersionControlPanel::Open() {
    mOpen = true;
    mOpening = true;
}

bool FVersionControlPanel::IsOpen() const {
    return mOpen;
}

bool FVersionControlPanel::IsBusy() const {
    return mOperation.valid();
}

void FVersionControlPanel::Start(const std::filesystem::path& Directory, const char* Action, std::string Argument) {
    if (IsBusy()) {
        return;
    }
    mMessage.clear();
    mDiff.clear();
    mAction = Action;
    if (mAction == "PublishTree") {
        mPublishStarted = std::filesystem::file_time_type::clock::now();
    }
    try {
        mOperation = std::async(std::launch::async, [Directory, Command = mAction, Argument = std::move(Argument), Store = std::string{mStore.data()}]() {
            return RunOperation(Directory, Command, Argument, Store);
        });
    } catch (const std::exception& Error) {
        mFailed = true;
        mMessage = Error.what();
    }
}

void FVersionControlPanel::Finish() {
    if (!IsBusy() || mOperation.wait_for(std::chrono::seconds{0}) != std::future_status::ready) {
        return;
    }

    try {
        const auto Output{mOperation.get()};
        rapidjson::Document State{};
        if (State.Parse(Output.data(), Output.size()).HasParseError() || !State.IsObject()) {
            mFailed = true;
            mMessage = Output.empty() ? "Version control did not return a response." : Output.substr(0, 4096);
            return;
        }
        mFailed = Flag(State, "Failed") || *Text(State, "Error") != '\0';
        mMessage = Text(State, "Message");
        mReloadNeeded |= Flag(State, "FilesChanged");
        if (mAction == "Diff" || mAction == "DiffStaged") {
            mDiff = Text(State, "Diff");
            if (mDiff.empty()) {
                mDiff = Text(State, "Error");
            }
            return;
        }
        if (mAction == "Commit" && !mFailed) {
            mCommitText.fill('\0');
        }
        if (mAction == "CreateBranch" && !mFailed) {
            mBranchName.fill('\0');
        }
        if (mAction == "PlanAssets" && !mFailed && !mMessage.empty() && !mMessage.starts_with("0 assets (")) {
            Confirm("PublishTree", mPlannedFolder, mMessage + "\n\nPublish these assets to the configured store?");
        }
        mSnapshot.Swap(State);
    } catch (const std::exception& Error) {
        mFailed = true;
        mMessage = Error.what();
    }
}

bool FVersionControlPanel::Draw(const std::filesystem::path& Directory, const std::filesystem::path& ContentRoot, const std::filesystem::path& SelectedAsset, bool CanWrite) {
    if (mOpening) {
        mOpening = false;
        ImGui::OpenPopup("Project Version Control");
        Start(Directory, "Refresh");
    }
    Finish();
    const auto Size{ImGui::GetMainViewport()->WorkSize};
    ImGui::SetNextWindowSize(ImVec2{std::min(880.0f, Size.x * 0.93f), std::min(650.0f, Size.y * 0.91f)}, ImGuiCond_FirstUseEver);
    if (!ImGui::BeginPopupModal("Project Version Control", IsBusy() ? nullptr : &mOpen)) {
        return false;
    }

    const char* const Root{Text(mSnapshot, "Root")};
    const char* const Error{Text(mSnapshot, "Error")};
    if (*Root) {
        ImGui::TextUnformatted(Root);
        ImGui::Text("Branch  %s", Text(mSnapshot, "Branch"));
        if (*Text(mSnapshot, "Upstream")) {
            ImGui::SameLine();
            ImGui::TextDisabled("Upstream  %s", Text(mSnapshot, "Upstream"));
        }
    }

    if (Button("Refresh", !IsBusy())) {
        Start(Directory, "Refresh");
    }
    ImGui::SameLine();
    if (Button("Close", !IsBusy())) {
        mOpen = false;
        ImGui::CloseCurrentPopup();
    }
    bool Reload{};
    if (mReloadNeeded) {
        ImGui::SameLine();
        Reload = Button("Reload Project", !IsBusy() && CanWrite && !AnyChange(mSnapshot, "Conflict"));
        if (Reload) {
            mOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::TextDisabled("Reload to read the updated files into the editor.");
    }
    if (IsBusy()) {
        ImGui::TextDisabled("Version control operation in progress...");
        if (mAction == "PublishTree" && *Root) {
            const auto Progress{Core::FilePath::FromUtf8(Root) / ".macaw-assets/PublishProgress.txt"};
            std::error_code TimeError{};
            const auto Modified{std::filesystem::last_write_time(Progress, TimeError)};
            if (!TimeError && Modified >= mPublishStarted) {
                std::ifstream Input{Progress, std::ios::binary};
                std::string Current{};
                if (std::getline(Input, Current)) {
                    ImGui::TextWrapped("%s", Current.c_str());
                }
            }
        }
    } else if (*Error) {
        ImGui::TextWrapped("%s", Error);
        if (Flag(mSnapshot, "CanInit") && Button("Initialize Git", CanWrite)) {
            Confirm("Initialize", {}, "Create a Git repository for the open project?");
        }
    } else if (!mMessage.empty()) {
        if (mFailed) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0f, 0.48f, 0.4f, 1.0f});
        }
        ImGui::BeginChild("OperationOutput", ImVec2{0.0f, std::min(70.0f, ImGui::CalcTextSize(mMessage.c_str()).y + 12.0f)}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::TextUnformatted(mMessage.c_str());
        ImGui::EndChild();
        if (mFailed) {
            ImGui::PopStyleColor();
        }
    }
    if (!CanWrite) {
        ImGui::TextDisabled("Save open edits and stop Play to change this repository.");
    }

    if (*Root && !*Error && ImGui::BeginTabBar("SourceControl")) {
        if (ImGui::BeginTabItem("Changes")) {
            DrawChanges(Directory, CanWrite);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Branches")) {
            DrawBranches(Directory, CanWrite);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("History")) {
            ImGui::BeginChild("History", ImVec2{0.0f, 0.0f}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
            ImGui::TextUnformatted(*Text(mSnapshot, "History") ? Text(mSnapshot, "History") : "No commits");
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (Flag(mSnapshot, "HasDriveTool") && ImGui::BeginTabItem("Drive Assets")) {
            DrawAssets(Directory, ContentRoot, SelectedAsset, CanWrite);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    DrawConfirmation(Directory, CanWrite);
    ImGui::EndPopup();

    return Reload;
}

void FVersionControlPanel::DrawChanges(const std::filesystem::path& Directory, bool CanWrite) {
    const auto& Changes{Field(mSnapshot, "Changes")};
    const bool Merging{Flag(mSnapshot, "Merging")};
    const bool Conflicts{AnyChange(mSnapshot, "Conflict")};
    if (Merging) {
        ImGui::TextUnformatted(Conflicts ? "Resolve all conflicts before committing the merge." : "Merge ready to commit.");
    }
    if (Changes.IsArray() && ImGui::BeginTable("Changes", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY, ImVec2{0.0f, 9.0f * ImGui::GetTextLineHeightWithSpacing()})) {
        ImGui::TableSetupColumn("Path", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Index / Worktree", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();
        ImGuiListClipper Clipper{};
        Clipper.Begin(static_cast<int>(Changes.Size()));
        while (Clipper.Step()) {
            for (int Index{Clipper.DisplayStart}; Index < Clipper.DisplayEnd; ++Index) {
                const auto& Entry{Changes[static_cast<rapidjson::SizeType>(Index)]};
                const char* const Path{Text(Entry, "Path")};
                ImGui::PushID(Index);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::Selectable(Path, mSelectedFile == Path, ImGuiSelectableFlags_SpanAllColumns)) {
                    mSelectedFile = Path;
                    mDiff.clear();
                }
                ImGui::TableNextColumn();
                ImGui::Text("%s%s", Text(Entry, "Code"), Flag(Entry, "Conflict") ? "  Conflict" : "");
                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }

    const bool WriteNow{CanWrite && !IsBusy()};
    if (Changes.IsArray() && !mSelectedFile.empty()) {
        const auto Entries{Changes.GetArray()};
        const auto Item{std::ranges::find_if(Entries, [this](const FJson& Entry) {
            return mSelectedFile == Text(Entry, "Path");
        })};
        if (Item != Entries.end()) {
            const bool Conflict{Flag(*Item, "Conflict")};
            const std::string_view Code{Text(*Item, "Code")};
            if (Conflict) {
                if (Button("Use Current", WriteNow)) {
                    Confirm("ResolveOurs", mSelectedFile, "Replace the working file with Git's current side and stage it?");
                }
                ImGui::SameLine();
                if (Button("Use Incoming", WriteNow)) {
                    Confirm("ResolveTheirs", mSelectedFile, "Replace the working file with Git's incoming side and stage it?");
                }
                ImGui::SameLine();
                if (Button("Mark Resolved", WriteNow)) {
                    Start(Directory, "ResolveWorking", mSelectedFile);
                }
            } else {
                if (Button("Stage", WriteNow && Code.size() == 2 && Code[1] != ' ')) {
                    Start(Directory, "Stage", mSelectedFile);
                }
                ImGui::SameLine();
                if (Button("Unstage", WriteNow && Flag(*Item, "Staged"))) {
                    Start(Directory, "Unstage", mSelectedFile);
                }
            }
            ImGui::SameLine();
            if (Button("Working Diff", !IsBusy() && Code != "??")) {
                Start(Directory, "Diff", mSelectedFile);
            }
            ImGui::SameLine();
            if (Button("Staged Diff", !IsBusy() && Flag(*Item, "Staged"))) {
                Start(Directory, "DiffStaged", mSelectedFile);
            }
            ImGui::SameLine();
            if (Button("Copy Path")) {
                const auto Path{Core::FilePath::FromUtf8(Text(mSnapshot, "Root")) / Core::FilePath::FromUtf8(mSelectedFile)};
                ImGui::SetClipboardText(Core::FilePath::ToUtf8(Path).c_str());
            }
        }
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Message");
    ImGui::SameLine();
    ImGui::InputTextMultiline("##CommitMessage", mCommitText.data(), mCommitText.size(), ImVec2{-1.0f, 56.0f});
    const bool HasMessage{std::string_view{mCommitText.data()}.find_first_not_of(" \r\n\t") != std::string_view::npos};
    if (Button(Merging ? "Commit Merge" : "Commit Staged", WriteNow && HasMessage && !Conflicts && (Merging || AnyChange(mSnapshot, "Staged")))) {
        Start(Directory, "Commit", mCommitText.data());
    }
    if (Merging) {
        ImGui::SameLine();
        if (Button("Abort Merge", WriteNow)) {
            Confirm("Abort", {}, "Discard conflict resolution work and abort the merge?");
        }
    }
    if (!mDiff.empty()) {
        ImGui::BeginChild("Diff", ImVec2{0.0f, 0.0f}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::TextUnformatted(mDiff.c_str());
        ImGui::EndChild();
    }
}

void FVersionControlPanel::DrawBranches(const std::filesystem::path& Directory, bool CanWrite) {
    const auto& Branches{Field(mSnapshot, "Branches")};
    const std::string Current{"refs/heads/" + std::string{Text(mSnapshot, "Branch")}};
    bool Selected{};
    ImGui::BeginChild("Branches", ImVec2{0.0f, 9.0f * ImGui::GetTextLineHeightWithSpacing()}, ImGuiChildFlags_Borders);
    if (Branches.IsArray()) {
        for (const auto& Entry : Branches.GetArray()) {
            const std::string_view Ref{Entry.GetString()};
            const bool Local{Ref.starts_with("refs/heads/")};
            const std::string Label{std::string{Ref.substr(Local ? 11 : 13)} + (Local ? "" : " (remote)") + (Ref == Current ? "  [current]" : "") + "##" + Entry.GetString()};
            if (ImGui::Selectable(Label.c_str(), Ref == mSelectedBranch)) {
                mSelectedBranch = Ref;
            }
            Selected |= Ref != Current && Ref == mSelectedBranch;
        }
    }
    ImGui::EndChild();

    const bool WriteNow{CanWrite && !IsBusy() && !Flag(mSnapshot, "Merging") && !AnyChange(mSnapshot, "Conflict")};
    if (Button("Switch", WriteNow && Selected)) {
        Start(Directory, "SwitchBranch", mSelectedBranch);
    }
    ImGui::SameLine();
    if (Button("Merge Into Current", WriteNow && Selected)) {
        Confirm("Merge", mSelectedBranch, "Merge the selected branch into the current branch?");
    }
    InputRow("Branch Name", "##NewBranch", mBranchName.data(), mBranchName.size());
    if (Button("Create and Switch", WriteNow && mBranchName.front() != '\0')) {
        Start(Directory, "CreateBranch", mBranchName.data());
    }
    ImGui::Separator();
    if (Button("Fetch", !IsBusy())) {
        Start(Directory, "Fetch");
    }
    ImGui::SameLine();
    if (Button("Pull (Fast-Forward)", WriteNow && *Text(mSnapshot, "Upstream"))) {
        Start(Directory, "Pull");
    }
    ImGui::SameLine();
    const bool HasUpstream{*Text(mSnapshot, "Upstream") != '\0'};
    const bool CanPublish{Flag(mSnapshot, "HasOrigin") && Current != "refs/heads/(detached HEAD)" && *Text(mSnapshot, "History") != '\0'};
    if (HasUpstream) {
        if (Button("Push", WriteNow)) {
            Confirm("Push", {}, "Push the commits using the repository's Git remote configuration?");
        }
    } else if (Button("Publish Branch to origin", WriteNow && CanPublish)) {
        Confirm("PublishBranch", {}, "Push the current branch to origin and set its upstream?");
    }
}

void FVersionControlPanel::DrawAssets(const std::filesystem::path& Directory, const std::filesystem::path& ContentRoot, const std::filesystem::path& SelectedAsset, bool CanWrite) {
    const bool WriteNow{CanWrite && !IsBusy() && !Flag(mSnapshot, "Merging") && !AnyChange(mSnapshot, "Conflict")};
    const auto Root{Core::FilePath::FromUtf8(Text(mSnapshot, "Root"))};
    const auto Content{Core::FilePath::ToGenericUtf8(ContentRoot.lexically_relative(Root))};
    const bool HasStore{mStore.front() != '\0'};
    if (Button("Publish Project Assets...", WriteNow && HasStore && !Content.empty() && !Content.starts_with(".."))) {
        mPlannedFolder = Content;
        Start(Directory, "PlanAssets", mPlannedFolder);
    }
    ImGui::SameLine();
    if (Button("Restore Checkout Assets", WriteNow && HasStore && Flag(mSnapshot, "HasManifest"))) {
        Start(Directory, "RestoreAssets");
    }

    ImGui::BeginDisabled(IsBusy());
    InputRow("Drive Store", "##DriveStore", mStore.data(), mStore.size());
    InputRow("File or Folder", "##AssetPath", mAssetPath.data(), mAssetPath.size());
    const auto Relative{SelectedAsset.lexically_relative(Root)};
    const auto Path{Core::FilePath::ToGenericUtf8(Relative)};
    std::error_code Error{};
    const bool AssetOrFolder{Core::FilePath::ToLower(Relative.extension()) == L".masset" || std::filesystem::is_directory(SelectedAsset, Error)};
    if (Button("Use Content Browser Selection", !SelectedAsset.empty() && !Path.empty() && !Path.starts_with("..") && Path.size() < mAssetPath.size() && AssetOrFolder)) {
        mAssetPath.fill('\0');
        std::ranges::copy(Path, mAssetPath.begin());
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    const auto Input{Core::FilePath::FromUtf8(mAssetPath.data())};
    const bool IsAsset{Core::FilePath::ToLower(Input.extension()) == L".masset"};
    if (Button(IsAsset ? "Publish File..." : "Publish Folder...", WriteNow && HasStore && !Input.empty())) {
        if (IsAsset) {
            Confirm("PublishAsset", mAssetPath.data(), "Publish this asset to the configured store and update the manifest?");
        } else {
            mPlannedFolder = Core::FilePath::ToGenericUtf8(Input);
            Start(Directory, "PlanAssets", mPlannedFolder);
        }
    }
    ImGui::TextDisabled("Stage ProjectAssets.json and any new .gitignore entry before committing.");
}

void FVersionControlPanel::Confirm(const char* Action, std::string Argument, std::string Message) {
    mConfirmAction = Action;
    mConfirmArgument = std::move(Argument);
    mConfirmMessage = std::move(Message);
}

void FVersionControlPanel::DrawConfirmation(const std::filesystem::path& Directory, bool CanWrite) {
    if (mConfirmAction != nullptr && !ImGui::IsPopupOpen("Confirm Version Control")) {
        ImGui::OpenPopup("Confirm Version Control");
    }
    if (!ImGui::BeginPopupModal("Confirm Version Control", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 520.0f);
    ImGui::TextUnformatted(mConfirmMessage.c_str());
    if (!mConfirmArgument.empty()) {
        ImGui::TextUnformatted(mConfirmArgument.c_str());
    }
    ImGui::PopTextWrapPos();
    if (Button("Confirm", mConfirmAction != nullptr && CanWrite && !IsBusy())) {
        Start(Directory, mConfirmAction, mConfirmArgument);
        mConfirmAction = nullptr;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (Button("Cancel")) {
        mConfirmAction = nullptr;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}
