#include "Core/FEditorPlayChannel.h"
#include "Core/FilePath.h"

#include <Windows.h>
#include <memory>

namespace Core {

    namespace {
        std::wstring GetMappingName(const Core::FGuid& SessionId) {
            return L"Local\\Macaw.EditorPlay.v1." + Core::FilePath::FromUtf8(SessionId.ToString()).wstring();
        }
    }

    struct FEditorPlayChannel::FState {
        LONG mPort{};
        LONG mStopRequested{};
    };

    FEditorPlayChannel::FEditorPlayChannel() = default;

    FEditorPlayChannel::~FEditorPlayChannel() {
        Close();
    }

    bool FEditorPlayChannel::Create(const Core::FGuid& SessionId) {
        Close();
        const std::wstring Name{GetMappingName(SessionId)};
        const HANDLE Mapping{CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(FState), Name.c_str())};
        if (Mapping == nullptr) {
            return false;
        }
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(Mapping);
            return false;
        }
        if (!Map(Mapping)) {
            return false;
        }

        std::construct_at(mState);
        return true;
    }

    bool FEditorPlayChannel::Open(const Core::FGuid& SessionId) {
        Close();
        const std::wstring Name{GetMappingName(SessionId)};
        return Map(OpenFileMappingW(FILE_MAP_WRITE, FALSE, Name.c_str()));
    }

    void FEditorPlayChannel::Close() {
        if (mState != nullptr) {
            UnmapViewOfFile(mState);
            mState = nullptr;
        }
        if (mMapping != nullptr) {
            CloseHandle(mMapping);
            mMapping = nullptr;
        }
    }

    void FEditorPlayChannel::PublishPort(std::uint16_t Port) {
        if (mState != nullptr) {
            InterlockedExchange(&mState->mPort, Port);
        }
    }

    std::uint16_t FEditorPlayChannel::GetPort() const {
        return mState != nullptr ? static_cast<std::uint16_t>(InterlockedCompareExchange(&mState->mPort, 0, 0)) : 0;
    }

    void FEditorPlayChannel::RequestStop() {
        if (mState != nullptr) {
            InterlockedExchange(&mState->mStopRequested, 1);
        }
    }

    bool FEditorPlayChannel::IsStopRequested() const {
        return mState != nullptr && InterlockedCompareExchange(&mState->mStopRequested, 0, 0) != 0;
    }

    bool FEditorPlayChannel::Map(void* Mapping) {
        if (Mapping == nullptr) {
            return false;
        }

        mMapping = Mapping;
        mState = static_cast<FState*>(MapViewOfFile(mMapping, FILE_MAP_WRITE, 0, 0, sizeof(FState)));
        if (mState == nullptr) {
            Close();
            return false;
        }
        return true;
    }

}
