#pragma once

#include <rapidjson/document.h>
#include <array>
#include <filesystem>
#include <future>
#include <string>

namespace Editor {
    class FVersionControlPanel {
    public:
        FVersionControlPanel();

    public:
        void Open();
        bool IsOpen() const;
        bool IsBusy() const;
        bool Draw(const std::filesystem::path& Directory, const std::filesystem::path& ContentRoot, const std::filesystem::path& SelectedAsset, bool CanWrite);

    private:
        void Start(const std::filesystem::path& Directory, const char* Action, std::string Argument = {});
        void Finish();
        void Confirm(const char* Action, std::string Argument, std::string Message);
        void DrawConfirmation(const std::filesystem::path& Directory, bool CanWrite);
        void DrawChanges(const std::filesystem::path& Directory, bool CanWrite);
        void DrawBranches(const std::filesystem::path& Directory, bool CanWrite);
        void DrawAssets(const std::filesystem::path& Directory, const std::filesystem::path& ContentRoot, const std::filesystem::path& SelectedAsset, bool CanWrite);

    private:
        rapidjson::Document mSnapshot{};
        std::future<std::string> mOperation{};
        std::string mAction{};
        std::string mMessage{};
        std::string mDiff{};
        std::string mSelectedFile{};
        std::string mSelectedBranch{};
        std::string mPlannedFolder{};
        const char* mConfirmAction{};
        std::string mConfirmArgument{};
        std::string mConfirmMessage{};
        std::filesystem::file_time_type mPublishStarted{};
        std::array<char, 2048> mCommitText{};
        std::array<char, 256> mBranchName{};
        std::array<char, 1024> mAssetPath{};
        std::array<char, 256> mStore{};
        bool mOpen{};
        bool mOpening{};
        bool mFailed{};
        bool mReloadNeeded{};
    };
}
