#include "FStateTreeEditorToolkit.h"

#include "EditorStyle.h"
#include "Asset/FAssetManager.h"
#include "Core/FilePath.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Editor/FEditorContext.h"
#include "Editor/FEditorToolkitHost.h"
#include "Engine/AActor.h"
#include "Engine/Component/UPatrolStateTreeComponent.h"
#include "Engine/Engine.h"
#include "Engine/FProject.h"
#include "Engine/ULevel.h"
#include "Engine/UWorld.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <imgui_internal.h>

using namespace Editor;

namespace {
    constexpr std::size_t MaxHistoryEntries{65};
    constexpr const char* Tasks[]{"Select patrol point", "Move to destination", "Wait", "Set Boolean"};
    constexpr const char* Triggers[]{"On success", "On failure", "On tick"};
    constexpr const char* Conditions[]{"Always", "Vector is set", "Boolean is true", "Boolean is false"};
    constexpr const char* KeyTypes[]{"Vector", "Boolean"};
    constexpr ImU32 EntryStateColor{IM_COL32(42, 118, 96, 255)};
    constexpr ImU32 StateColor{IM_COL32(54, 78, 109, 255)};
    constexpr ImU32 RootColor{IM_COL32(68, 80, 100, 255)};
    constexpr ImU32 SelectedStateOutline{IM_COL32(255, 189, 105, 255)};
    constexpr ImGuiTreeNodeFlags StateTreeRowFlags{ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_FramePadding
        | ImGuiTreeNodeFlags_SpanLabelWidth | ImGuiTreeNodeFlags_DrawLinesFull};

    bool DrawDetailsSection(const char* Label, ImGuiID StorageId = 0) {
        const ImVec4 Background{ImGui::GetStyleColorVec4(ImGuiCol_WindowBg)};
        const ImVec4 Text{ImGui::GetStyleColorVec4(ImGuiCol_Text)};
        ImGui::PushStyleColor(ImGuiCol_Header, ImLerp(Background, Text, 0.055f));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImLerp(Background, Text, 0.09f));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImLerp(Background, Text, 0.13f));
        if (StorageId != 0) {
            ImGui::SetNextItemStorageID(StorageId);
        }
        const bool Open{ImGui::CollapsingHeader(Label, ImGuiTreeNodeFlags_DefaultOpen)};
        ImGui::PopStyleColor(3);
        return Open;
    }

    ImU32 GetStateColor(const Engine::FStateTreeState& State, bool Entry) {
        if (State.mColor == Engine::FStateTreeState::DefaultColor) {
            return Entry ? EntryStateColor : StateColor;
        }
        return IM_COL32((State.mColor >> 16) & 0xFFU, (State.mColor >> 8) & 0xFFU, State.mColor & 0xFFU, 255);
    }

    bool EditStateColor(Engine::FStateTreeState& State, bool Entry) {
        const ImVec4 Color{ImGui::ColorConvertU32ToFloat4(GetStateColor(State, Entry))};
        float Channels[]{Color.x, Color.y, Color.z};
        bool Changed{ImGui::ColorEdit3("Color", Channels, ImGuiColorEditFlags_NoInputs)};
        if (Changed) {
            const auto Red{static_cast<Uint32>(IM_F32_TO_INT8_SAT(Channels[0]))};
            const auto Green{static_cast<Uint32>(IM_F32_TO_INT8_SAT(Channels[1]))};
            const auto Blue{static_cast<Uint32>(IM_F32_TO_INT8_SAT(Channels[2]))};
            State.mColor = (Red << 16) | (Green << 8) | Blue;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(State.mColor == Engine::FStateTreeState::DefaultColor);
        if (ImGui::SmallButton("Reset color")) {
            State.mColor = Engine::FStateTreeState::DefaultColor;
            Changed = true;
        }
        ImGui::EndDisabled();
        return Changed;
    }

    ImU32 GetBadgeTextColor(const ImVec4& Fill) {
        const auto LinearChannel = [](float Channel) {
            return Channel <= 0.04045f ? Channel / 12.92f : std::pow((Channel + 0.055f) / 1.055f, 2.4f);
        };
        const float Luminance{0.2126f * LinearChannel(Fill.x) + 0.7152f * LinearChannel(Fill.y) + 0.0722f * LinearChannel(Fill.z)};
        return Luminance > 0.179f ? IM_COL32_BLACK : IM_COL32_WHITE;
    }

    bool DrawStateBadge(const char* Label, EditorStyle::EIcon Icon, ImU32 Color, bool Selected = false) {
        const auto& Style{ImGui::GetStyle()};
        const ImVec2 TextSize{ImGui::CalcTextSize(Label)};
        const float IconSize{TextSize.y * 0.82f};
        const float TextOffset{Style.FramePadding.x + IconSize + Style.ItemInnerSpacing.x};
        const float NaturalWidth{TextOffset + TextSize.x + Style.FramePadding.x};
        const float Width{std::clamp(ImGui::GetContentRegionAvail().x, 1.0f, NaturalWidth)};
        const bool Pressed{ImGui::InvisibleButton("##StateBadge", {Width, ImGui::GetFrameHeight()}, ImGuiButtonFlags_EnableNav)};
        if (!ImGui::IsItemVisible()) {
            return Pressed;
        }

        const ImVec2 Minimum{ImGui::GetItemRectMin()};
        const ImVec2 Maximum{ImGui::GetItemRectMax()};
        const float Height{Maximum.y - Minimum.y};
        const float Rounding{std::min(Style.FrameRounding, 0.15f * TextSize.y)};
        const ImVec4 Base{ImGui::ColorConvertU32ToFloat4(Color)};
        const float Highlight{ImGui::IsItemHovered() ? 0.12f : 0.0f};
        const ImVec4 Fill{ImLerp(Base, ImVec4{1.0f, 1.0f, 1.0f, 1.0f}, Highlight)};
        const ImU32 Foreground{GetBadgeTextColor(Fill)};
        auto* DrawList{ImGui::GetWindowDrawList()};
        DrawList->AddRectFilled(Minimum, Maximum, ImGui::GetColorU32(Fill), Rounding);
        if (Selected || ImGui::IsItemFocused()) {
            const ImU32 Outline{Selected ? ImGui::GetColorU32(SelectedStateOutline) : ImGui::GetColorU32(ImGuiCol_NavCursor)};
            DrawList->AddRect(Minimum, Maximum, Outline, Rounding);
        }

        DrawList->PushClipRect(Minimum, Maximum, true);
        EditorStyle::DrawIcon(Icon, {Minimum.x + Style.FramePadding.x, Minimum.y + (Height - IconSize) * 0.5f},
            IconSize, ImGui::GetColorU32(Foreground));
        if (Width > TextOffset + Style.FramePadding.x) {
            const ImVec2 TextStart{Minimum.x + TextOffset, Minimum.y + (Height - TextSize.y) * 0.5f};
            const ImVec2 TextEnd{Maximum.x - Style.FramePadding.x, Maximum.y};
            ImGui::PushStyleColor(ImGuiCol_Text, Foreground);
            ImGui::RenderTextEllipsis(DrawList, TextStart, TextEnd, TextEnd.x, Label, nullptr, &TextSize);
            ImGui::PopStyleColor();
        }
        DrawList->PopClipRect();
        if (Width < NaturalWidth) {
            ImGui::SetItemTooltip("%s", Label);
        }
        return Pressed;
    }

    void DrawStateTaskSummary(const Engine::FStateTreeState& State, float BadgeX) {
        const auto& Style{ImGui::GetStyle()};
        ImGui::SetCursorPosX(BadgeX + Style.FramePadding.x);
        const ImVec2 Origin{ImGui::GetCursorScreenPos()};
        const float TextHeight{ImGui::GetTextLineHeight()};
        const float IconSize{TextHeight * 0.80f};
        const bool Waiting{State.mTask == Engine::EStateTreeTask::Wait};
        ImGui::Dummy({IconSize, TextHeight});
        EditorStyle::DrawIcon(Waiting ? EditorStyle::EIcon::Pause : EditorStyle::EIcon::Details,
            {Origin.x, Origin.y + (TextHeight - IconSize) * 0.5f}, IconSize, ImGui::GetColorU32(ImGuiCol_TextDisabled));
        ImGui::SameLine(0.0f, Style.ItemInnerSpacing.x);
        if (Waiting) {
            ImGui::TextDisabled("Wait %.2f s", State.mSeconds);
        } else {
            ImGui::TextDisabled("%s", Tasks[static_cast<Uint8>(State.mTask)]);
        }
    }

    template <typename T, std::size_t Size>
    bool EditEnum(const char* Label, T& Value, const char* const (&Options)[Size]) {
        int Index{static_cast<int>(Value)};
        if (!ImGui::Combo(Label, &Index, Options, static_cast<int>(Size))) {
            return false;
        }
        Value = static_cast<T>(Index);
        return true;
    }

    bool EditName(const char* Label, Core::FString& Name) {
        std::array<char, 128> Buffer{};
        std::copy_n(Name.begin(), std::min(Name.size(), Buffer.size() - 1), Buffer.begin());
        if (!ImGui::InputText(Label, Buffer.data(), Buffer.size())) {
            return false;
        }
        Name = Buffer.data();
        return true;
    }

    const Engine::UPatrolStateTreeComponent* FindRunner(const Engine::AActor& Actor, const Core::FGuid& AssetId) {
        for (const auto& Component : Actor.GetComponents()) {
            const auto* Runner{CoreUObject::Cast<Engine::UPatrolStateTreeComponent>(Component.get())};
            if (Runner != nullptr && Runner->GetStateTreeAssetId() == AssetId && Runner->GetStateTree().GetDefinition() != nullptr) {
                return Runner;
            }
        }
        return nullptr;
    }
}

FStateTreeEditorToolkit::FStateTreeEditorToolkit(FEditorContext& Context, const std::filesystem::path& Path,
    const Engine::UStateTreeAsset& StateTree, FMessageBox& Messages)
    : FAssetEditorToolkit{Path, Asset::EAssetType::StateTree, "###StateTreeEditor:" + Core::FilePath::ToGenericUtf8(Path)},
      mContext{Context}, mMessages{Messages}, mAssetId{StateTree.GetGuid()}, mSaved{StateTree.GetDefinition()}, mDefinition{*mSaved} {
    mHistory.push_back({mSaved, {}});
    Core::FString Error{};
    mResolvedPath = mContext.GetProject()->GetAssets()->ResolvePath(Path, Error);
    for (const auto& Key : mDefinition.mKeys) {
        mNextId = std::max(mNextId, Key.mId + 1);
    }
    for (const auto& State : mDefinition.mStates) {
        mNextId = std::max(mNextId, State.mId + 1);
        for (const auto& Transition : State.mTransitions) {
            mNextId = std::max(mNextId, Transition.mId + 1);
        }
    }
    RefreshGraph();
    if (mDefinition.mEntry != 0) {
        mRevealState = mDefinition.mEntry;
        Select(TGL::FNodeId{mDefinition.mEntry});
    }

    auto& Host{GetToolkitHost()};
    Host.SetDockSpaceName("StateTreeWorkspace");
    Host.SetLayoutBuilder([this](Uint32 DockSpace) { BuildLayout(DockSpace); });
    Host.SetToolbar([this]() { DrawToolbar(); });
    Host.AddWidget("AssetDetails", "Asset Details", [this](float) { DrawAssetDetails(); }, EEditorDockRegion::Left);
    Host.AddWidget("States", "States", [this](float) { DrawStates(); });
    Host.AddWidget("Graph", "State Graph", [this](float) { DrawGraph(); });
    Host.AddWidget("Details", "Details", [this](float) { DrawDetails(); }, EEditorDockRegion::Details);
    Host.AddWidget("Debugger", "StateTree Debugger", [this](float) { DrawDebugger(); });
    mCanvas.Fit();
    GetTab().SetCanCloseHandler([this]() {
        auto Prompt{GetClosePrompt()};
        if (!Prompt) {
            return true;
        }
        mMessages.ConfirmSave({std::move(*Prompt)}, [this]() { GetTab().SetVisible(false); });
        return false;
    });
}

void FStateTreeEditorToolkit::UpdateEditor(float) {
    GetTab().SetName(Core::FilePath::ToUtf8(GetAssetPath().stem()) + (mDirty ? "*" : "")
        + "###StateTreeEditor:" + Core::FilePath::ToGenericUtf8(GetAssetPath()));
}

void FStateTreeEditorToolkit::HandleCommands() {
    if (mHistoryEditControl != ImGui::GetActiveID()) {
        mHistoryEditControl = 0;
    }
    if (!mContext.CanEditWorld() || !GetTab().IsFocused()) {
        return;
    }
    if (mDirty && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
        Save();
        return;
    }
    if (ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {
        return;
    }

    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) {
        if (mHistoryIndex > 0) {
            RestoreHistory(mHistoryIndex - 1);
        }
    } else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y)
        || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) {
        if (mHistoryIndex + 1 < mHistory.size()) {
            RestoreHistory(mHistoryIndex + 1);
        }
    } else if (ImGui::IsKeyChordPressed(ImGuiKey_Delete)) {
        const auto Selection{mCanvas.GetSelection()};
        if (!Selection.empty()) {
            mCanvas.SubmitEdit(*this, TGL::FDeleteSelection{{Selection.begin(), Selection.end()}});
            mCanvas.SetSelection({});
            mRevealState = 0;
        }
    }
}

void FStateTreeEditorToolkit::CloseRetired(const std::filesystem::path& Absolute) {
    if (Core::FilePath::ToLower(mResolvedPath.lexically_normal()) == Core::FilePath::ToLower(Absolute.lexically_normal())) {
        GetTab().SetVisible(false);
    }
}

std::optional<FMessageBox::FSavePrompt> FStateTreeEditorToolkit::GetClosePrompt() {
    if (!mDirty) {
        return {};
    }
    return FMessageBox::FSavePrompt{Core::FilePath::ToUtf8(GetAssetPath().stem()), "Save the StateTree changes?",
        [this]() { return Save(); }, [this]() {
            mDefinition = *mSaved;
            mHistory.assign(1, FHistoryEntry{mSaved, {}});
            mHistoryIndex = 0;
            mHistoryEditControl = 0;
            mCanvas.SetSelection({});
            mRevealState = 0;
            mDirty = false;
            mMessage.clear();
            RefreshGraph();
            return true;
        }};
}

bool FStateTreeEditorToolkit::Save() {
    mIssues = mDefinition.Validate();
    if (!mContext.CanEditWorld() || !mIssues.empty() || mContext.GetProject() == nullptr) {
        mMessage = !mIssues.empty() ? mIssues.front().mMessage : "Stop Play to save the StateTree.";
        return false;
    }
    auto& Assets{*mContext.GetProject()->GetAssets()};
    auto* Tree{CoreUObject::Cast<Engine::UStateTreeAsset>(Assets.LoadRegisteredAsset(GetAssetPath(), Asset::EAssetType::StateTree, mMessage))};
    if (Tree == nullptr || Tree->GetGuid() != mAssetId) {
        if (mMessage.empty()) {
            mMessage = "The StateTree asset was replaced.";
        }
        return false;
    }

    const auto Previous{Tree->GetDefinition()};
    const auto& Definition{mHistory[mHistoryIndex].mDefinition};
    Tree->SetDefinition(Definition);
    if (!Assets.SaveRegisteredAsset(GetAssetPath(), Asset::EAssetType::StateTree, *Tree, mMessage)) {
        Tree->SetDefinition(Previous);
        return false;
    }

    mSaved = Definition;
    mHistoryEditControl = 0;
    mMessage = "Saved. Changes take effect on the next Play.";
    mDirty = false;
    NotifyChanged();
    return true;
}

void FStateTreeEditorToolkit::MarkChanged() {
    const Uint32 ActiveControl{ImGui::GetActiveID()};
    auto Definition{std::make_shared<const Engine::FStateTreeDefinition>(mDefinition)};
    auto& Current{mHistory[mHistoryIndex]};
    const bool SameGesture{ActiveControl != 0 && ActiveControl == mHistoryEditControl
        && !ImGui::GetCurrentContext()->ActiveIdIsJustActivated && mHistoryIndex + 1 == mHistory.size()};
    if (SameGesture) {
        Current.mDefinition = std::move(Definition);
    } else {
        const auto Selection{mCanvas.GetSelection()};
        Current.mSelection.assign(Selection.begin(), Selection.end());
        mHistory.erase(mHistory.begin() + static_cast<std::ptrdiff_t>(mHistoryIndex + 1), mHistory.end());
        mHistory.push_back({std::move(Definition), {}});
        if (mHistory.size() > MaxHistoryEntries) {
            mHistory.erase(mHistory.begin());
        }
        mHistoryIndex = mHistory.size() - 1;
    }
    mHistoryEditControl = ActiveControl;
    mDirty = true;
    mMessage.clear();
    RefreshGraph();
}

void FStateTreeEditorToolkit::RestoreHistory(std::size_t Index) {
    const auto Selection{mCanvas.GetSelection()};
    mHistory[mHistoryIndex].mSelection.assign(Selection.begin(), Selection.end());

    mHistoryIndex = Index;
    auto& Entry{mHistory[Index]};
    mDefinition = *Entry.mDefinition;
    mDirty = Entry.mDefinition != mSaved;
    mHistoryEditControl = 0;
    mMessage.clear();
    RefreshGraph();

    const auto Graph{mGraph.ReadView()};
    std::erase_if(Entry.mSelection, [&Graph](const auto& Item) {
        if (const auto* Node{std::get_if<TGL::FNodeId>(&Item)}) {
            return std::ranges::find(Graph.mNodes, *Node, &TGL::FNodeView::mId) == Graph.mNodes.end();
        }
        return std::ranges::find(Graph.mLinks, std::get<TGL::FLinkId>(Item), &TGL::FLinkView::mId) == Graph.mLinks.end();
    });
    mCanvas.SetSelection(Entry.mSelection);
    mRevealState = 0;
    if (Entry.mSelection.size() == 1) {
        if (const auto* Node{std::get_if<TGL::FNodeId>(&Entry.mSelection.front())}) {
            mRevealState = static_cast<Uint32>(Node->Get());
        }
    }
}

void FStateTreeEditorToolkit::RefreshGraph() {
    std::vector<TGL::FNodeView> Nodes{};
    std::vector<TGL::FLinkView> Links{};
    mIssues = mDefinition.Validate();
    for (const auto& State : mDefinition.mStates) {
        const bool Entry{State.mId == mDefinition.mEntry};
        auto& Node{Nodes.emplace_back()};
        Node.mId = {State.mId};
        Node.mPosition = {State.mGraphX, State.mGraphY};
        Node.mTitle = State.mName;
        Node.mSummary = Tasks[static_cast<Uint8>(State.mTask)];
        Node.mType = Entry ? "Entry" : "State";
        Node.mTransitionInput = true;
        Node.mTransitionOutput = true;
        Node.mColor = GetStateColor(State, Entry);
        if (std::ranges::any_of(mIssues, [&State](const auto& Issue) { return Issue.mState == State.mId; })) {
            Node.mBorderColor = IM_COL32(220, 105, 81, 255);
        }
        for (const auto& Transition : State.mTransitions) {
            auto& Link{Links.emplace_back()};
            Link.mId = {Transition.mId};
            Link.mFrom = TGL::FNodeId{State.mId};
            Link.mTo = TGL::FNodeId{Transition.mTarget};
            Link.mLabel = Triggers[static_cast<Uint8>(Transition.mTrigger)];
            Link.mTooltip = Conditions[static_cast<Uint8>(Transition.mCondition)];
            Link.mArrow = true;
            Link.mColor = Transition.mTrigger == Engine::EStateTreeTrigger::Failed
                ? IM_COL32(211, 142, 91, 255) : IM_COL32(125, 164, 200, 255);
        }
    }
    mGraph.Replace(std::move(Nodes), std::move(Links));
}

void FStateTreeEditorToolkit::BuildLayout(Uint32 DockSpace) {
    ImGuiID Center{DockSpace};
    const ImGuiID Right{ImGui::DockBuilderSplitNode(Center, ImGuiDir_Right, 0.30f, nullptr, &Center)};
    const ImGuiID Left{ImGui::DockBuilderSplitNode(Center, ImGuiDir_Left, 0.28f, nullptr, &Center)};
    auto& Tabs{GetToolkitHost().GetTabManager()};
    Tabs.ApplyLayout(Left, Right, Right, Center, Center);
    Tabs.FindTab("States")->Open();
}

void FStateTreeEditorToolkit::DrawToolbar() {
    ImGui::BeginDisabled(!mContext.CanEditWorld() || !mDirty);
    if (ImGui::Button("Save")) {
        Save();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Validate")) {
        mIssues = mDefinition.Validate();
        mMessage = mIssues.empty() ? "StateTree is valid." : "Select an issue in Details.";
    }
    auto& Tabs{GetToolkitHost().GetTabManager()};
    if (!Tabs.IsVisible("States")) {
        ImGui::SameLine();
        if (ImGui::Button("Show States")) {
            Tabs.TryInvokeTab("States");
        }
    }
    if (!mMessage.empty()) {
        ImGui::SameLine();
        ImGui::TextUnformatted(mMessage.c_str());
    }
}

void FStateTreeEditorToolkit::Select(TGL::FSelectionItem Item) {
    mCanvas.SetSelection(std::span{&Item, 1});
}

Uint32 FStateTreeEditorToolkit::AllocateId() {
    for (;;) {
        const Uint32 Id{mNextId++};
        if (Id != 0 && mDefinition.FindState(Id) == nullptr && mDefinition.FindKey(Id) == nullptr
            && std::ranges::none_of(mDefinition.mStates, [Id](const auto& State) {
                return std::ranges::find(State.mTransitions, Id, &Engine::FStateTreeTransition::mId) != State.mTransitions.end();
            })) {
            return Id;
        }
    }
}

void FStateTreeEditorToolkit::DrawStates() {
    const auto Selection{mCanvas.GetSelection()};
    const auto* Selected{Selection.size() == 1 ? std::get_if<TGL::FNodeId>(&Selection.front()) : nullptr};
    const Uint32 SelectedState{Selected != nullptr ? static_cast<Uint32>(Selected->Get()) : 0};
    std::optional<FStateInsertion> Insertion{};
    constexpr auto AddIcon{EditorStyle::EIcon::Add};
    if (EditorStyle::LabelButton("Add State", &AddIcon, false, mContext.CanEditWorld(),
            "Add a state after the selection, or at the top level when no state is selected.")) {
        const auto* Anchor{mDefinition.FindState(SelectedState)};
        Insertion = Anchor != nullptr ? FStateInsertion{Anchor->mParent, Anchor->mId} : FStateInsertion{};
    }
    ImGui::Separator();

    if (ImGui::BeginChild("##StateList")) {
        FStatesByParent StatesByParent{};
        for (const auto& State : mDefinition.mStates) {
            StatesByParent[State.mParent].push_back(&State);
        }
        std::unordered_set<Uint32> RevealAncestors{};
        for (const auto* State{mDefinition.FindState(mRevealState)}; State != nullptr && State->mParent != 0;
            State = mDefinition.FindState(State->mParent)) {
            if (!RevealAncestors.insert(State->mParent).second) {
                break;
            }
        }

        if (mRevealState != 0) {
            ImGui::SetNextItemOpen(true);
        }
        const ImGuiID RootId{ImGui::GetID("##Root")};
        const bool RootOpen{ImGui::TreeNodeEx("##Root", StateTreeRowFlags | ImGuiTreeNodeFlags_DefaultOpen, "%s", "")};
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        if (DrawStateBadge("Root", EditorStyle::EIcon::Outliner, RootColor)) {
            ImGui::GetStateStorage()->SetInt(RootId, !RootOpen);
        }
        ImGui::SetItemTooltip("Top-level states");
        if (ImGui::BeginPopupContextItem("Root actions")) {
            if (const auto Action{DrawAddStateMenu(nullptr)}) {
                Insertion = Action;
            }
            ImGui::EndPopup();
        }
        if (RootOpen) {
            DrawStateRows(0, StatesByParent, RevealAncestors, SelectedState, Insertion);
            ImGui::TreePop();
        }
        mRevealState = 0;
    }
    ImGui::EndChild();

    if (Insertion && mContext.CanEditWorld()) {
        const float Offset{static_cast<float>(mDefinition.mStates.size()) * 26.0f};
        mRevealState = CreateState({40.0f + Offset, 60.0f + Offset}, *Insertion);
        MarkChanged();
        Select(TGL::FNodeId{mRevealState});
    }
}

void FStateTreeEditorToolkit::DrawStateRows(Uint32 Parent, const FStatesByParent& StatesByParent,
    const std::unordered_set<Uint32>& RevealAncestors, Uint32 SelectedState, std::optional<FStateInsertion>& Insertion) {
    const auto Siblings{StatesByParent.find(Parent)};
    if (Siblings == StatesByParent.end()) {
        return;
    }
    for (const auto* State : Siblings->second) {
        ImGui::PushID(static_cast<int>(State->mId));
        const bool Entry{State->mId == mDefinition.mEntry};
        const bool Selected{State->mId == SelectedState};
        const bool HasChildren{StatesByParent.contains(State->mId)};
        ImGuiTreeNodeFlags Flags{StateTreeRowFlags};
        if (!HasChildren) {
            Flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
        }
        if (RevealAncestors.contains(State->mId)) {
            ImGui::SetNextItemOpen(true);
        }
        const bool Open{ImGui::TreeNodeEx("##Children", Flags, "%s", "")};
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        const float BadgeX{ImGui::GetCursorPosX()};
        const auto Label{State->mName + (Entry ? " (Entry)" : "")};
        const auto Icon{Entry ? EditorStyle::EIcon::Play : EditorStyle::EIcon::Component};
        if (DrawStateBadge(Label.c_str(), Icon, GetStateColor(*State, Entry), Selected)
            || ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            Select(TGL::FNodeId{State->mId});
        }
        if (State->mId == mRevealState) {
            ImGui::SetScrollHereY(0.5f);
        }
        if (ImGui::BeginPopupContextItem("State actions")) {
            if (const auto Action{DrawAddStateMenu(State)}) {
                Insertion = Action;
            }
            ImGui::EndPopup();
        }

        if (!State->mTransitions.empty()) {
            const auto* Target{mDefinition.FindState(State->mTransitions.front().mTarget)};
            ImGui::SameLine();
            if (State->mTransitions.size() == 1) {
                ImGui::TextDisabled("-> %s", Target != nullptr ? Target->mName.c_str() : "Missing state");
            } else {
                ImGui::TextDisabled("-> %s (+%zu)", Target != nullptr ? Target->mName.c_str() : "Missing state",
                    State->mTransitions.size() - 1);
            }
        }
        DrawStateTaskSummary(*State, BadgeX);
        if (HasChildren && Open) {
            DrawStateRows(State->mId, StatesByParent, RevealAncestors, SelectedState, Insertion);
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
}

std::optional<FStateTreeEditorToolkit::FStateInsertion> FStateTreeEditorToolkit::DrawAddStateMenu(
    const Engine::FStateTreeState* Anchor) const {
    const bool CanEdit{mContext.CanEditWorld()};
    if (ImGui::MenuItem("Add Sibling State", nullptr, false, CanEdit && Anchor != nullptr)) {
        return FStateInsertion{Anchor->mParent, Anchor->mId};
    }
    if (ImGui::MenuItem("Add Child State", nullptr, false, CanEdit && Anchor != nullptr)) {
        return FStateInsertion{Anchor->mId};
    }
    if (ImGui::MenuItem("Add Top-Level State", nullptr, false, CanEdit)) {
        return FStateInsertion{};
    }
    return std::nullopt;
}

Uint32 FStateTreeEditorToolkit::CreateState(TGL::FPoint Position, FStateInsertion Insertion) {
    Engine::FStateTreeState State{};
    const Uint32 Id{AllocateId()};
    State.mId = Id;
    State.mName = "State " + std::to_string(Id);
    State.mGraphX = Position.mX;
    State.mGraphY = Position.mY;
    State.mParent = Insertion.mParent;
    auto& States{mDefinition.mStates};
    const auto Sibling{std::ranges::find(States, Insertion.mAfter, &Engine::FStateTreeState::mId)};
    States.insert(Sibling == States.end() ? Sibling : std::next(Sibling), std::move(State));
    if (mDefinition.mEntry == 0) {
        mDefinition.mEntry = Id;
    }
    return Id;
}

void FStateTreeEditorToolkit::DrawAssetDetails() {
    ImGui::SeparatorText("Blackboard");
    ImGui::BeginDisabled(!mContext.CanEditWorld());
    if (ImGui::Button("Add key")) {
        const Uint32 Id{AllocateId()};
        mDefinition.mKeys.push_back({Id, "Key " + std::to_string(Id)});
        MarkChanged();
    }
    Uint32 Removed{};
    for (auto& Key : mDefinition.mKeys) {
        ImGui::PushID(static_cast<int>(Key.mId));
        if (ImGui::TreeNode("##Key", "%s", Key.mName.c_str())) {
            bool Changed{EditName("Name", Key.mName)};
            Changed = EditEnum("Type", Key.mType, KeyTypes) || Changed;
            if (Key.mType == Engine::EStateTreeKeyType::Boolean) {
                Changed = ImGui::Checkbox("Default", &Key.mDefaultBoolean) || Changed;
            }
            if (ImGui::SmallButton("Delete key")) {
                Removed = Key.mId;
            }
            if (Changed) {
                MarkChanged();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (Removed != 0) {
        std::erase_if(mDefinition.mKeys, [Removed](const auto& Key) { return Key.mId == Removed; });
        MarkChanged();
    }
    ImGui::EndDisabled();
}

void FStateTreeEditorToolkit::DrawGraph() {
    if (ImGui::Button("Fit graph")) {
        mCanvas.Fit();
    }

    TGL::FGraphOverlay Overlay{};
    TGL::FNodeId ActiveNode{};
    TGL::FLinkId ActiveLink{};
    const auto* RuntimeEngine{mContext.GetEngine()};
    const auto* Runner{GetDebugRunner(RuntimeEngine != nullptr ? RuntimeEngine->GetWorld() : nullptr)};
    if (Runner != nullptr) {
        const auto& Debug{Runner->GetStateTree().GetDebugState()};
        ActiveNode = {Debug.mActiveState};
        ActiveLink = {Debug.mLastTransition};
        if (ActiveNode) {
            Overlay.mActiveNodes = std::span{&ActiveNode, 1};
        }
        if (ActiveLink) {
            Overlay.mActiveLinks = std::span{&ActiveLink, 1};
        }
    }
    const bool Edit{mContext.CanEditWorld()};
    mCanvas.Draw("##StateTreeGraph", mGraph, *this, Edit ? this : nullptr, {}, Overlay);
}

bool FStateTreeEditorToolkit::DrawKeyPicker(const char* Label, Uint32& Id, Engine::EStateTreeKeyType Type) {
    const auto* Key{mDefinition.FindKey(Id)};
    const char* Preview{Key != nullptr && Key->mType == Type ? Key->mName.c_str() : "Choose a compatible key"};
    if (!ImGui::BeginCombo(Label, Preview)) {
        return false;
    }
    bool Changed{};
    for (const auto& Option : mDefinition.mKeys) {
        ImGui::PushID(static_cast<int>(Option.mId));
        if (Option.mType == Type && ImGui::Selectable(Option.mName.c_str(), Option.mId == Id) && Option.mId != Id) {
            Id = Option.mId;
            Changed = true;
        }
        ImGui::PopID();
    }
    ImGui::EndCombo();
    return Changed;
}

void FStateTreeEditorToolkit::DrawDetails() {
    if (!mIssues.empty() && DrawDetailsSection("Validation issues")) {
        for (const auto& Issue : mIssues) {
            if (ImGui::Selectable(Issue.mMessage.c_str())) {
                if (Issue.mTransition != 0) {
                    Select(TGL::FLinkId{Issue.mTransition});
                } else if (Issue.mState != 0) {
                    mRevealState = Issue.mState;
                    Select(TGL::FNodeId{Issue.mState});
                }
            }
        }
    }
    const auto Selection{mCanvas.GetSelection()};
    if (Selection.size() != 1) {
        ImGui::TextWrapped("Select a state or transition to edit its properties.");
        return;
    }

    const TGL::FSelectionItem Item{Selection.front()};
    if (const auto* Node{std::get_if<TGL::FNodeId>(&Item)}) {
        const auto Found{std::ranges::find(mDefinition.mStates, Node->Get(), &Engine::FStateTreeState::mId)};
        if (Found != mDefinition.mStates.end()) {
            ImGui::PushID(static_cast<int>(Found->mId));
            DrawStateDetails(*Found);
            ImGui::BeginDisabled(!mContext.CanEditWorld());
            if (ImGui::Button("Delete state")) {
                mCanvas.SubmitEdit(*this, TGL::FDeleteSelection{{Item}});
                mCanvas.SetSelection({});
            }
            ImGui::SetItemTooltip("Child states move up one level when their parent is deleted.");
            ImGui::EndDisabled();
            ImGui::PopID();
        }
    } else {
        const auto Id{std::get<TGL::FLinkId>(Item).Get()};
        for (auto& State : mDefinition.mStates) {
            const auto Found{std::ranges::find(State.mTransitions, Id, &Engine::FStateTreeTransition::mId)};
            if (Found == State.mTransitions.end()) {
                continue;
            }
            ImGui::SeparatorText("Transition");
            ImGui::Text("Source: %s", State.mName.c_str());
            ImGui::PushID(static_cast<int>(Found->mId));
            if (DrawTransitionDetails(*Found)) {
                mCanvas.SubmitEdit(*this, TGL::FDeleteSelection{{Item}});
                Select(TGL::FNodeId{State.mId});
            }
            ImGui::PopID();
            break;
        }
    }
}

void FStateTreeEditorToolkit::DrawStateDetails(Engine::FStateTreeState& State) {
    bool Changed{};
    if (DrawDetailsSection("State")) {
        ImGui::BeginDisabled(!mContext.CanEditWorld());
        Changed = EditName("Name", State.mName);
        Changed = EditStateColor(State, State.mId == mDefinition.mEntry) || Changed;
        if (State.mId != mDefinition.mEntry && ImGui::Button("Set as entry")) {
            mDefinition.mEntry = State.mId;
            Changed = true;
        }
        ImGui::EndDisabled();

        const auto* Parent{mDefinition.FindState(State.mParent)};
        ImGui::Text("Parent: %s", Parent != nullptr ? Parent->mName.c_str() : "Root");
    }

    if (DrawDetailsSection("Tasks (1)")) {
        ImGui::BeginDisabled(!mContext.CanEditWorld());
        Changed = EditEnum("Type", State.mTask, Tasks) || Changed;
        if (State.mTask == Engine::EStateTreeTask::Wait) {
            Changed = ImGui::DragFloat("Seconds", &State.mSeconds, 0.05f, 0.0f, 0.0f, "%.2f") || Changed;
        } else {
            const bool Boolean{State.mTask == Engine::EStateTreeTask::SetBoolean};
            const auto KeyType{Boolean ? Engine::EStateTreeKeyType::Boolean : Engine::EStateTreeKeyType::Vector};
            Changed = DrawKeyPicker("Blackboard key", State.mKey, KeyType) || Changed;
            if (Boolean) {
                Changed = ImGui::Checkbox("Value", &State.mBoolean) || Changed;
            }
        }
        ImGui::EndDisabled();
    }
    if (Changed) {
        MarkChanged();
    }

    DrawStateTransitions(State);
    ImGui::Separator();
}

void FStateTreeEditorToolkit::DrawStateTransitions(Engine::FStateTreeState& State) {
    const ImGuiID HeaderId{ImGui::GetID("##Transitions")};
    const float ButtonWidth{ImGui::GetFrameHeight()};
    if (!ImGui::BeginTable("##TransitionsHeader", 2, ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_NoPadOuterX)) {
        return;
    }
    ImGui::TableSetupColumn("Title", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Add", ImGuiTableColumnFlags_WidthFixed, ButtonWidth);

    ImGui::TableNextColumn();
    const auto HeaderLabel{"Transitions (" + std::to_string(State.mTransitions.size()) + ")###Transitions"};
    const bool ShowTransitions{DrawDetailsSection(HeaderLabel.c_str(), HeaderId)};

    ImGui::TableNextColumn();
    ImGui::BeginDisabled(!mContext.CanEditWorld());
    const bool AddTransition{ImGui::Button("+##AddTransition", {ButtonWidth, 0.0f})};
    ImGui::SetItemTooltip("Add transition");
    ImGui::EndDisabled();
    ImGui::EndTable();

    if (AddTransition) {
        ImGui::OpenPopup("Transition target");
    }
    Uint32 AddedTransition{};
    if (ImGui::BeginPopup("Transition target")) {
        ImGui::SeparatorText("Choose target state");
        for (const auto& Target : mDefinition.mStates) {
            ImGui::PushID(static_cast<int>(Target.mId));
            if (ImGui::Selectable(Target.mName.c_str())) {
                const auto Result{mCanvas.SubmitEdit(*this, TGL::FConnect{TGL::FNodeId{State.mId}, TGL::FNodeId{Target.mId}})};
                if (Result.mStatus == TGL::EEditStatus::Applied) {
                    AddedTransition = State.mTransitions.back().mId;
                }
            }
            ImGui::PopID();
        }
        ImGui::EndPopup();
    }
    if (AddedTransition != 0) {
        ImGui::GetStateStorage()->SetInt(HeaderId, 1);
    }
    if (!ShowTransitions && AddedTransition == 0) {
        return;
    }

    Uint32 RemovedTransition{};
    for (auto& Transition : State.mTransitions) {
        const auto* Target{mDefinition.FindState(Transition.mTarget)};
        ImGui::PushID(static_cast<int>(Transition.mId));
        if (Transition.mId == AddedTransition) {
            ImGui::SetNextItemOpen(true);
        }
        if (ImGui::TreeNode("##Transition", "%s -> %s", Triggers[static_cast<Uint8>(Transition.mTrigger)],
                Target != nullptr ? Target->mName.c_str() : "Missing state")) {
            if (DrawTransitionDetails(Transition)) {
                RemovedTransition = Transition.mId;
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (RemovedTransition != 0) {
        mCanvas.SubmitEdit(*this, TGL::FDeleteSelection{{TGL::FLinkId{RemovedTransition}}});
    }
}

bool FStateTreeEditorToolkit::DrawTransitionDetails(Engine::FStateTreeTransition& Transition) {
    ImGui::BeginDisabled(!mContext.CanEditWorld());
    bool Changed{EditEnum("Trigger", Transition.mTrigger, Triggers)};
    Changed = EditEnum("Condition", Transition.mCondition, Conditions) || Changed;
    if (Transition.mCondition != Engine::EStateTreeCondition::Always) {
        const auto KeyType{Transition.mCondition == Engine::EStateTreeCondition::VectorSet
            ? Engine::EStateTreeKeyType::Vector : Engine::EStateTreeKeyType::Boolean};
        Changed = DrawKeyPicker("Blackboard key", Transition.mKey, KeyType) || Changed;
    }
    const auto* Target{mDefinition.FindState(Transition.mTarget)};
    if (ImGui::BeginCombo("Target", Target != nullptr ? Target->mName.c_str() : "Missing state")) {
        for (const auto& Candidate : mDefinition.mStates) {
            ImGui::PushID(static_cast<int>(Candidate.mId));
            if (ImGui::Selectable(Candidate.mName.c_str(), Candidate.mId == Transition.mTarget) && Candidate.mId != Transition.mTarget) {
                Transition.mTarget = Candidate.mId;
                Changed = true;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (Changed) {
        MarkChanged();
    }
    const bool Remove{ImGui::SmallButton("Delete transition")};
    ImGui::EndDisabled();
    return Remove;
}

const Engine::UPatrolStateTreeComponent* FStateTreeEditorToolkit::GetDebugRunner(const Engine::UWorld* World) const {
    const auto* Actor{mDebugActor.Get()};
    if (World == nullptr || World->GetWorldType() != Engine::EWorldType::PIE || Actor == nullptr
        || Actor->GetWorld() != World || Actor->IsPendingDestroy()) {
        return nullptr;
    }
    return FindRunner(*Actor, mAssetId);
}

void FStateTreeEditorToolkit::DrawDebugger() {
    const auto* RuntimeEngine{mContext.GetEngine()};
    const auto* World{RuntimeEngine != nullptr ? RuntimeEngine->GetWorld() : nullptr};
    if (World == nullptr || World->GetWorldType() != Engine::EWorldType::PIE) {
        mDebugActor.Reset();
        ImGui::TextWrapped("Start Play or Simulate to inspect a running StateTree.");
        return;
    }

    const auto* Selected{mDebugActor.Get()};
    const auto* Runner{GetDebugRunner(World)};
    if (ImGui::BeginCombo("NPC", Runner != nullptr ? Selected->GetName().c_str() : "Select a running NPC")) {
        for (const Engine::ULevel* Level : World->GetActiveLevels()) {
            if (Level == nullptr) {
                continue;
            }
            for (const auto& Actor : Level->GetActors()) {
                if (!Actor->IsPendingDestroy() && FindRunner(*Actor, mAssetId) != nullptr) {
                    ImGui::PushID(Actor.get());
                    if (ImGui::Selectable(Actor->GetName().c_str(), Actor.get() == Selected)) {
                        mDebugActor = CoreUObject::MakeObjectRef(Actor);
                    }
                    ImGui::PopID();
                }
            }
        }
        ImGui::EndCombo();
    }
    if (Runner == nullptr) {
        return;
    }

    const auto& Instance{Runner->GetStateTree()};
    const auto& Debug{Instance.GetDebugState()};
    const auto* Active{Instance.GetDefinition()->FindState(Debug.mActiveState)};
    ImGui::Text("%s: %s", Debug.mFinished ? "Finished" : "Active state", Active != nullptr ? Active->mName.c_str() : "None");
    ImGui::Text("Reason: %.*s", static_cast<int>(Debug.mReason.size()), Debug.mReason.data());
    ImGui::SeparatorText("Blackboard values");
    for (const auto& Key : Instance.GetDefinition()->mKeys) {
        const auto Found{Instance.GetBlackboard().mValues.find(Key.mId)};
        if (Found == Instance.GetBlackboard().mValues.end()) {
            continue;
        }
        if (const auto* Target{std::get_if<FVector>(&Found->second)}) {
            ImGui::Text("%s: (%.2f, %.2f, %.2f)", Key.mName.c_str(), Target->x, Target->y, Target->z);
        } else if (const auto* Boolean{std::get_if<bool>(&Found->second)}) {
            ImGui::Text("%s: %s", Key.mName.c_str(), *Boolean ? "true" : "false");
        } else {
            ImGui::TextDisabled("%s: unset", Key.mName.c_str());
        }
    }
}

std::vector<TGL::FNodeAction> FStateTreeEditorToolkit::ListNodeActions(const TGL::FGraphView&, const std::optional<TGL::FEndpoint>&) const {
    return {{"State", "Add state", "StateTree"}};
}

TGL::FConnectionResult FStateTreeEditorToolkit::QueryConnection(const TGL::FGraphView&, const TGL::FConnect& Connection) const {
    const auto* From{std::get_if<TGL::FNodeId>(&Connection.mFrom)};
    const auto* To{std::get_if<TGL::FNodeId>(&Connection.mTo)};
    if (From == nullptr || To == nullptr || mDefinition.FindState(static_cast<Uint32>(From->Get())) == nullptr
        || mDefinition.FindState(static_cast<Uint32>(To->Get())) == nullptr) {
        return {TGL::EConnection::Reject, "Connect two states."};
    }
    return {TGL::EConnection::Allow, "Add transition"};
}

bool FStateTreeEditorToolkit::AddTransition(const TGL::FConnect& Connection) {
    if (QueryConnection(mGraph.ReadView(), Connection).mDecision == TGL::EConnection::Reject) {
        return false;
    }
    const auto From{std::get<TGL::FNodeId>(Connection.mFrom).Get()};
    const auto To{std::get<TGL::FNodeId>(Connection.mTo).Get()};
    auto& State{*std::ranges::find(mDefinition.mStates, From, &Engine::FStateTreeState::mId)};
    State.mTransitions.push_back({AllocateId(), static_cast<Uint32>(To)});
    return true;
}

TGL::FEditResult FStateTreeEditorToolkit::Apply(const TGL::FEdit& Edit) {
    if (!mContext.CanEditWorld()) {
        return {TGL::EEditStatus::Rejected, "Stop Play to edit the StateTree."};
    }
    if (const auto* Create{std::get_if<TGL::FCreateNode>(&Edit)}) {
        const Uint32 Id{CreateState(Create->mPosition, {})};
        if (Create->mConnectFrom) {
            const TGL::FEndpoint NewState{TGL::FNodeId{Id}};
            const bool FromOutput{Create->mConnectDirection == TGL::EPinDirection::Output};
            AddTransition(TGL::FConnect{FromOutput ? *Create->mConnectFrom : NewState, FromOutput ? NewState : *Create->mConnectFrom});
        }
        MarkChanged();
        return {TGL::EEditStatus::Applied, {}, TGL::FNodeId{Id}};
    }
    bool Changed{};
    if (const auto* Connection{std::get_if<TGL::FConnect>(&Edit)}) {
        if (!AddTransition(*Connection)) {
            return {TGL::EEditStatus::Rejected, "Connect two existing states."};
        }
        Changed = true;
    } else if (const auto* Move{std::get_if<TGL::FMoveNodes>(&Edit)}) {
        for (const auto& Change : Move->mMoves) {
            const auto Found{std::ranges::find(mDefinition.mStates, Change.mNode.Get(), &Engine::FStateTreeState::mId)};
            if (Found != mDefinition.mStates.end()
                && (Found->mGraphX != Change.mPosition.mX || Found->mGraphY != Change.mPosition.mY)) {
                Found->mGraphX = Change.mPosition.mX;
                Found->mGraphY = Change.mPosition.mY;
                Changed = true;
            }
        }
    } else if (const auto* Delete{std::get_if<TGL::FDeleteSelection>(&Edit)}) {
        for (const auto& Item : Delete->mItems) {
            if (const auto* Node{std::get_if<TGL::FNodeId>(&Item)}) {
                const auto Removed{std::ranges::find(mDefinition.mStates, Node->Get(), &Engine::FStateTreeState::mId)};
                if (Removed == mDefinition.mStates.end()) {
                    continue;
                }
                const Uint32 Parent{Removed->mParent};
                mDefinition.mStates.erase(Removed);
                Changed = true;
                for (auto& State : mDefinition.mStates) {
                    if (State.mParent == Node->Get()) {
                        State.mParent = Parent;
                    }
                    std::erase_if(State.mTransitions, [Node](const auto& Transition) { return Transition.mTarget == Node->Get(); });
                }
                if (mDefinition.mEntry == Node->Get()) {
                    mDefinition.mEntry = 0;
                }
            } else {
                const auto Id{std::get<TGL::FLinkId>(Item).Get()};
                for (auto& State : mDefinition.mStates) {
                    const auto Removed{std::erase_if(State.mTransitions, [Id](const auto& Transition) { return Transition.mId == Id; })};
                    Changed = Changed || Removed != 0;
                }
            }
        }
    }
    if (!Changed) {
        return {};
    }
    MarkChanged();
    return {TGL::EEditStatus::Applied};
}
