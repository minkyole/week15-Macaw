#pragma once

#include "Core/Guid.h"
#include "Core/Math/FTransform.h"

namespace Core {

    class FEditorPlayChannel {
    public:
        struct FActorState {
            Core::FGuid mId{Core::FGuid::Null()};
            FTransform mTransform{};
            Core::TStaticArray<char, 160> mName{};
            Core::TStaticArray<char, 96> mClassName{};
        };

        struct FWorldSnapshot {
            Uint64 mRevision{};
            Uint64 mWorldTick{};
            bool mActorsTruncated{};
            Core::TArray<Core::FEditorPlayChannel::FActorState> mActors{};
        };

    private:
        struct FState;

    public:
        FEditorPlayChannel();
        ~FEditorPlayChannel();
        FEditorPlayChannel(const FEditorPlayChannel&) = delete;
        FEditorPlayChannel& operator=(const FEditorPlayChannel&) = delete;

    public:
        bool Create(const Core::FGuid& SessionId);
        bool Open(const Core::FGuid& SessionId);
        void Close();

        void PublishPort(std::uint16_t Port);
        std::uint16_t GetPort() const;
        void RequestStop();
        bool IsStopRequested() const;

        void PublishWorld(const Core::FEditorPlayChannel::FWorldSnapshot& Snapshot);
        bool ReadWorld(Core::FEditorPlayChannel::FWorldSnapshot& Snapshot) const;
        static Index_t GetMaxActorCount();

    private:
        bool Map(void* Mapping);

    private:
        void* mMapping{};
        void* mSnapshotMutex{};
        FState* mState{};
    };

}
