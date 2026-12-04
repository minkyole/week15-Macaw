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

        struct FDebugLine {
            FVector mStart{};
            FVector mEnd{};
        };

        struct FWorldSnapshot {
            Uint64 mRevision{};
            Uint64 mWorldTick{};
            bool mActorsTruncated{};
            Core::TStaticArray<char, 1024> mScene{};
            Core::TArray<Core::FEditorPlayChannel::FActorState> mActors{};
            Core::TArray<Core::FEditorPlayChannel::FDebugLine> mLines{};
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

        void SetDebugDrawingEnabled(bool Enabled);
        bool IsDebugDrawingEnabled() const;
        void PublishWorld(const Core::FEditorPlayChannel::FWorldSnapshot& Snapshot);
        bool ReadWorld(Core::FEditorPlayChannel::FWorldSnapshot& Snapshot) const;
        static Index_t GetMaxActorCount();
        static Index_t GetMaxLineCount();

    private:
        bool Map(void* Mapping);

    private:
        void* mMapping{};
        void* mSnapshotMutex{};
        FState* mState{};
    };

}
