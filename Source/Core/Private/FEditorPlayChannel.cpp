#include "Core/FEditorPlayChannel.h"
#include "Core/FilePath.h"

#include <Windows.h>
#include <algorithm>
#include <memory>

namespace Core {

    namespace {
        constexpr Index_t MaxActors{4096};

        std::wstring GetMappingName(const Core::FGuid& SessionId) {
            return L"Local\\Macaw.EditorPlay.v2." + Core::FilePath::FromUtf8(SessionId.ToString()).wstring();
        }

        struct FSnapshotUnlock {
            HANDLE mMutex{};

            ~FSnapshotUnlock();
        };

        FSnapshotUnlock::~FSnapshotUnlock() {
            ReleaseMutex(mMutex);
        }

        bool TryLockSnapshot(HANDLE Mutex) {
            const DWORD Result{WaitForSingleObject(Mutex, 0)};
            return Result == WAIT_OBJECT_0 || Result == WAIT_ABANDONED;
        }
    }

    struct FEditorPlayChannel::FState {
        LONG mPort{};
        LONG mStopRequested{};
        Uint64 mRevision{};
        Uint64 mWorldTick{};
        Index_t mActorCount{};
        bool mActorsTruncated{};
        Core::TStaticArray<Core::FEditorPlayChannel::FActorState, MaxActors> mActors{};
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
        mSnapshotMutex = CreateMutexW(nullptr, FALSE, (Name + L".Snapshot").c_str());
        if (mSnapshotMutex == nullptr) {
            Close();
            return false;
        }

        std::construct_at(mState);
        return true;
    }

    bool FEditorPlayChannel::Open(const Core::FGuid& SessionId) {
        Close();
        const std::wstring Name{GetMappingName(SessionId)};
        if (!Map(OpenFileMappingW(FILE_MAP_WRITE, FALSE, Name.c_str()))) {
            return false;
        }
        mSnapshotMutex = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, (Name + L".Snapshot").c_str());
        if (mSnapshotMutex == nullptr) {
            Close();
            return false;
        }
        return true;
    }

    void FEditorPlayChannel::Close() {
        if (mSnapshotMutex != nullptr) {
            CloseHandle(mSnapshotMutex);
            mSnapshotMutex = nullptr;
        }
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

    void FEditorPlayChannel::PublishWorld(const Core::FEditorPlayChannel::FWorldSnapshot& Snapshot) {
        if (mState == nullptr || !TryLockSnapshot(mSnapshotMutex)) {
            return;
        }

        const FSnapshotUnlock Unlock{mSnapshotMutex};
        mState->mWorldTick = Snapshot.mWorldTick;
        mState->mActorCount = std::min(Snapshot.mActors.size(), MaxActors);
        mState->mActorsTruncated = Snapshot.mActorsTruncated || Snapshot.mActors.size() > MaxActors;
        std::copy_n(Snapshot.mActors.begin(), mState->mActorCount, mState->mActors.begin());
        ++mState->mRevision;
    }

    bool FEditorPlayChannel::ReadWorld(Core::FEditorPlayChannel::FWorldSnapshot& Snapshot) const {
        if (mState == nullptr || !TryLockSnapshot(mSnapshotMutex)) {
            return false;
        }

        const FSnapshotUnlock Unlock{mSnapshotMutex};
        if (mState->mRevision == Snapshot.mRevision) {
            return false;
        }

        Snapshot.mActors.assign(mState->mActors.begin(), mState->mActors.begin() + std::min(mState->mActorCount, MaxActors));
        Snapshot.mRevision = mState->mRevision;
        Snapshot.mWorldTick = mState->mWorldTick;
        Snapshot.mActorsTruncated = mState->mActorsTruncated;
        return true;
    }

    Index_t FEditorPlayChannel::GetMaxActorCount() {
        return MaxActors;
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
