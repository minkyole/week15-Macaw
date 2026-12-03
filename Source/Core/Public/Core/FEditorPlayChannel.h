#pragma once

#include "Core/Guid.h"

namespace Core {

    class FEditorPlayChannel {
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

    private:
        bool Map(void* Mapping);

    private:
        void* mMapping{};
        FState* mState{};
    };

}
