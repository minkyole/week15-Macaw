/**
 * @file FAnimGraphNodeRegistry.cpp
 * @brief 애니메이션 그래프 노드의 형식·파라미터와 생성 콜백을 등록합니다.
 * @ingroup Engine
 */

#include "Engine/Animation/FAnimGraphNodeRegistry.h"
#include "Asset/Animation/UAnimGraph.h"
#include "Engine/Animation/FAnimNode_BlendSpacePlayer.h"
#include "Engine/Animation/FAnimNode_RigidBody.h"
#include "Engine/Animation/FAnimNode_SequencePlayer.h"
#include "Engine/Animation/FAnimNode_TwoWayBlend.h"
#include "Engine/Animation/FAnimNode_StateMachine.h"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace Engine {

    /**
     * @brief 애니메이션 그래프 노드의 형식·파라미터와 생성 콜백을 등록하는 파일 내부 보조 구현입니다.
     */
    namespace {

        /**
         * @brief 이름에 대응하는 노드 파라미터 기본값을 찾습니다.
         * @param Parameters 노드 파라미터 정의 목록이며 없으면 nullptr입니다.
         * @param Name 조회하거나 표시할 이름입니다.
         * @return 파라미터 배열 소유의 문자열 포인터이며 없으면 nullptr입니다.
         */
        const Core::FString* FindDefault(const Core::TArray<Engine::FAnimGraphParameterInfo>* Parameters, const Core::FString& Name) {
            if (Parameters == nullptr) {
                return nullptr;
            }

            const auto Found{std::find_if(Parameters->begin(), Parameters->end(), [&Name](const Engine::FAnimGraphParameterInfo& Info) {
                return Info.mName == Name;
            })};

            return Found != Parameters->end() ? &Found->mDefault : nullptr;
        }

        /**
         * @brief 기본 애니메이션 노드 종류와 파라미터·생성 콜백을 구성합니다.
         * @return 레지스트리에 등록할 노드 종류 목록입니다.
         */
        Core::TArray<Engine::FAnimGraphNodeType> CreateNodeTypes() {
            Core::TArray<Engine::FAnimGraphNodeType> Types{};

            const Engine::FAnimGraphParameterInfo PlayRate{"PlayRate", Engine::EAnimGraphParameterType::Float, "1", false, -3.0f, 3.0f};
            const Engine::FAnimGraphParameterInfo SequencePlayRate{"PlayRate", Engine::EAnimGraphParameterType::Float, "1", true, -3.0f, 3.0f};
            const Engine::FAnimGraphParameterInfo Loop{"Loop", Engine::EAnimGraphParameterType::Bool, "true"};

            Types.push_back({"SequencePlayer", "Sequence Player", {}, {{"Sequence", Engine::EAnimGraphParameterType::AnimSequence}, SequencePlayRate, Loop}, [](const Engine::FAnimGraphNodeBuildContext& Context) {
                auto Node{std::make_unique<Engine::FAnimNode_SequencePlayer>(Context.GetString("Sequence"))};
                Node->mPlayRate = Context.GetFloat("PlayRate");
                Node->mLoop = Context.GetBool("Loop");

                return std::unique_ptr<Engine::FAnimNode_Base>{std::move(Node)};
            }});

            Types.push_back({"TwoWayBlend", "Two-Way Blend", {"A", "B"}, {{"Alpha", Engine::EAnimGraphParameterType::Float, "0", true, 0.0f, 1.0f}}, [](const Engine::FAnimGraphNodeBuildContext& Context) {
                auto Node{std::make_unique<Engine::FAnimNode_TwoWayBlend>()};

                Node->mAlpha = Context.GetFloat("Alpha");

                return std::unique_ptr<Engine::FAnimNode_Base>{std::move(Node)};
            }});

            Types.push_back({"BlendSpacePlayer", "Blend Space Player", {}, {{"BlendSpace", Engine::EAnimGraphParameterType::BlendSpace}, {"X", Engine::EAnimGraphParameterType::Float, "0", true}, PlayRate, Loop}, [](const Engine::FAnimGraphNodeBuildContext& Context) {
                auto Node{std::make_unique<Engine::FAnimNode_BlendSpacePlayer>(Context.GetString("BlendSpace"))};
                Node->mX = Context.GetFloat("X");
                Node->mPlayRate = Context.GetFloat("PlayRate");
                Node->mLoop = Context.GetBool("Loop");

                return std::unique_ptr<Engine::FAnimNode_Base>{std::move(Node)};
            }});

            Types.push_back({"StateMachine", "State Machine", {}, {}, [](const Engine::FAnimGraphNodeBuildContext&) {
                return std::make_unique<Engine::FAnimNode_StateMachine>();
            }});

            // 입력 포즈에서 피직스 에셋의 바디가 붙은 뼈(머리카락, 장신구 등)를 독립 시뮬레이션한다.
            Types.push_back({"RigidBody", "Rigid Body", {"Pose"}, {{"PhysicsAsset", Engine::EAnimGraphParameterType::PhysicsAsset}}, [](const Engine::FAnimGraphNodeBuildContext& Context) {
                auto Node{std::make_unique<Engine::FAnimNode_RigidBody>()};

                Node->mPhysicsAssetPath = Context.GetString("PhysicsAsset");

                return std::unique_ptr<Engine::FAnimNode_Base>{std::move(Node)};
            }});

            return Types;
        }
    }

    float FAnimGraphNodeBuildContext::GetFloat(const Core::FString& Name) const {
        const Core::FString Text{GetString(Name)};
        float Value{};
        const auto [End, Code]{std::from_chars(Text.data(), Text.data() + Text.size(), Value)};

        if (Code == std::errc{} && End == Text.data() + Text.size() && std::isfinite(Value)) {
            return Value;
        }

        // 저장된 값을 해석할 수 없으면 기본값을 다시 해석합니다.
        const Core::FString* Default{FindDefault(mParameters, Name)};

        if (Default != nullptr && std::from_chars(Default->data(), Default->data() + Default->size(), Value).ec == std::errc{}) {
            return Value;
        }

        return 0.0f;
    }

    bool FAnimGraphNodeBuildContext::GetBool(const Core::FString& Name) const {
        return GetString(Name) == "true";
    }

    Core::FString FAnimGraphNodeBuildContext::GetString(const Core::FString& Name) const {
        if (mNode != nullptr) {
            if (const Core::FString* Value{mNode->FindParameter(Name)}) {
                return *Value;
            }
        }

        const Core::FString* Default{FindDefault(mParameters, Name)};

        return Default != nullptr ? *Default : Core::FString{};
    }

    const Core::TArray<Engine::FAnimGraphNodeType>& FAnimGraphNodeRegistry::GetNodeTypes() {
        static const Core::TArray<Engine::FAnimGraphNodeType> Types{CreateNodeTypes()};

        return Types;
    }

    const Engine::FAnimGraphNodeType* FAnimGraphNodeRegistry::Find(const Core::FString& Type) {
        const auto& Types{GetNodeTypes()};
        const auto Found{std::find_if(Types.begin(), Types.end(), [&Type](const Engine::FAnimGraphNodeType& Entry) {
            return Entry.mType == Type;
        })};

        return Found != Types.end() ? &*Found : nullptr;
    }

}
