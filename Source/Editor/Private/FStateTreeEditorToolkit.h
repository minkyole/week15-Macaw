#pragma once

#include "FAssetEditorToolkit.h"
#include "CoreUObject/TObjectRef.h"
#include "Engine/AI/UStateTreeAsset.h"
#include "TGL/GraphEditor.h"

#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace Engine {
    class AActor;
    class UPatrolStateTreeComponent;
    class UWorld;
}

namespace Editor {

    class FEditorContext;

    class FStateTreeEditorToolkit final : public FAssetEditorToolkit, private TGL::IGraphSchema, private TGL::IGraphEditTarget {
    public:
        FStateTreeEditorToolkit(FEditorContext& Context, const std::filesystem::path& Path,
            const Engine::UStateTreeAsset& StateTree, FMessageBox& Messages);

        void CloseRetired(const std::filesystem::path& Absolute) override;
        std::optional<FMessageBox::FSavePrompt> GetClosePrompt() override;

    private:
        struct FStateInsertion {
            Uint32 mParent{};
            Uint32 mAfter{};
        };

        struct FHistoryEntry {
            std::shared_ptr<const Engine::FStateTreeDefinition> mDefinition;
            std::vector<TGL::FSelectionItem> mSelection;
        };

        using FStatesByParent = std::unordered_map<Uint32, Core::TArray<const Engine::FStateTreeState*>>;

        void UpdateEditor(float DeltaTime) override;
        void HandleCommands() override;
        bool Save();
        void MarkChanged();
        void RestoreHistory(std::size_t Index);
        void RefreshGraph();
        void BuildLayout(Uint32 DockSpace);
        void DrawToolbar();
        void DrawAssetDetails();
        void DrawStates();
        void DrawStateRows(Uint32 Parent, const FStatesByParent& StatesByParent, const std::unordered_set<Uint32>& RevealAncestors,
            Uint32 SelectedState, std::optional<FStateInsertion>& Insertion);
        std::optional<FStateInsertion> DrawAddStateMenu(const Engine::FStateTreeState* Anchor) const;
        Uint32 CreateState(TGL::FPoint Position, FStateInsertion Insertion);
        bool AddTransition(const TGL::FConnect& Connection);
        void DrawGraph();
        void DrawDetails();
        void DrawStateDetails(Engine::FStateTreeState& State);
        void DrawStateTransitions(Engine::FStateTreeState& State);
        bool DrawTransitionDetails(Engine::FStateTreeTransition& Transition);
        void DrawDebugger();
        const Engine::UPatrolStateTreeComponent* GetDebugRunner(const Engine::UWorld* World) const;
        bool DrawKeyPicker(const char* Label, Uint32& Id, Engine::EStateTreeKeyType Type);
        void Select(TGL::FSelectionItem Item);
        Uint32 AllocateId();

        std::vector<TGL::FNodeAction> ListNodeActions(const TGL::FGraphView&, const std::optional<TGL::FEndpoint>& From) const override;
        TGL::FConnectionResult QueryConnection(const TGL::FGraphView&, const TGL::FConnect& Connection) const override;
        TGL::FEditResult Apply(const TGL::FEdit& Edit) override;

        FEditorContext& mContext;
        FMessageBox& mMessages;
        std::filesystem::path mResolvedPath{};
        Core::FGuid mAssetId{};
        std::shared_ptr<const Engine::FStateTreeDefinition> mSaved{};
        Engine::FStateTreeDefinition mDefinition{};
        std::vector<FHistoryEntry> mHistory{};
        std::size_t mHistoryIndex{};
        Uint32 mHistoryEditControl{};
        Core::TArray<Engine::FStateTreeIssue> mIssues{};
        Core::FString mMessage{};
        Uint32 mNextId{1};
        Uint32 mRevealState{};
        bool mDirty{};
        CoreUObject::TObjectRef<Engine::AActor> mDebugActor{};
        TGL::FGraphSnapshot mGraph{};
        TGL::FGraphEditor mCanvas{};
    };

}
