/**
 * @file FAnimNode_SequencePlayer.cpp
 * @brief 시퀀스 하나를 재생 위치에서 샘플링해 포즈로 출력합니다.
 * @ingroup Engine
 */

#include "Engine/Animation/FAnimNode_SequencePlayer.h"
#include "Asset/Animation/UAnimSequence.h"
#include "Engine/Animation/UAnimInstance.h"

#include <utility>

namespace Engine {

    FAnimNode_SequencePlayer::FAnimNode_SequencePlayer(Core::FString Path)
        : mSequencePath{std::move(Path)} {
    }

    void FAnimNode_SequencePlayer::Update(const Engine::FAnimationUpdateContext& Context) {
        SetRootMotionDelta({});
        mPlayRate = mPlayRateInput.Evaluate(Context, mPlayRate);

        if (mSequence == nullptr && !mSequencePath.IsNull()) {
            mSequence = mAssetLoad.Resolve<const Asset::UAnimSequence>(Context.GetAnimInstance().GetAssetManager(), mSequencePath.GetPath());

            if (mSequence != nullptr) {
                Restart();
            }
        }

        if (!mPaused) {
            AdvanceTime(Context.GetDeltaTime(), GetCurrentAssetLength());

            if (mSequence != nullptr) {
                Engine::UAnimInstance& Instance{ Context.GetAnimInstance() };
                const double PreviousTime{ GetPreviousAssetTime() };
                const double DeltaTime{ GetAssetTimeDelta() };
                SetRootMotionDelta(Instance.ExtractSequenceRootMotion(*mSequence, PreviousTime, DeltaTime, mLoop));

                if (DeltaTime != 0.0) {
                    Instance.QueueSequenceNotifies(*mSequence, PreviousTime, mInternalTime, DeltaTime, mLoop, TakePlaybackStart());
                }
            }
        }
    }

    void FAnimNode_SequencePlayer::Evaluate(Engine::FPoseContext& Output) {
        if (mSequence != nullptr) {
            Output.GetAnimInstance().EvaluateSequence(*mSequence, mInternalTime, mLoop, Output.mPose);
        }
    }

    const Core::FString& FAnimNode_SequencePlayer::GetNodeType() const {
        static const Core::FString Type{"Sequence Player"};

        return Type;
    }

    void FAnimNode_SequencePlayer::GetDebugValues(Core::TArray<Engine::FAnimNodeValue>& OutValues) {
        Engine::FAnimNodeValue Sequence{};

        Sequence.mName = "Sequence";
        Sequence.mValue = mSequence != nullptr ? mSequence->GetName() : mSequencePath.IsNull() ? "(없음)" : mSequencePath.GetPath();
        OutValues.push_back(std::move(Sequence));

        GetPlayerDebugValues(OutValues);
    }

    void FAnimNode_SequencePlayer::GetValueInputs(Core::TArray<Engine::FAnimNodeValueInput>& OutInputs) {
        OutInputs.push_back({"PlayRate", &mPlayRateInput});
    }

    double FAnimNode_SequencePlayer::GetCurrentAssetLength() const {
        return mSequence != nullptr ? mSequence->GetPlayLength() : 0.0;
    }

    void FAnimNode_SequencePlayer::SetPaused(bool Paused) {
        mPaused = Paused;
    }

}
