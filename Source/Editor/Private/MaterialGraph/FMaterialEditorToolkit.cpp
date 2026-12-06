/**
 * @file FMaterialEditorToolkit.cpp
 * @brief 머티리얼 속성·미리 보기·저장과 변경 확인을 제공하는 에셋 툴킷입니다.
 * @ingroup Editor
 */

#include "FMaterialEditorToolkit.h"
#include "FMaterialGraphDocument.h"
#include "Editor/FEditorToolkitHost.h"
#include "Core/FilePath.h"
#include "EditorStyle.h"
#include "Editor/FEditorContext.h"
#include "Editor/FEditorAssetCatalog.h"
#include "Editor/FAssetThumbnailCache.h"
#include "Engine/FProject.h"
#include "Engine/PrimitiveMesh.h"
#include "Asset/UMaterial.h"
#include "Asset/UTexture2D.h"
#include "CoreUObject/Reflection/NewObject.h"
#include "Renderer/Renderer.h"
#include "TGL/GraphEditor.h"
#include "Viewer/FMeshViewerContent.h"
#include <algorithm>
#include <imgui.h>
#include <algorithm>
#include <utility>

using namespace Editor;

FMaterialEditorToolkit::FMaterialEditorToolkit(FEditorContext* Context, const std::filesystem::path& Path, Asset::UMaterial* Material, FEditorAssetCatalog& Catalog, FAssetThumbnailCache& Thumbnails, FMessageBox& Messages)
	: FAssetEditorToolkit{Path, Asset::EAssetType::Material, "###MaterialEditor:" + Core::FilePath::ToGenericUtf8(Path)},
	  mContext{Context},
	  mMessages{Messages},
	  mEditingMaterial{Material},
	  mAssetCatalog{&Catalog},
	  mThumbnails{&Thumbnails},
	  mViewer{Context->GetRenderer(), Context->GetProject()->GetAssets(), true} {
    LoadLandscapeLayerDrafts();
    GetTab().SetIcon(EEditorIcon::Material, IM_COL32(64, 192, 64, 255));
    FEditorToolkitHost& Host{GetToolkitHost()};
    Host.AddWidget("Preview", "Viewport", [this](float) {
        DrawViewport();
    }, EEditorDockRegion::Left);
    Host.GetTabManager().FindTab("Preview")->SetWindowFlags(ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    Host.AddWidget("Graph", "Graph", [this](float) {
        DrawGraph();
    });
    Host.AddWidget("Details", "Details", [this](float) {
        DrawDetails();
    },
        EEditorDockRegion::Details);

    GetTab().SetCanCloseHandler([this]() {
        return RequestTabClose();
    });

    ResetGraph();
}

FMaterialEditorToolkit::~FMaterialEditorToolkit() = default;

void FMaterialEditorToolkit::UpdateEditor(float) {
    GetTab().SetName(EditorStyle::TabIconPadding + Core::FilePath::ToUtf8(GetAssetPath().stem()) + (mMaterialDirty ? "*" : "") + "###MaterialEditor:" + Core::FilePath::ToGenericUtf8(GetAssetPath()));

    if (mGraphNeedsPreview) {
        CompileGraphPreview();
    }
}

bool FMaterialEditorToolkit::SaveMaterial() {
    if (mEditingMaterial == nullptr) {
        return false;
    }

    auto& Assets{*mContext->GetProject()->GetAssets()};
    Core::TArray<Asset::FLandscapeMaterialLayer> PreviousLayers{};
    if (mLandscapeLayersDirty) {
        Core::TArray<Asset::FLandscapeMaterialLayer> Layers{};
        if (mUseLandscapeLayers) {
            Layers.reserve(mLandscapeLayerDrafts.size());
            for (const auto& Draft : mLandscapeLayerDrafts) {
                Layers.push_back({Core::FName{Draft.mName}, Draft.mAlbedoTexturePath, Draft.mNormalTexturePath, Draft.mTilesPerMeter});
            }
        }

        // 작업 중인 레이어는 편집기에 유지하고 저장할 때 네 레이어를 함께 적용합니다.
        PreviousLayers = mEditingMaterial->GetLandscapeLayers();
        if (!mEditingMaterial->SetLandscapeLayers(std::move(Layers))) {
            mMaterialError = "Landscape layers need distinct names, an albedo and normal texture for each layer, and positive tiling values.";
            return false;
        }
    }

    if ((mLandscapeLayersDirty && !mEditingMaterial->ResolveTexture(Assets, mMaterialError)) ||
        (mGraphDocument != nullptr && !ApplyGraph()) ||
        !Assets.SaveMaterial(GetAssetPath(), *mEditingMaterial, mMaterialError)) {
        if (mLandscapeLayersDirty) {
            mEditingMaterial->SetLandscapeLayers(std::move(PreviousLayers));
            Core::FString RestoreError{};
            mEditingMaterial->ResolveTexture(Assets, RestoreError);
        }
        return false;
    }

    mLandscapeLayersDirty = false;
    mMaterialDirty = false;
    NotifyChanged();
    mContext->AddLog("Saved " + Core::FilePath::ToUtf8(GetAssetPath()));

    return true;
}

bool FMaterialEditorToolkit::ApplyGraph() {
    if (!mGraphPendingApply) {
        return true;
    }

    if (!mGraphPreviewCurrent && !CompileGraphPreview()) {
        return false;
    }

    auto& Assets{*mContext->GetProject()->GetAssets()};
    Uint32 ErrorExpression{};
    if (!mEditingMaterial->SetMaterialGraph(mGraphPreview->GetMaterialGraph(), Assets, mMaterialError, ErrorExpression)) {
        mGraphDocument->SetDiagnostic(ErrorExpression, mMaterialError);
        return false;
    }

    mGraphPendingApply = false;
    NotifyChanged();

    return true;
}

bool FMaterialEditorToolkit::CompileGraphPreview() {
    mGraphNeedsPreview = false;
    mGraphPreviewCurrent = false;

    auto* Renderer{dynamic_cast<Renderer::FRenderer*>(mContext->GetRenderer())};
    Asset::FAssetManager& Assets{*mContext->GetProject()->GetAssets()};
    auto Candidate{CoreUObject::NewObject<Asset::UMaterial>()};
    Candidate->SetName(mEditingMaterial->GetName());
    Uint32 ErrorExpression{};

    if (!Candidate->SetMaterialGraph(mGraphDocument->GetGraph(), Assets, mMaterialError, ErrorExpression) || Renderer == nullptr || !Renderer->ValidateMaterialGraph(*Candidate, mMaterialError, ErrorExpression)) {
        if (mMaterialError.empty()) {
            mMaterialError = "The material graph renderer is unavailable.";
        }

        mGraphDocument->SetDiagnostic(ErrorExpression, mMaterialError);

        return false;
    }

    if (mGraphPreview == nullptr) {
        if (!mViewer.SetAsset(Candidate.get(), Asset::EAssetType::Material)) {
            mMaterialError = mViewer.GetError();

            return false;
        }

        mGraphPreview = std::move(Candidate);
        auto* Content{static_cast<Viewer::FMeshViewerContent*>(mViewer.GetContent())};
        mViewportError.clear();

        if (mPreviewPrimitive != Engine::EPrimitiveType::Sphere && !Content->SetMaterialPreviewPrimitive(mPreviewPrimitive, mViewportError)) {
            mPreviewPrimitive = Engine::EPrimitiveType::Sphere;
        }

        mNeedsFrame = true;
    } else if (!Assets.ApplyMaterialSettings(*mGraphPreview, *Candidate, mMaterialError)) {
        return false;
    }

    mGraphDocument->SetDiagnostic(Asset::FMaterialGraph::OutputId, {});
    mGraphPreviewCurrent = true;

    return true;
}

void FMaterialEditorToolkit::ResetGraph() {
    mGraphEditor.reset();
    mGraphDocument.reset();
    mGraphTextureReference.clear();
    mGraphTexturePath.clear();
    mGraphPendingApply = false;
    mGraphNeedsPreview = false;
    mGraphPreviewCurrent = false;
    mViewportError.clear();

    if (mEditingMaterial == nullptr) {
        mGraphPreview.reset();

        return;
    }

    if (const auto& Graph{mEditingMaterial->GetMaterialGraph()}) {
        mGraphDocument = std::make_unique<FMaterialGraphDocument>(*Graph);
        mGraphEditor = std::make_unique<TGL::FGraphEditor>(TGL::Canvas::EPinHoverStyle::Row);
        mGraphNeedsPreview = true;
    }

    if (!mViewer.SetAsset(mEditingMaterial, Asset::EAssetType::Material)) {
        mViewportError = mViewer.GetError();

        return;
    }

    mGraphPreview.reset();
    mPreviewPrimitive = Engine::EPrimitiveType::Sphere;
    mNeedsFrame = true;
}

void FMaterialEditorToolkit::TrackGraphEdit(const TGL::FEditResult& Edit) {
    if (Edit.mStatus == TGL::EEditStatus::Applied) {
        mMaterialDirty = true;
        mGraphPendingApply = true;
        mGraphNeedsPreview = true;
        mGraphPreviewCurrent = false;
    }

    if (!Edit.mMessage.empty()) {
        mMaterialError = Edit.mMessage;
    }
}

void FMaterialEditorToolkit::DrawGraph() {
    if (mEditingMaterial == nullptr) {
        return;
    }

    const bool CanEdit{mContext->CanEditWorld()};
    ImGui::BeginDisabled(!CanEdit);

    if (mGraphDocument == nullptr) {
        if (EditorStyle::Button("Create Graph")) {
            Asset::FMaterialGraph Graph{};
            Graph.mTwoSided = mEditingMaterial->IsTwoSided();
            mGraphDocument = std::make_unique<FMaterialGraphDocument>(Graph);
            mGraphEditor = std::make_unique<TGL::FGraphEditor>(TGL::Canvas::EPinHoverStyle::Row);
            TrackGraphEdit({TGL::EEditStatus::Applied});
        }

        ImGui::EndDisabled();

        return;
    }

    if (EditorStyle::Button("Compile Preview")) {
        CompileGraphPreview();
    }

    ImGui::SameLine();
    ImGui::BeginDisabled(!mGraphPendingApply);

    if (EditorStyle::Button("Apply")) {
        ApplyGraph();
    }

    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!mMaterialDirty);

    if (EditorStyle::Button("Save")) {
        SaveMaterial();
    }

    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::SameLine();

    if (EditorStyle::Button("Fit")) {
        mGraphEditor->Fit();
    }

    if (!mMaterialError.empty()) {
        ImGui::TextWrapped("%s", mMaterialError.c_str());
    }

    const auto ResolvePreview{[this](const TGL::FNodeView& Node) -> std::optional<TGL::FGraphEditor::FNodePreview> {
        const auto Property{std::ranges::find(Node.mProperties, "Texture", &TGL::FPropertyView::mKey)};
        if (Property == Node.mProperties.end()) {
            return std::nullopt;
        }

        const auto& Reference{std::get<std::string>(Property->mValue)};
        Core::FGuid Guid{Core::FGuid::Null()};
        if (!Core::FGuid::Parse(Reference, Guid)) {
            return TGL::FGraphEditor::FNodePreview{ImTextureID_Invalid, "No Texture"};
        }

        void* Thumbnail{mThumbnails->GetTextureThumbnail(Guid)};
        const ImTextureID Texture{Thumbnail != nullptr ? static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(Thumbnail)) : ImTextureID_Invalid};
        return TGL::FGraphEditor::FNodePreview{Texture, "No Preview"};
    }};

    const TGL::FGraphEvents Events{mGraphEditor->Draw("MaterialGraph", *mGraphDocument, *mGraphDocument, CanEdit ? mGraphDocument.get() : nullptr, {}, {}, true, ResolvePreview)};
    if (Events.mEdit) {
        TrackGraphEdit(*Events.mEdit);
    }
}

void FMaterialEditorToolkit::DrawGraphDetails() {
    const TGL::FEditResult Edit{mGraphEditor->DrawDetails(*mGraphDocument, mContext->CanEditWorld() ? mGraphDocument.get() : nullptr, [this](const TGL::FPropertyView& Property, TGL::FPropertyValue& Value) {
        const bool TextureObject{Property.mCustomEditor == "Texture Object"};
        if (!TextureObject && Property.mCustomEditor != "Texture") {
            return false;
        }

        Core::FString& Reference{std::get<std::string>(Value)};
        Asset::FAssetManager& Assets{*mContext->GetProject()->GetAssets()};

        if (Reference != mGraphTextureReference) {
            mGraphTextureReference = Reference;
            mGraphTexturePath.clear();
            Core::FGuid Guid{Core::FGuid::Null()};
            Core::FString Error{};

            if (!Reference.empty() && Core::FGuid::Parse(Reference, Guid)) {
                const auto Resolved{Assets.FindAssetPath(Guid, Error)};

                if (!Resolved.empty()) {
                    mGraphTexturePath = Assets.GetRelativePath(Resolved, Error);
                }
            }
        }

        Core::FString Path{mGraphTexturePath};

        const char* EmptyLabel{TextureObject || Property.mReadOnly ? "None" : "White (Default)"};
        if (!mAssetPicker.Draw(*mAssetCatalog, *mThumbnails, "Graph Texture", Path, Asset::EAssetType::Texture, {}, EmptyLabel, {}, false)) {
            return false;
        }

        if (Path.empty()) {
            Reference.clear();

            return true;
        }

        Asset::UTexture2D* Texture{Assets.LoadTexture(Core::FilePath::FromUtf8(Path), mMaterialError)};

        if (Texture == nullptr || !Texture->GetGuid().IsValid()) {
            return false;
        }

        Reference = Texture->GetGuid().ToString();

        return true;
    })};
    TrackGraphEdit(Edit);
}

std::optional<FMessageBox::FSavePrompt> FMaterialEditorToolkit::GetClosePrompt() {
    if (!mMaterialDirty || mEditingMaterial == nullptr) {
        return {};
    }

    return FMessageBox::FSavePrompt{"Material", "Save changes to " + Core::FilePath::ToUtf8(GetAssetPath().filename()) + "?", [this]() {
        const bool Saved{SaveMaterial()};

        if (!Saved) {
            GetTab().Open();
        }

        return Saved;
    }, [this]() {
        return ReloadMaterial();
    }};
}

bool FMaterialEditorToolkit::RequestTabClose() {
    auto Prompt{GetClosePrompt()};

    if (!Prompt) {
        return true;
    }

    mMessages.ConfirmSave({std::move(*Prompt)}, [this]() {
        GetTab().SetVisible(false);
    });

    return false;
}

bool FMaterialEditorToolkit::ReloadMaterial() {
    if (!mContext->GetProject()->GetAssets()->ReloadMaterial(GetAssetPath(), mMaterialError)) {
        GetTab().Open();

        return false;
    }

    LoadLandscapeLayerDrafts();
    mMaterialDirty = false;
    ResetGraph();

    return true;
}

void FMaterialEditorToolkit::RequestReload() {
    if (auto Prompt{GetClosePrompt()}) {
        Prompt->mDiscard = {};
        mMessages.ConfirmSave({std::move(*Prompt)}, [this]() {
            ReloadMaterial();
        });

        return;
    }

    ReloadMaterial();
}

bool FMaterialEditorToolkit::SetMaterialTexture(const Core::FString& Path) {
    Asset::FAssetManager* Assets{mContext->GetProject()->GetAssets()};

    if (!Path.empty() && Assets->LoadTexture(Core::FilePath::FromUtf8(Path), mMaterialError) == nullptr) {
        return false;
    }

    if (!mEditingMaterial->SetBaseColorTexturePath(Path) || !mEditingMaterial->ResolveTexture(*Assets, mMaterialError)) {
        if (mMaterialError.empty()) {
            mMaterialError = "Invalid texture path";
        }

        return false;
    }

    mMaterialError.clear();
    mMaterialDirty = true;

    return true;
}

bool FMaterialEditorToolkit::SetMaterialShader(const Core::FString& Path) {
    Asset::FAssetManager* Assets{mContext->GetProject()->GetAssets()};
    RenderCore::UShader* Shader{Path.empty() ? RenderCore::UShader::GetDefault() : RenderCore::UShader::FindBuiltin(Path)};

    if (Shader == nullptr) {
        Shader = Assets->LoadShader(Core::FilePath::FromUtf8(Path), mMaterialError);
    }

    if (Shader == nullptr) {
        return false;
    }

    auto Candidate{CoreUObject::NewObject<Asset::UMaterial>()};
    Candidate->SetTwoSided(mEditingMaterial->IsTwoSided());

    Renderer::FRenderer* Renderer{dynamic_cast<Renderer::FRenderer*>(mContext->GetRenderer())};

    if (!Candidate->SetShader(Shader) || Renderer == nullptr || Renderer->GetMaterialPipeline(*Candidate) == nullptr) {
        mMaterialError = "Cannot use this material shader. Check the shader diagnostics in the log.";

        return false;
    }

    mEditingMaterial->SetShader(Shader);
    mMaterialError.clear();
    mMaterialDirty = true;

    return true;
}

void FMaterialEditorToolkit::HandleCommands() {
    if (mEditingMaterial != nullptr && mMaterialDirty && mContext->CanEditWorld() && GetTab().IsFocused() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
        SaveMaterial();
    }
}

void FMaterialEditorToolkit::DrawViewport() {
    if (!GetTab().IsVisible()) {
        return;
    }

    auto* Content{static_cast<Viewer::FMeshViewerContent*>(mViewer.GetContent())};

    if (Content == nullptr || mEditingMaterial == nullptr) {
        ImGui::TextWrapped("%s", mViewportError.empty() ? "The preview material is unavailable." : mViewportError.c_str());
        return;
    }

    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);

    if (ImGui::BeginCombo("##PreviewMesh", Engine::PrimitiveName(mPreviewPrimitive).c_str())) {
        for (const Engine::EPrimitiveType Primitive : {Engine::EPrimitiveType::Sphere, Engine::EPrimitiveType::Cube, Engine::EPrimitiveType::Plane}) {
            const bool Selected{mPreviewPrimitive == Primitive};

            if (ImGui::Selectable(Engine::PrimitiveName(Primitive).c_str(), Selected) && !Selected && Content->SetMaterialPreviewPrimitive(Primitive, mViewportError)) {
                mPreviewPrimitive = Primitive;
                mNeedsFrame = true;
            }

            if (Selected) {
                ImGui::SetItemDefaultFocus();
            }
        }

        ImGui::EndCombo();
    }

    ImGui::SameLine();

    if (EditorStyle::Button("Reset View")) {
        mNeedsFrame = true;
    }

    if (!mViewportError.empty()) {
        ImGui::TextWrapped("%s", mViewportError.c_str());
    }

    const ImVec2 Size{ImGui::GetContentRegionAvail()};

    if (Size.x < 1.0f || Size.y < 1.0f) {
        return;
    }

    if (!mViewer.Resize(static_cast<Uint32>(Size.x), static_cast<Uint32>(Size.y))) {
        ImGui::TextUnformatted("Cannot resize the material viewport.");
        return;
    }

    ImGui::InvisibleButton("##MaterialViewport", Size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);

    const bool Hovered{ImGui::IsItemHovered()};
    const ImGuiIO& Input{ImGui::GetIO()};
    Viewer::FViewerCamera& Camera{mViewer.GetCamera()};

    if (mNeedsFrame || (Hovered && !Input.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F))) {
        Camera = Viewer::FViewerCamera{};
        mNeedsFrame = !mViewer.Fit(1.15f);
    }

    // 오른쪽 버튼을 누른 동안은 비행(제자리 시선 회전 + WASD/QE 이동, 휠은 속도 조절), 왼쪽은 궤도 회전, 가운데는 이동이다.
    const bool Flying{ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)};

    if (Flying) {
        Viewer::FFlyInput Fly{};

        Fly.mMouseDelta = {Input.MouseDelta.x, Input.MouseDelta.y};
        Fly.mWheel = Hovered ? Input.MouseWheel : 0.0f;
        Fly.mDeltaTime = Input.DeltaTime;
        Fly.mFast = Input.KeyShift;

        if (!Input.WantTextInput) {
            Fly.mForward = ImGui::IsKeyDown(ImGuiKey_W);
            Fly.mBackward = ImGui::IsKeyDown(ImGuiKey_S);
            Fly.mRight = ImGui::IsKeyDown(ImGuiKey_D);
            Fly.mLeft = ImGui::IsKeyDown(ImGuiKey_A);
            Fly.mUp = ImGui::IsKeyDown(ImGuiKey_E);
            Fly.mDown = ImGui::IsKeyDown(ImGuiKey_Q);
        }

        mFlyCamera.Update(Camera, Fly);
    } else if (ImGui::IsItemActive()) {
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)) {
            Camera.Pan({Input.MouseDelta.x, Input.MouseDelta.y}, Size.y);
        } else if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
            Camera.Orbit({Input.MouseDelta.x, Input.MouseDelta.y});
        }
    }

    if (Hovered && !Flying && Input.MouseWheel != 0.0f) {
        Camera.Zoom(Input.MouseWheel);
    }

    const ImVec2 Origin{ImGui::GetItemRectMin()};
    const ImVec2 End{ImGui::GetItemRectMax()};
    ImDrawList* DrawList{ImGui::GetWindowDrawList()};

    if (!mViewer.Render()) {
        DrawList->AddText(Origin, ImGui::GetColorU32(ImGuiCol_Text), "Cannot render the material viewport.");
        return;
    }

    const ImTextureRef Texture{static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(mViewer.GetNativeTexture()))};
    DrawList->AddImage(Texture, Origin, End);
}

void FMaterialEditorToolkit::DrawDetails() {
    if (mEditingMaterial == nullptr) {
        return;
    }

    ImGui::TextUnformatted(Core::FilePath::ToGenericUtf8(GetAssetPath()).c_str());
    ImGui::BeginDisabled(!mContext->CanEditWorld());

    if (EditorStyle::Button("Reload")) {
        RequestReload();
    }

    ImGui::Separator();

    if (mGraphDocument != nullptr) {
        ImGui::EndDisabled();
        DrawGraphDetails();

        return;
    }

    const RenderCore::UShader* Shader{mEditingMaterial->GetShader().Get()};

    if (ImGui::BeginCombo("Builtin Shader", Shader != nullptr ? Shader->GetName().c_str() : "Missing")) {
        for (RenderCore::UShader* Builtin : {RenderCore::UShader::GetDefault(), RenderCore::UShader::GetUnlit()}) {
            if (ImGui::Selectable(Builtin->GetName().c_str(), Shader == Builtin)) {
                SetMaterialShader(Builtin->GetSourcePath());
            }
        }

        ImGui::EndCombo();
    }

    Core::FString ShaderPath{mContext->GetProject()->GetAssets()->GetShaderPath(Shader)};

    if (mAssetPicker.Draw(*mAssetCatalog, *mThumbnails, "Shader Asset", ShaderPath, Asset::EAssetType::Shader)) {
        SetMaterialShader(ShaderPath);
    }

    auto Color{mEditingMaterial->GetBaseColor().ToArray()};

    if (ImGui::ColorEdit4("Base Color", Color.data()) && mEditingMaterial->SetBaseColor({Color[0], Color[1], Color[2], Color[3]})) {
        mMaterialDirty = true;
    }

    int BlendMode{static_cast<int>(mEditingMaterial->GetBlendMode())};

    if (ImGui::Combo("Blend Mode", &BlendMode, "Opaque\0Translucent\0Additive\0") && mEditingMaterial->SetBlendMode(static_cast<Asset::EBlendMode>(BlendMode))) {
        mMaterialDirty = true;
    }

    bool TwoSided{mEditingMaterial->IsTwoSided()};

    if (ImGui::Checkbox("Two Sided", &TwoSided)) {
        mEditingMaterial->SetTwoSided(TwoSided);
        mMaterialDirty = true;
    }

    Core::FString TexturePath{mEditingMaterial->GetBaseColorTexturePath()};

    if (mAssetPicker.Draw(*mAssetCatalog, *mThumbnails, "Base Color Texture", TexturePath, Asset::EAssetType::Texture)) {
        SetMaterialTexture(TexturePath);
    }

    Core::FString NormalPath{mEditingMaterial->GetNormalMapTexturePath()};

    if (mAssetPicker.Draw(*mAssetCatalog, *mThumbnails, "Normal Map", NormalPath, Asset::EAssetType::Texture)) {
        const Core::FString Previous{mEditingMaterial->GetNormalMapTexturePath()};

        if (mEditingMaterial->SetNormalMapTexturePath(NormalPath) && mEditingMaterial->ResolveTexture(*mContext->GetProject()->GetAssets(), mMaterialError)) {
            mMaterialDirty = true;
        } else {
            mEditingMaterial->SetNormalMapTexturePath(Previous);

            Core::FString RestoreError{};

            mEditingMaterial->ResolveTexture(*mContext->GetProject()->GetAssets(), RestoreError);
        }
    }

    float Specular{mEditingMaterial->GetSpecularStrength()};
    float Shininess{mEditingMaterial->GetShininess()};
    float NormalStrength{mEditingMaterial->GetNormalStrength()};

    if (ImGui::SliderFloat("Specular Strength", &Specular, 0.0f, 1.0f) && mEditingMaterial->SetSpecularStrength(Specular)) {
        mMaterialDirty = true;
    }

    if (!mEditingMaterial->GetPhysicallyBasedSurface().mEnabled && ImGui::SliderFloat("Shininess", &Shininess, 1.0f, 1024.0f, "%.1f", ImGuiSliderFlags_Logarithmic) && mEditingMaterial->SetShininess(Shininess)) {
        mMaterialDirty = true;
    }

    if (ImGui::SliderFloat("Normal Strength", &NormalStrength, 0.0f, 8.0f) && mEditingMaterial->SetNormalStrength(NormalStrength)) {
        mMaterialDirty = true;
    }

    auto Surface{mEditingMaterial->GetPhysicallyBasedSurface()};
    ImGui::TextUnformatted("Physically Based");
    ImGui::SameLine();
    bool SurfaceChanged{ImGui::Checkbox("##PhysicallyBasedSurface", &Surface.mEnabled)};
    bool TextureChanged{};
    if (Surface.mEnabled) {
        ImGui::TextUnformatted("ORM Texture");
        ImGui::SameLine();
        TextureChanged = mAssetPicker.Draw(*mAssetCatalog, *mThumbnails, "ORM Texture", Surface.mORMTexturePath, Asset::EAssetType::Texture, {}, "None", "Inherited", false);
        const bool HasORM{!Surface.mORMTexturePath.empty()};
        ImGui::TextUnformatted(HasORM ? "Roughness Scale" : "Roughness");
        ImGui::SameLine();
        SurfaceChanged |= ImGui::DragFloat("##SurfaceRoughness", &Surface.mRoughness, 0.01f, 0.0f, HasORM ? 8.0f : 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::TextUnformatted(HasORM ? "Metallic Scale" : "Metallic");
        ImGui::SameLine();
        SurfaceChanged |= ImGui::DragFloat("##SurfaceMetallic", &Surface.mMetallic, 0.01f, 0.0f, HasORM ? 8.0f : 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
        if (HasORM) {
            ImGui::TextUnformatted("Occlusion Strength");
            ImGui::SameLine();
            SurfaceChanged |= ImGui::SliderFloat("##SurfaceOcclusion", &Surface.mOcclusionStrength, 0.0f, 1.0f);
        }
        ImGui::TextUnformatted("UV Scale");
        ImGui::SameLine();
        SurfaceChanged |= ImGui::DragFloat("##SurfaceUVScale", &Surface.mUVScale, 0.01f, 0.001f, 1024.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);

        if (ImGui::TreeNode("World Aligned Layer")) {
            auto& Layer{Surface.mLayer};
            ImGui::TextUnformatted("Mask Texture");
            ImGui::SameLine();
            TextureChanged |= mAssetPicker.Draw(*mAssetCatalog, *mThumbnails, "Layer Mask Texture", Layer.mMaskTexturePath, Asset::EAssetType::Texture, {}, "None", "Inherited", false);
            if (!Layer.mMaskTexturePath.empty()) {
                int Channel{static_cast<int>(Layer.mMaskChannel)};
                ImGui::TextUnformatted("Mask Channel");
                ImGui::SameLine();
                if (ImGui::Combo("##LayerMaskChannel", &Channel, "Red\0Green\0Blue\0Alpha\0")) {
                    Layer.mMaskChannel = static_cast<Uint32>(Channel);
                    SurfaceChanged = true;
                }

                ImGui::TextUnformatted("Tiles per Meter");
                ImGui::SameLine();
                SurfaceChanged |= ImGui::DragFloat("##LayerTiles", &Layer.mTilesPerMeter, 0.01f, 0.001f, 1024.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::TextUnformatted("Mask Strength");
                ImGui::SameLine();
                SurfaceChanged |= ImGui::DragFloat("##LayerMaskStrength", &Layer.mMaskStrength, 0.01f, 0.0f, 32.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::TextUnformatted("Constant Color");
                ImGui::SameLine();
                SurfaceChanged |= ImGui::Checkbox("##LayerConstantColor", &Layer.mConstantColor);
                if (!Layer.mConstantColor) {
                    ImGui::TextUnformatted("Layer Texture");
                    ImGui::SameLine();
                    TextureChanged |= mAssetPicker.Draw(*mAssetCatalog, *mThumbnails, "Layer Color Texture", Layer.mColorTexturePath, Asset::EAssetType::Texture, {}, "Base Color Texture", "Inherited", false);
                }

                auto LayerColor{Layer.mColor.ToArray()};
                ImGui::TextUnformatted(Layer.mConstantColor ? "Layer Color" : "Layer Tint");
                ImGui::SameLine();
                if (ImGui::ColorEdit3("##LayerColor", LayerColor.data(), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR)) {
                    Layer.mColor = {LayerColor[0], LayerColor[1], LayerColor[2], 1.0f};
                    SurfaceChanged = true;
                }

                ImGui::TextUnformatted("Layer Roughness Scale");
                ImGui::SameLine();
                SurfaceChanged |= ImGui::DragFloat("##LayerRoughnessScale", &Layer.mRoughnessScale, 0.01f, 0.0f, 8.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
            }
            ImGui::TreePop();
        }
    }

    if (TextureChanged || SurfaceChanged) {
        const auto Previous{mEditingMaterial->GetPhysicallyBasedSurface()};
        const bool Resolve{TextureChanged || Previous.mEnabled != Surface.mEnabled || Previous.mLayer.mConstantColor != Surface.mLayer.mConstantColor};
        if (mEditingMaterial->SetPhysicallyBasedSurface(std::move(Surface)) && (!Resolve || mEditingMaterial->ResolveTexture(*mContext->GetProject()->GetAssets(), mMaterialError))) {
            mMaterialDirty = true;
        } else {
            mEditingMaterial->SetPhysicallyBasedSurface(Previous);
            Core::FString RestoreError{};
            mEditingMaterial->ResolveTexture(*mContext->GetProject()->GetAssets(), RestoreError);
        }
    }

    DrawLandscapeLayerDetails();
    ImGui::EndDisabled();

    if (!mMaterialError.empty()) {
        ImGui::TextWrapped("%s", mMaterialError.c_str());
    }
}

void FMaterialEditorToolkit::LoadLandscapeLayerDrafts() {
    if (mEditingMaterial == nullptr) {
        return;
    }

    constexpr Core::TStaticArray<const char*, Asset::UMaterial::LandscapeLayerCount> DefaultNames{
        "Grass", "Dirt", "Rock", "Sand",
    };
    const auto& Layers{mEditingMaterial->GetLandscapeLayers()};

    mUseLandscapeLayers = !Layers.empty();
    mLandscapeLayersDirty = false;
    for (Index_t Index{}; Index < mLandscapeLayerDrafts.size(); ++Index) {
        auto& Draft{mLandscapeLayerDrafts[Index]};
        if (mUseLandscapeLayers) {
            const auto& Layer{Layers[Index]};
            Draft = {Layer.mLayerName.ToString(), Layer.mAlbedoTexturePath, Layer.mNormalTexturePath, Layer.mTilesPerMeter};
        } else {
            Draft = {DefaultNames[Index]};
        }
    }
}

void FMaterialEditorToolkit::DrawLandscapeLayerDetails() {
    if (!ImGui::CollapsingHeader("Landscape Layers")) {
        return;
    }

    bool Changed{ImGui::Checkbox("Use Landscape Layers", &mUseLandscapeLayers)};
    if (mUseLandscapeLayers) {
        for (Index_t Index{}; Index < mLandscapeLayerDrafts.size(); ++Index) {
            auto& Layer{mLandscapeLayerDrafts[Index]};
            ImGui::PushID(static_cast<int>(Index));
            if (ImGui::TreeNode("Landscape Layer", "%s", Layer.mName.empty() ? "Unnamed Layer" : Layer.mName.c_str())) {
                Core::TArray<char> NameBuffer(std::max<std::size_t>(256, Layer.mName.size() + 1));
                std::copy(Layer.mName.begin(), Layer.mName.end(), NameBuffer.begin());
                if (ImGui::InputText("Layer Name", NameBuffer.data(), NameBuffer.size())) {
                    Layer.mName = NameBuffer.data();
                    Changed = true;
                }
                Changed |= mAssetPicker.Draw(*mAssetCatalog, *mThumbnails, "Albedo", Layer.mAlbedoTexturePath, Asset::EAssetType::Texture);
                Changed |= mAssetPicker.Draw(*mAssetCatalog, *mThumbnails, "Normal", Layer.mNormalTexturePath, Asset::EAssetType::Texture);
                Changed |= ImGui::InputFloat("Tiles per Meter", &Layer.mTilesPerMeter);
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }

    mLandscapeLayersDirty |= Changed;
    mMaterialDirty |= Changed;
}
