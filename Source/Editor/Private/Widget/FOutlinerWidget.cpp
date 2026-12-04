/**
 * @file FOutlinerWidget.cpp
 * @brief 월드의 액터 목록과 선택 상태를 표시합니다.
 * @ingroup Editor
 */

#include "Editor/Widget/FOutlinerWidget.h"
#include "Editor/FPlayInEditorSession.h"
#include "Asset/FAssetFile.h"
#include "Asset/FAssetManager.h"
#include "Core/FilePath.h"
#include "Engine/ALevelSequenceActor.h"
#include "Engine/FProject.h"
#include "Editor/FEditorContext.h"
#include "Editor/Subsystem/UEditorActorSubsystem.h"
#include "EditorStyle.h"
#include "Engine/AActor.h"
#include "Engine/UWorld.h"
#include "Engine/Component/UCameraComponent.h"
#include "Engine/Component/USceneComponent.h"
#include "CoreUObject/Reflection/Cast.h"
#include "Engine/EPrimitiveType.h"
#include "Widget/ActorTransformMenu.h"
#include "Widget/ObjectRow.h"

#include <imgui_internal.h>
#include <algorithm>
#include <cctype>
#include <optional>

namespace Editor {

    /**
     * @brief 이 파일에서 사용하는 내부 보조 기능과 상태를 묶습니다.
     */
    namespace {
        using FActorRef = CoreUObject::TObjectRef<Engine::AActor>;

        struct FOutlinerRow {
            FActorRef mActor{};
            float mIndent{};
            std::optional<ImGuiID> mExpansionId{};
        };

        /**
         * @brief 객체·클래스 이름이 Outliner 필터에 맞는지 검사합니다.
         * @param[in] Filter 객체·클래스 이름을 검사할 필터입니다.
         * @param[in] Object 조회하거나 호출할 엔진·COM 객체입니다.
         * @return 객체·클래스 이름이 필터를 통과하면 true입니다.
         */
        bool MatchesFilter(const ImGuiTextFilter& Filter, const CoreUObject::UObject* Object) {
            return Filter.PassFilter(Object->GetName().c_str()) || Filter.PassFilter(ObjectRow::GetTypeLabel(Object).c_str());
        }

        Core::TArray<FOutlinerRow> BuildActorRows(const FEditorContext& Context, const Core::TArray<FActorRef>& Actors, const ImGuiTextFilter& Filter, const ImGuiStorage& ExpansionState) {
            Core::TMap<const Engine::AActor*, const Engine::AActor*> Parents{};
            Core::TArray<Engine::AActor*> ResolvedActors{};
            ResolvedActors.reserve(Actors.size());

            for (FActorRef Handle : Actors) {
                auto* Actor{CoreUObject::Cast<Engine::AActor>(Context.ResolveObject(Handle))};

                if (Actor == nullptr) {
                    continue;
                }

                Parents.emplace(Actor, Actor->AActor::GetSceneOutlinerParent().Get());
                ResolvedActors.push_back(Actor);
            }

            for (Engine::AActor* Actor : ResolvedActors) {
                const Engine::AActor*& CurrentParent{Parents.at(Actor)};
                const Engine::AActor* Parent{Actor->GetSceneOutlinerParent().Get()};

                if (Parent == CurrentParent || (Parent != nullptr && !Parents.contains(Parent))) {
                    continue;
                }

                const Engine::AActor* Ancestor{Parent};

                for (Index_t Depth{}; Ancestor != nullptr && Ancestor != Actor && Depth < Parents.size(); ++Depth) {
                    const auto AncestorEntry{Parents.find(Ancestor)};
                    Ancestor = AncestorEntry != Parents.end() ? AncestorEntry->second : nullptr;
                }

                if (Ancestor == nullptr) {
                    CurrentParent = Parent;
                }
            }

            Core::TMap<const Engine::AActor*, Core::TArray<Engine::AActor*>> Children{};

            for (Engine::AActor* Actor : ResolvedActors) {
                const Engine::AActor* Parent{Parents.at(Actor)};
                Children[Parents.contains(Parent) ? Parent : nullptr].push_back(Actor);
            }

            Core::TArray<FOutlinerRow> Rows{};
            Rows.reserve(Actors.size());
            const float IndentStep{ImGui::GetTreeNodeToLabelSpacing()};
            const bool CanCollapse{!Filter.IsActive()};
            const ImGuiID ExpansionScope{ImGui::GetID("##OutlinerExpansion")};
            const auto Visit{[&](const auto& VisitChildren, const Core::TArray<Engine::AActor*>& Siblings, float Indent) -> void {
                for (Engine::AActor* Actor : Siblings) {
                    const bool Matches{MatchesFilter(Filter, Actor)};
                    const auto ActorChildren{Children.find(Actor)};
                    std::optional<ImGuiID> ExpansionId{};

                    if (CanCollapse && ActorChildren != Children.end()) {
                        const auto& GuidBytes{Actor->GetGuid().mBytes};
                        ExpansionId = ImHashData(GuidBytes.data(), GuidBytes.size(), ExpansionScope);
                    }

                    if (Matches) {
                        Rows.push_back({CoreUObject::MakeObjectRef(Actor), Indent, ExpansionId});
                    }

                    if (ActorChildren != Children.end() && (!ExpansionId || ExpansionState.GetBool(*ExpansionId, true))) {
                        VisitChildren(VisitChildren, ActorChildren->second, Matches ? Indent + IndentStep : Indent);
                    }
                }
            }};

            Visit(Visit, Children[nullptr], 0.0f);

            return Rows;
        }

        /**
         * @brief 액터 표시 상태 버튼을 그리고 클릭 여부를 반환합니다.
         * @param[in] ActorVisible 액터의 현재 표시 상태입니다.
         * @return 표시 전환 버튼을 클릭했으면 true입니다.
         */
        bool DrawVisibilityButton(bool ActorVisible) {
            const float Size{ImGui::GetFontSize()};
            const bool Pressed{ImGui::InvisibleButton("##Visibility", {Size, Size})};
            const ImU32 Color{ImGui::GetColorU32(ActorVisible || ImGui::IsItemHovered() ? ImGuiCol_Text : ImGuiCol_TextDisabled)};

            EditorStyle::DrawIcon(ActorVisible ? EditorStyle::EIcon::Visible : EditorStyle::EIcon::Hidden, ImGui::GetItemRectMin(), Size, Color);
            ImGui::SetItemTooltip("%s", ActorVisible ? "숨기기" : "표시");

            return Pressed;
        }
    }

    /**
     * @brief FOutlinerWidget의 초기 상태와 전달받은 의존성을 구성합니다.
     */
    Editor::FOutlinerWidget::FOutlinerWidget(Editor::FEditorContext* Context, Editor::FPlayInEditorSession* PlaySession)
		: Editor::FEditorContextWidget{Context, "Outliner"},
          mPlaySession{PlaySession} {
    }

    /**
     * @brief 객체의 수명을 끝내고 소유한 리소스를 정리합니다.
     */
    Editor::FOutlinerWidget::~FOutlinerWidget() = default;

    /**
     * @brief 패널 고유의 ImGui 위젯과 내용을 그립니다.
     */
    void Editor::FOutlinerWidget::DrawContent(float) {
        if (mPlaySession->IsMultiplayerActive()) {
            const bool InspectServer{mPlaySession->IsInspectingServer()};
            const char* LocalWorld{mPlaySession->IsListenServerActive() ? "PIE World" : "Editor World"};
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Choose World");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::BeginCombo("##ChooseWorld", InspectServer ? "Server World" : LocalWorld)) {
                if (ImGui::Selectable(LocalWorld, !InspectServer)) {
                    mPlaySession->SetInspectingServer(false);
                }
                if (ImGui::Selectable("Server World", InspectServer)) {
                    mPlaySession->SetInspectingServer(true);
                }
                ImGui::EndCombo();
            }
            if (mPlaySession->IsInspectingServer()) {
                DrawServerActors();
                return;
            }
        }

        Editor::FEditorContext* Context{GetEditorContext()};
        auto* ActorSubsystem{Context->GetEditorActorSubsystem()};

        ImGui::BeginDisabled(!Context->CanEditWorld());

        if (ImGui::Button("+ 액터")) {
            ImGui::OpenPopup("AddActor");
        }

        if (ImGui::BeginPopup("AddActor")) {
            if (ImGui::MenuItem("Plane")) {
                Context->SpawnPrimitive(Engine::EPrimitiveType::Plane);
            }

            if (ImGui::MenuItem("Cube")) {
                Context->SpawnPrimitive(Engine::EPrimitiveType::Cube);
            }

            if (ImGui::MenuItem("Sphere")) {
                Context->SpawnPrimitive(Engine::EPrimitiveType::Sphere);
            }

            if (ImGui::MenuItem("Camera")) {
                Context->SpawnCamera();
            }

            if (ImGui::MenuItem("Text")) {
                Context->SpawnText();
            }

            if (ImGui::MenuItem("Billboard")) {
                Context->SpawnBillboard();
            }

			ImGui::Separator();

			if (ImGui::MenuItem("New Vehicle...")) {
				mOpenNewVehicleModal = true;
			}

            if (ImGui::BeginMenu("Editor Icons")) {
                if (ImGui::MenuItem("Spot Light Icon")) {
                    Context->SpawnBillboard("/Engine/Editor/Icon/SpotLight_64x.png");
                }

                if (ImGui::MenuItem("Point Light Icon")) {
                    Context->SpawnBillboard("/Engine/Editor/Icon/PointLight_64x.png");
                }

                if (ImGui::MenuItem("Pawn Icon")) {
                    Context->SpawnBillboard("/Engine/Editor/Icon/S_Pawn.png");
                }

                if (ImGui::MenuItem("Particle System Icon")) {
                    Context->SpawnBillboard("/Engine/Editor/Icon/S_Emitter.png");
                }

                if (ImGui::MenuItem("Sky Atmosphere Icon")) {
                    Context->SpawnBillboard("/Engine/Editor/Icon/S_SkyAtmosphere.png");
                }

                ImGui::EndMenu();
            }

            ImGui::EndPopup();
        }

        ImGui::EndDisabled();

        ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##Search", "검색", mSearch.data(), mSearch.size());

        const ImGuiTextFilter Filter{mSearch.data()};
        const auto Actors{ActorSubsystem != nullptr ? ActorSubsystem->GetAllLevelActors() : Context->GetActorRefs()};
        const auto Selection{ActorSubsystem != nullptr ? ActorSubsystem->GetSelectedLevelActors() : Context->GetSelectedActors()};
        ImGuiStorage& ExpansionState{ *ImGui::GetStateStorage() };
        const auto Visible{ BuildActorRows(*Context, Actors, Filter, ExpansionState) };

        const bool CanEdit{Context->CanEditWorld()};
        bool DuplicateRequested{};
        bool DeleteRequested{};
        constexpr ImGuiTableFlags TableFlags{ImGuiTableFlags_Resizable | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY};
        const ImGuiWindow* Window{ImGui::GetCurrentWindow()};
        const float ContentX{ImGui::GetCursorPosX()};
        const float TableWidth{Window->InnerRect.GetWidth()};
        ImRect TableClip{Window->InnerRect};

        TableClip.ClipWith(Window->OuterRectClipped);
        ImGui::SetCursorScreenPos(ImVec2{Window->InnerRect.Min.x, ImGui::GetCursorScreenPos().y});
        ImGui::PushClipRect(TableClip.Min, TableClip.Max, false);

        if (ImGui::BeginTable("Actors", 3, TableFlags, {TableWidth, -ImGui::GetTextLineHeightWithSpacing()})) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("##Visibility", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize | ImGuiTableColumnFlags_NoHide, ImGui::GetFontSize());
            ImGui::TableSetupColumn("Item Label", ImGuiTableColumnFlags_WidthStretch | ImGuiTableColumnFlags_NoHide);
            ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("DirectionalLightActor").x);
            ImGui::TableHeadersRow();

            for (const auto& [Handle, Indent, ExpansionId] : Visible) {
                Engine::AActor* Actor{CoreUObject::Cast<Engine::AActor>(Context->ResolveObject(Handle))};

                if (Actor == nullptr) {
                    continue;
                }

                ImGui::PushID(Actor);

                const bool Selected{std::find(Selection.begin(), Selection.end(), Handle) != Selection.end()};

                ImGui::TableNextRow();
                ImGui::TableNextColumn();

                // 행 전체를 덮는 라벨보다 먼저 제출해야 버튼이 클릭을 먼저 받습니다.
                ImGui::BeginDisabled(!CanEdit);

                if (DrawVisibilityButton(Actor->IsVisible())) {
                    const bool ActorVisible{!Actor->IsVisible()};

                    Context->SetActorsVisible(Selected ? Selection : Core::TArray<CoreUObject::TObjectRef<Engine::AActor>>{Handle}, ActorVisible);
                }

                ImGui::EndDisabled();

                const float RowAlpha{ImGui::GetStyle().Alpha * (Actor->IsVisible() ? 1.0f : 0.5f)};
                bool Expanded{ !ExpansionId || ExpansionState.GetBool(*ExpansionId, true) };

                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, RowAlpha);
                ObjectRow::DrawLabel(*Context, Actor, Selected, Indent, ExpansionId ? &Expanded : nullptr);
                ImGui::PopStyleVar();

                const bool Toggled{ ExpansionId && ImGui::IsItemToggledOpen() };

                if (Toggled) {
                    ExpansionState.SetBool(*ExpansionId, Expanded);
                }

                if (!Toggled && ImGui::IsItemClicked()) {
                    const auto Anchor{Selection.empty() ? Visible.end() : std::ranges::find(Visible, Selection.back(), &FOutlinerRow::mActor)};

                    if (ImGui::GetIO().KeyCtrl) {
                        Context->ToggleActorSelection(Handle);
                    } else if (ImGui::GetIO().KeyShift && Anchor != Visible.end()) {
                        // 클릭한 액터가 마지막에 오도록 앵커 방향으로 범위를 수집합니다.
                        const auto Clicked{std::ranges::find(Visible, Handle, &FOutlinerRow::mActor)};
                        Core::TArray<CoreUObject::TObjectRef<Engine::AActor>> Range{};
                        const auto Step{Anchor <= Clicked ? 1 : -1};

                        for (auto Row{Anchor}; Row != Clicked; Row += Step) {
                            Range.push_back(Row->mActor);
                        }

                        Range.push_back(Handle);
                        if (ActorSubsystem != nullptr) {
                            ActorSubsystem->SetSelectedLevelActors(Range);
                        } else {
                            Context->SetSelectedActors(Range);
                        }
                    } else {
                        Context->SelectActor(Handle);
                    }
                }

                if (!Toggled && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    Context->FocusActor(Handle);
                    Context->OpenInSequencer(CoreUObject::Cast<Engine::ALevelSequenceActor>(Context->ResolveObject(Handle)));
                }

                if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !Selected) {
                    Context->SelectActor(Handle);
                }

                if (ImGui::BeginPopupContextItem("ActorMenu")) {
                    DuplicateRequested = ImGui::MenuItem("Duplicate", nullptr, false, CanEdit) || DuplicateRequested;
                    DeleteRequested = ImGui::MenuItem("Delete", "Del", false, CanEdit) || DeleteRequested;

                    Engine::USceneComponent* Root{Actor->GetRootComponent()};

                    if (Root != nullptr && Root->GetAttachParent() != nullptr && ImGui::MenuItem("Detach from Parent", nullptr, false, Context->CanAttachComponent(Root, nullptr))) {
                        Context->AttachComponent(Root, nullptr);
                    }

                    ImGui::Separator();

                    if (Context->CanSelectObject(Handle)) {
                        Editor::ActorTransformMenu::Draw(*Context);
                    }

                    if (ImGui::MenuItem("Use as PIE Camera", nullptr, false, CanEdit && Context->GetSelectedCamera() != nullptr)) {
                        Context->UseSelectedCamera();
                    }

                    ImGui::EndPopup();
                }

                ObjectRow::DrawAttachmentDragDrop(*Context, Actor);

                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, RowAlpha);
                ObjectRow::DrawType(Actor);
                ImGui::PopStyleVar();
                ImGui::PopID();
            }

            if (Visible.empty() && Filter.IsActive()) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextDisabled("검색 결과가 없습니다.");
            }

            if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered()) {
                Context->ClearSelection();
            }

			if (ImGui::BeginPopupContextWindow("OutlinerBackgroundMenu", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
				if (ImGui::MenuItem("New Vehicle...", nullptr, false, CanEdit)) {
					mOpenNewVehicleModal = true;
				}

				ImGui::EndPopup();
			}

            ImGui::EndTable();
        }

        ImGui::PopClipRect();
        ImGui::SetCursorPosX(ContentX);

        const bool DeletePressed{CanEdit && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive() && !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && ImGui::IsKeyPressed(ImGuiKey_Delete, false)};

        // 순회 중인 핸들 목록이 바뀌지 않도록 테이블을 닫은 뒤 적용합니다.
        if (DuplicateRequested) {
            if (ActorSubsystem != nullptr) {
                ActorSubsystem->DuplicateSelectedActors();
            } else {
                Context->DuplicateSelectedActors();
            }
        }

        if (DeleteRequested) {
            if (ActorSubsystem != nullptr) {
                ActorSubsystem->DeleteSelectedActors();
            } else {
                Context->DestroySelectedActor();
            }
        } else if (DeletePressed) {
            if (ActorSubsystem != nullptr) {
                ActorSubsystem->DeleteSelection();
            } else {
                Context->DestroySelection();
            }
        }

        const Engine::UCameraComponent* Camera{Context->GetWorld() != nullptr ? Context->GetWorld()->GetActiveCamera() : nullptr};

        ImGui::TextDisabled("%zu actors (%zu selected) | PIE Camera: %s", Actors.size(), Selection.size(), Camera != nullptr ? Camera->GetOwner()->GetName().c_str() : "None");

		DrawNewVehicleModal();
    }

    void Editor::FOutlinerWidget::DrawServerActors() {
        const auto& Snapshot{mPlaySession->GetServerWorld()};
        if (Snapshot.mRevision == 0) {
            ImGui::TextDisabled("Waiting for server world data");
            return;
        }

        ImGui::TextDisabled("%zu%s actors | tick %llu", Snapshot.mActors.size(), Snapshot.mActorsTruncated ? "+" : "", static_cast<unsigned long long>(Snapshot.mWorldTick));
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##Search", "검색", mSearch.data(), mSearch.size());
        const ImGuiTextFilter Filter{mSearch.data()};
        const auto* Selected{mPlaySession->GetSelectedServerActor()};
        if (ImGui::BeginChild("ServerActors")) {
            for (const auto& Actor : Snapshot.mActors) {
                if (Filter.IsActive()) {
                    const Core::FString SearchText{std::format("{} {}", Actor.mName.data(), Actor.mClassName.data())};
                    if (!Filter.PassFilter(SearchText.c_str())) {
                        continue;
                    }
                }
                const char* Id{reinterpret_cast<const char*>(Actor.mId.mBytes.data())};
                ImGui::PushID(Id, Id + Actor.mId.mBytes.size());
                const char* Name{Actor.mName.front() != '\0' ? Actor.mName.data() : Actor.mClassName.data()};
                if (ImGui::Selectable(Name, Selected == &Actor)) {
                    mPlaySession->SelectServerActor(Actor.mId);
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
    }

	void Editor::FOutlinerWidget::RefreshVehicleMeshCandidates() {
		mVehicleMeshCandidates.clear();
		mSelectedBodyMesh = -1;
		mSelectedWheelLeftMesh = -1;
		mSelectedWheelRightMesh = -1;

		Editor::FEditorContext* Context{GetEditorContext()};
		const Engine::FProject* Project{Context != nullptr ? Context->GetProject() : nullptr};
		const Asset::FAssetManager* Assets{Project != nullptr ? Project->GetAssets() : nullptr};

		if (Assets == nullptr) {
			return;
		}

		const std::filesystem::path& ContentRoot{Assets->GetContentRoot()};
		std::error_code Code{};

		if (!std::filesystem::is_directory(ContentRoot, Code)) {
			return;
		}

		for (const std::filesystem::directory_entry& Entry : std::filesystem::recursive_directory_iterator(ContentRoot, Code)) {
			if (Code) {
				break;
			}

			if (!Entry.is_regular_file(Code)) {
				continue;
			}

			const std::filesystem::path FullPath{Entry.path()};
			const std::filesystem::path RelativePath{std::filesystem::relative(FullPath, ContentRoot, Code)};
			if (Code) {
				continue;
			}

			const Core::FString RelativeUtf8{Core::FilePath::ToUtf8(RelativePath.generic_wstring())};
			if (RelativeUtf8.find("/Generated/") != Core::FString::npos || RelativeUtf8.starts_with("Maps/")) {
				continue;
			}

			Core::FString Extension{Core::FilePath::ToUtf8(FullPath.extension())};
			std::transform(Extension.begin(), Extension.end(), Extension.begin(), [](unsigned char Character) {
				return static_cast<char>(std::tolower(Character));
			});

			if (Extension == ".fbx") {
				mVehicleMeshCandidates.push_back({RelativeUtf8 + " [FBX]", FullPath});
			} else if (Extension == ".masset") {
				Asset::EAssetType Type{};
				Core::FString TypeError{};
				if (Asset::FAssetFile::GetType(FullPath, Type, TypeError) && Type == Asset::EAssetType::Mesh) {
					mVehicleMeshCandidates.push_back({RelativeUtf8 + " [StaticMesh]", FullPath});
				}
			}
		}

		std::sort(mVehicleMeshCandidates.begin(), mVehicleMeshCandidates.end(), [](const FVehicleMeshCandidate& Left, const FVehicleMeshCandidate& Right) {
			return Left.mLabel < Right.mLabel;
		});

		// 이전 선택 경로가 목록에 남아 있으면 인덱스를 복원
		for (Int32 Index{}; Index < static_cast<Int32>(mVehicleMeshCandidates.size()); ++Index) {
			const std::filesystem::path& Path{mVehicleMeshCandidates[static_cast<Index_t>(Index)].mFullPath};
			if (Path == mVehicleSettings.mBodyMeshSource) {
				mSelectedBodyMesh = Index;
			}
			if (Path == mVehicleSettings.mWheelLeftMeshSource) {
				mSelectedWheelLeftMesh = Index;
			}
			if (Path == mVehicleSettings.mWheelRightMeshSource) {
				mSelectedWheelRightMesh = Index;
			}
		}
	}

	void Editor::FOutlinerWidget::DrawNewVehicleModal() {
		Editor::FEditorContext* Context{GetEditorContext()};
		std::filesystem::path PreferredDirectory{};
		const bool RequestedFromContext{Context != nullptr && Context->ConsumeNewVehicleModalRequest(PreferredDirectory)};

		if (mOpenNewVehicleModal || RequestedFromContext) {
			RefreshVehicleMeshCandidates();
			mVehicleModalError.clear();

			// 요청 폴더가 있으면 해당 폴더의 차체와 바퀴 메시를 자동으로 미리 선택
			if (!PreferredDirectory.empty()) {
				Int32 FolderBody{-1};
				Int32 FolderWheelL{-1};
				Int32 FolderWheelR{-1};
				Int32 FolderWheelGeneric{-1};

				for (Int32 Index{}; Index < static_cast<Int32>(mVehicleMeshCandidates.size()); ++Index) {
					const std::filesystem::path& Candidate{mVehicleMeshCandidates[static_cast<Index_t>(Index)].mFullPath};
					std::error_code EqCode{};
					if (!std::filesystem::equivalent(Candidate.parent_path(), PreferredDirectory, EqCode) || EqCode) {
						continue;
					}

					Core::FString Stem{Core::FilePath::ToUtf8(Candidate.stem())};
					std::transform(Stem.begin(), Stem.end(), Stem.begin(), [](unsigned char Character) {
						return static_cast<char>(std::tolower(Character));
					});

					if (Stem.find("wheel_l") != Core::FString::npos && FolderWheelL < 0) {
						FolderWheelL = Index;
					} else if (Stem.find("wheel_r") != Core::FString::npos && FolderWheelR < 0) {
						FolderWheelR = Index;
					} else if (Stem.find("wheel") != Core::FString::npos && FolderWheelGeneric < 0) {
						FolderWheelGeneric = Index;
					} else if (Stem.find("body") != Core::FString::npos && FolderBody < 0) {
						FolderBody = Index;
					}
				}

				if (FolderBody >= 0) {
					mSelectedBodyMesh = FolderBody;
				}
				if (FolderWheelL >= 0) {
					mSelectedWheelLeftMesh = FolderWheelL;
				} else if (FolderWheelGeneric >= 0) {
					mSelectedWheelLeftMesh = FolderWheelGeneric;
				}
				if (FolderWheelR >= 0) {
					mSelectedWheelRightMesh = FolderWheelR;
				} else if (FolderWheelGeneric >= 0) {
					mSelectedWheelRightMesh = FolderWheelGeneric;
				}
			}

			ImGui::OpenPopup("New Vehicle");
			mOpenNewVehicleModal = false;
		}

		ImGui::SetNextWindowSize(ImVec2{540.0f, 0.0f}, ImGuiCond_Appearing);
		if (!ImGui::BeginPopupModal("New Vehicle", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
			return;
		}

		ImGui::InputText("Vehicle Name", mVehicleName.data(), mVehicleName.size());
		ImGui::SameLine();
		if (ImGui::Button("Refresh")) {
			RefreshVehicleMeshCandidates();
		}

		ImGui::Separator();

		const std::function<bool(const char*, Int32&)> DrawMeshCombo = [this](const char* Label, Int32& SelectedIndex) -> bool {
			const char* Preview{(SelectedIndex >= 0 && SelectedIndex < static_cast<Int32>(mVehicleMeshCandidates.size())) ? mVehicleMeshCandidates[static_cast<Index_t>(SelectedIndex)].mLabel.c_str() : "<Select FBX or StaticMesh>"};
			bool Changed{};

			if (ImGui::BeginCombo(Label, Preview)) {
				for (Int32 Index{}; Index < static_cast<Int32>(mVehicleMeshCandidates.size()); ++Index) {
					const bool IsSelected{SelectedIndex == Index};
					if (ImGui::Selectable(mVehicleMeshCandidates[static_cast<Index_t>(Index)].mLabel.c_str(), IsSelected)) {
						SelectedIndex = Index;
						Changed = true;
					}
					if (IsSelected) {
						ImGui::SetItemDefaultFocus();
					}
				}
				ImGui::EndCombo();
			}

			return Changed;
		};

		if (DrawMeshCombo("Body Mesh", mSelectedBodyMesh) && mSelectedBodyMesh >= 0) {
			const std::filesystem::path SelectedDir{mVehicleMeshCandidates[static_cast<Index_t>(mSelectedBodyMesh)].mFullPath.parent_path()};
			// 같은 폴더에 바퀴 후보 파일이 있으면 좌우 바퀴를 자동으로 채움
			if (mSelectedWheelLeftMesh < 0 || mSelectedWheelRightMesh < 0) {
				Int32 GenericWheel{-1};
				for (Int32 Index{}; Index < static_cast<Int32>(mVehicleMeshCandidates.size()); ++Index) {
					const std::filesystem::path& Candidate{mVehicleMeshCandidates[static_cast<Index_t>(Index)].mFullPath};
					if (Candidate.parent_path() != SelectedDir) {
						continue;
					}

					Core::FString Stem{Core::FilePath::ToUtf8(Candidate.stem())};
					std::transform(Stem.begin(), Stem.end(), Stem.begin(), [](unsigned char Character) {
						return static_cast<char>(std::tolower(Character));
					});

					if (Stem.find("wheel_l") != Core::FString::npos && mSelectedWheelLeftMesh < 0) {
						mSelectedWheelLeftMesh = Index;
					} else if (Stem.find("wheel_r") != Core::FString::npos && mSelectedWheelRightMesh < 0) {
						mSelectedWheelRightMesh = Index;
					} else if (Stem.find("wheel") != Core::FString::npos && GenericWheel < 0) {
						GenericWheel = Index;
					}
				}

				if (mSelectedWheelLeftMesh < 0 && GenericWheel >= 0) {
					mSelectedWheelLeftMesh = GenericWheel;
				}
				if (mSelectedWheelRightMesh < 0 && GenericWheel >= 0) {
					mSelectedWheelRightMesh = GenericWheel;
				}
			}
		}

		ImGui::Checkbox("Use Same Mesh for Left & Right Wheels", &mVehicleSettings.mUseSameWheelMesh);

		if (mVehicleSettings.mUseSameWheelMesh) {
			DrawMeshCombo("Wheel Mesh", mSelectedWheelLeftMesh);
			mSelectedWheelRightMesh = mSelectedWheelLeftMesh;
		} else {
			DrawMeshCombo("Wheel Left Mesh", mSelectedWheelLeftMesh);
			DrawMeshCombo("Wheel Right Mesh", mSelectedWheelRightMesh);
		}

		ImGui::Separator();
		ImGui::Checkbox("Auto-Fit Size & Wheel Offsets from Meshes", &mVehicleSettings.mAutoFitFromMeshes);
		ImGui::Checkbox("Attach Chase Camera & Drive Script (WASD / Space / R)", &mVehicleSettings.mAttachDriveScriptAndCamera);
		ImGui::DragFloat("Chassis Mass (kg)", &mVehicleSettings.mChassisMassKg, 25.0f, 100.0f, 20000.0f, "%.0f");

		if (!mVehicleSettings.mAutoFitFromMeshes) {
			ImGui::Separator();
			ImGui::TextDisabled("Manual Geometry Overrides (meters)");
			float Extent[3]{mVehicleSettings.mChassisBoxExtent.x, mVehicleSettings.mChassisBoxExtent.y, mVehicleSettings.mChassisBoxExtent.z};
			if (ImGui::DragFloat3("Chassis Half Extent", Extent, 0.05f, 0.1f, 20.0f, "%.2f")) {
				mVehicleSettings.mChassisBoxExtent = FVector{Extent[0], Extent[1], Extent[2]};
			}
			ImGui::DragFloat("Chassis Center Z", &mVehicleSettings.mChassisBoxCenterZ, 0.05f, 0.1f, 10.0f, "%.2f");
			ImGui::DragFloat("Wheel Radius", &mVehicleSettings.mWheelRadius, 0.02f, 0.1f, 5.0f, "%.3f");
			ImGui::DragFloat("Wheel Width", &mVehicleSettings.mWheelWidth, 0.02f, 0.05f, 3.0f, "%.3f");
			ImGui::DragFloat("Front Wheel X", &mVehicleSettings.mFrontWheelX, 0.05f, 0.1f, 10.0f, "%.3f");
			ImGui::DragFloat("Rear Wheel X", &mVehicleSettings.mRearWheelX, 0.05f, -10.0f, -0.1f, "%.3f");
			ImGui::DragFloat("Wheel Track Half Y", &mVehicleSettings.mWheelTrackHalfY, 0.05f, 0.2f, 10.0f, "%.3f");
			ImGui::DragFloat("Wheel Center Z", &mVehicleSettings.mWheelCenterZ, 0.02f, 0.05f, 5.0f, "%.3f");
		}

		if (ImGui::CollapsingHeader("Suspension Settings")) {
			ImGui::DragFloat("Wheel Mass (kg)", &mVehicleSettings.mWheelMassKg, 1.0f, 5.0f, 500.0f, "%.1f");
			ImGui::DragFloat("Max Compression (m)", &mVehicleSettings.mMaxCompression, 0.01f, 0.05f, 2.0f, "%.2f");
			ImGui::DragFloat("Max Droop (m)", &mVehicleSettings.mMaxDroop, 0.01f, 0.05f, 2.0f, "%.2f");
			ImGui::DragFloat("Spring Strength", &mVehicleSettings.mSpringStrength, 500.0f, 1000.0f, 200000.0f, "%.0f");
			ImGui::DragFloat("Damper Rate", &mVehicleSettings.mDamperRate, 100.0f, 0.0f, 50000.0f, "%.0f");
		}

		if (!mVehicleModalError.empty()) {
			ImGui::Spacing();
			ImGui::TextColored(ImVec4{0.96f, 0.35f, 0.35f, 1.0f}, "%s", mVehicleModalError.c_str());
		}

		ImGui::Spacing();
		ImGui::Separator();

		const bool HasBody{mSelectedBodyMesh >= 0 && mSelectedBodyMesh < static_cast<Int32>(mVehicleMeshCandidates.size())};
		const bool HasWheelLeft{mSelectedWheelLeftMesh >= 0 && mSelectedWheelLeftMesh < static_cast<Int32>(mVehicleMeshCandidates.size())};
		const bool HasWheelRight{mVehicleSettings.mUseSameWheelMesh || (mSelectedWheelRightMesh >= 0 && mSelectedWheelRightMesh < static_cast<Int32>(mVehicleMeshCandidates.size()))};
		const bool CanCreate{Context != nullptr && Context->CanEditWorld() && HasBody && HasWheelLeft && HasWheelRight};

		ImGui::BeginDisabled(!CanCreate);
		if (ImGui::Button("Create Vehicle", ImVec2{140.0f, 0.0f})) {
			mVehicleSettings.mName = mVehicleName[0] != '\0' ? Core::FString{mVehicleName.data()} : Core::FString{"Vehicle"};
			mVehicleSettings.mBodyMeshSource = mVehicleMeshCandidates[static_cast<Index_t>(mSelectedBodyMesh)].mFullPath;
			mVehicleSettings.mWheelLeftMeshSource = mVehicleMeshCandidates[static_cast<Index_t>(mSelectedWheelLeftMesh)].mFullPath;
			mVehicleSettings.mWheelRightMeshSource = mVehicleSettings.mUseSameWheelMesh
				? mVehicleSettings.mWheelLeftMeshSource
				: mVehicleMeshCandidates[static_cast<Index_t>(mSelectedWheelRightMesh)].mFullPath;

			Core::FString CreateError{};
			if (Context->CreateVehicle(mVehicleSettings, CreateError) != nullptr) {
				mVehicleModalError.clear();
				ImGui::CloseCurrentPopup();
			} else {
				mVehicleModalError = CreateError.empty() ? Core::FString{"Failed to create vehicle."} : CreateError;
			}
		}
		ImGui::EndDisabled();

		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2{100.0f, 0.0f})) {
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

}
