#include "Widgets/SNexusPanel.h"
#include "Bridge/NexusBridgeProcess.h"
#include "Bridge/NexusSettings.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Editor/NexusEditorContext.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SOverlay.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "Misc/MessageDialog.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "DragAndDrop/ActorDragDropOp.h"
#include "Widgets/Images/SImage.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "ImageUtils.h"
#include "Misc/Base64.h"

namespace NexusVisual
{
    static FLinearColor Color(const TCHAR* Hex) { return FLinearColor(FColor::FromHex(Hex)); }
    static const FLinearColor Gold = Color(TEXT("F3C653"));
    static const FLinearColor Text = Color(TEXT("E7EAF0"));
    static const FLinearColor Muted = Color(TEXT("939BAA"));
    static const FLinearColor Green = Color(TEXT("68CFA3"));
    static FSlateFontInfo Font(int32 Size, bool Bold = false)
    { return FCoreStyle::GetDefaultFontStyle(Bold ? "Bold" : "Regular", Size); }

    static FString FenceMarker(const FString& Line)
    {
        const FString Trimmed = Line.TrimStart();
        if (Trimmed.IsEmpty() || (Trimmed[0] != '`' && Trimmed[0] != '~')) return FString();
        int32 Count = 0;
        while (Count < Trimmed.Len() && Trimmed[Count] == Trimmed[0]) ++Count;
        return Count >= 3 ? Trimmed.Left(Count) : FString();
    }
    static bool ClosesFence(const FString& Line, const FString& Fence)
    {
        const FString Trimmed = Line.TrimStart();
        const FString Marker = FenceMarker(Line);
        return !Fence.IsEmpty() && Marker.StartsWith(Fence) && Trimmed.Mid(Marker.Len()).TrimStartAndEnd().IsEmpty();
    }

    static FString GetProviderUnavailableReason(const TSharedPtr<FNexusProvider>& P)
    {
        if (!P || P->bAvailable) return FString();
        if (P->Transport == TEXT("relay") || P->AccountKind == TEXT("relay"))
        {
            return TEXT("bağlantı çevrimdışı");
        }
        if (!P->bInstalled)
        {
            return TEXT("CLI bulunamadı");
        }
        if (P->AccountKind == TEXT("api"))
        {
            return TEXT("hesap girişi gerekli");
        }
        if (P->AccountKind == TEXT("signed_out") || P->Status.Contains(TEXT("Login"), ESearchCase::IgnoreCase) || P->Status.Contains(TEXT("Account"), ESearchCase::IgnoreCase))
        {
            if (!P->LoginHint.IsEmpty())
            {
                return FString::Printf(TEXT("login gerekli (%s)"), *P->LoginHint);
            }
            return TEXT("login gerekli");
        }
        if (P->Status.Contains(TEXT("timed out"), ESearchCase::IgnoreCase) || P->LastError.Contains(TEXT("timed out"), ESearchCase::IgnoreCase))
        {
            return TEXT("zaman aşımı");
        }
        if (!P->LastError.IsEmpty())
        {
            return P->LastError;
        }
        if (!P->Status.IsEmpty())
        {
            return P->Status;
        }
        return TEXT("kullanılamıyor");
    }
}

namespace NexusContext
{
    static int32 GetBudgetBytes()
    {
        if (const auto Settings = GetDefault<UNexusSettings>())
        {
            return FMath::Clamp(Settings->ContextBudgetKB, 4, 128) * 1024;
        }
        return 32 * 1024;
    }

    static int32 Size(const TSharedRef<FJsonObject>& Context)
    {
        FString Json;
        FJsonSerializer::Serialize(Context, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json));
        return FTCHARToUTF8(*Json).Length();
    }

    static void Trim(const TSharedRef<FJsonObject>& Context)
    {
        const int32 BudgetBytes = GetBudgetBytes();
        const int32 OriginalBytes = Size(Context);
        if (OriginalBytes <= BudgetBytes) return;
        Context->RemoveField(TEXT("_context_budget"));
        auto Budget = MakeShared<FJsonObject>();
        Budget->SetBoolField(TEXT("truncated"), true);
        Budget->SetNumberField(TEXT("original_bytes"), OriginalBytes);
        Budget->SetNumberField(TEXT("budget_bytes"), BudgetBytes);
        Context->SetObjectField(TEXT("_context_budget"), Budget);
        int32 Omitted = 0;
        Budget->SetNumberField(TEXT("omitted_items"), Omitted);
        while (Size(Context) > BudgetBytes)
        {
            FString Key;
            for (const TCHAR* Candidate : {TEXT("output_log"), TEXT("selected_actors")})
                if (Context->HasField(Candidate)) { Key = Candidate; break; }
            if (Key.IsEmpty())
            {
                int32 Largest = -1;
                for (const auto& Field : Context->Values)
                {
                    if (Field.Key == TEXT("attachments") || Field.Key == TEXT("_context_budget")) continue;
                    auto Single = MakeShared<FJsonObject>();
                    Single->SetField(Field.Key, Field.Value);
                    const int32 Bytes = Size(Single);
                    if (Bytes > Largest) { Largest = Bytes; Key = Field.Key; }
                }
                if (Key.IsEmpty()) Key = TEXT("attachments");
            }
            const TArray<TSharedPtr<FJsonValue>>* Array;
            if (Context->TryGetArrayField(Key, Array) && !Array->IsEmpty())
            {
                auto Remaining = *Array;
                Remaining.Pop();
                Context->SetArrayField(Key, Remaining);
            }
            else Context->RemoveField(Key);
            Budget->SetNumberField(TEXT("omitted_items"), ++Omitted);
        }
    }

    static TArray<TSharedPtr<FJsonValue>> FromDrag(const FDragDropEvent& Event)
    {
        TArray<TSharedPtr<FJsonValue>> Result;
        if (auto Assets = Event.GetOperationAs<FAssetDragDropOp>())
        {
            for (const FAssetData& Asset : Assets->GetAssets())
            {
                if (!Asset.IsValid()) continue;
                auto Entry = MakeShared<FJsonObject>();
                Entry->SetStringField(TEXT("kind"), TEXT("asset"));
                Entry->SetStringField(TEXT("label"), Asset.AssetName.ToString());
                Entry->SetStringField(TEXT("path"), Asset.GetSoftObjectPath().ToString());
                Entry->SetStringField(TEXT("class"), Asset.AssetClassPath.ToString());
                Result.Add(MakeShared<FJsonValueObject>(Entry));
            }
        }
        else if (auto Actors = Event.GetOperationAs<FActorDragDropOp>())
        {
            for (const auto& WeakActor : Actors->Actors)
            {
                const AActor* Actor = WeakActor.Get();
                if (!Actor) continue;
                auto Entry = MakeShared<FJsonObject>();
                Entry->SetStringField(TEXT("kind"), TEXT("actor"));
                Entry->SetStringField(TEXT("label"), Actor->GetActorLabel());
                Entry->SetStringField(TEXT("path"), Actor->GetPathName());
                Entry->SetStringField(TEXT("class"), Actor->GetClass()->GetPathName());
                Result.Add(MakeShared<FJsonValueObject>(Entry));
            }
        }
        return Result;
    }
}

void SNexusPanel::BuildVisualStyle()
{
    using namespace NexusVisual;
    BackgroundBrush = FSlateRoundedBoxBrush(Color(TEXT("101216")), 0.0f);
    SurfaceBrush = FSlateRoundedBoxBrush(Color(TEXT("171B22")), 10.0f, Color(TEXT("282E39")), 1.0f);
    CardBrush = FSlateRoundedBoxBrush(Color(TEXT("1A1F28")), 10.0f, Color(TEXT("2C3442")), 1.0f);
    UserCardBrush = FSlateRoundedBoxBrush(Color(TEXT("20242B")), 10.0f, Color(TEXT("494132")), 1.0f);
    SelectedBrush = FSlateRoundedBoxBrush(Color(TEXT("2A261C")), 8.0f, Color(TEXT("65532E")), 1.0f);
    QuietButtonStyle = FButtonStyle()
        .SetNormal(FSlateRoundedBoxBrush(Color(TEXT("242A34")), 7.0f))
        .SetHovered(FSlateRoundedBoxBrush(Color(TEXT("343D4C")), 7.0f))
        .SetPressed(FSlateRoundedBoxBrush(Color(TEXT("1C222C")), 7.0f))
        .SetDisabled(FSlateRoundedBoxBrush(Color(TEXT("191D24")), 7.0f))
        .SetNormalPadding(FMargin(10, 6)).SetPressedPadding(FMargin(10, 6));
    PrimaryButtonStyle = QuietButtonStyle;
    PrimaryButtonStyle.SetNormal(FSlateRoundedBoxBrush(Gold, 7.0f))
        .SetHovered(FSlateRoundedBoxBrush(Color(TEXT("FFDA79")), 7.0f))
        .SetPressed(FSlateRoundedBoxBrush(Color(TEXT("CFA73F")), 7.0f));
    ComposerStyle = FAppStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
    ComposerStyle.SetBackgroundImageNormal(FSlateRoundedBoxBrush(Color(TEXT("13171E")), 7.0f))
        .SetBackgroundImageHovered(FSlateRoundedBoxBrush(Color(TEXT("161C25")), 7.0f, Color(TEXT("414A59")), 1.0f))
        .SetBackgroundImageFocused(FSlateRoundedBoxBrush(Color(TEXT("161C25")), 7.0f, Gold, 1.0f))
        .SetBackgroundImageReadOnly(FSlateRoundedBoxBrush(FLinearColor::Transparent, 0.0f))
        .SetForegroundColor(Text).SetFont(Font(11)).SetPadding(FMargin(12, 10));
    MessageStyle = ComposerStyle;
    MessageStyle.SetBackgroundImageNormal(FSlateRoundedBoxBrush(FLinearColor::Transparent, 0.0f))
        .SetBackgroundImageFocused(FSlateRoundedBoxBrush(FLinearColor::Transparent, 0.0f)).SetPadding(FMargin(0));
    CodeStyle = MessageStyle;
    CodeStyle.SetFont(FCoreStyle::GetDefaultFontStyle("Mono", 10));
}

void SNexusPanel::Construct(const FArguments&)
{
    BuildVisualStyle();
    Bridge = MakeShared<FNexusBridgeClient>();
    Workspace = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
    Conversation = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
    ConversationTitle = TEXT("New conversation");
    Log.Empty();
    Turns.Empty();
    FString Saved;
    TSharedPtr<FJsonObject> Previous;
    if (FFileHelper::LoadFileToString(Saved, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MotionSmithNexus/panel.json"))) &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Saved), Previous) && Previous.IsValid())
    {
        Previous->TryGetBoolField(TEXT("allow_edits"), bAllowWrites);
        FString SavedWorkspace;
        if (Previous->TryGetStringField(TEXT("workspace"), SavedWorkspace) && !SavedWorkspace.IsEmpty())
        {
            SavedWorkspace = FPaths::ConvertRelativePathToFull(SavedWorkspace);
            if (FPaths::DirectoryExists(SavedWorkspace))
            {
                Workspace = SavedWorkspace;
            }
        }
        const TSharedPtr<FJsonObject>* Options;
        if (Previous->TryGetObjectField(TEXT("provider_options"), Options))
            for (const auto& Pair : (*Options)->Values)
            {
                const auto Entry = Pair.Value->AsObject();
                FString Model, Effort;
                if (Entry && Entry->TryGetStringField(TEXT("model"), Model)) ModelChoices.Add(FString(Pair.Key.ToView()), Model);
                if (Entry && Entry->TryGetStringField(TEXT("effort"), Effort)) EffortChoices.Add(FString(Pair.Key.ToView()), Effort);
            }
    }
    using namespace NexusVisual;
    auto DetailButton = [this](const TCHAR* Label, const TCHAR* Page) -> TSharedRef<SWidget>
    {
        const FString Target(Page);
        return SNew(SButton).ButtonStyle(&QuietButtonStyle)
            .OnClicked_Lambda([this, Target]()
            {
                DetailsPage = DetailsPage == Target ? FString() : Target;
                if (DetailsPage == TEXT("Activity")) RefreshDiagnostics();
                if (DetailsPage == TEXT("Context")) RefreshContextPreview();
                return FReply::Handled();
            })
            [ SNew(STextBlock).Text(FText::FromString(Label)).Font(Font(9))
                .ColorAndOpacity_Lambda([this, Target]() { return DetailsPage == Target ? Gold : Muted; }) ];
    };
    InitializePresets();
    ChildSlot
    [
        SNew(SBorder).BorderImage(&BackgroundBrush).Padding(12).Clipping(EWidgetClipping::ClipToBounds)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                [ SNew(STextBlock).Text(FText::FromString(TEXT("MOTIONSMITH  NEXUS")))
                    .Font(Font(14, true)).ColorAndOpacity(Gold).AutoWrapText(true) ]
                + SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
                [ SNew(SButton).ButtonStyle(&QuietButtonStyle).OnClicked(this, &SNexusPanel::ToggleBridge)
                    .IsEnabled_Lambda([this]() { const auto P = FNexusBridgeProcess::Get(); return P && !P->IsSwitching() && Turns.IsEmpty() && !bSubmitting && !bTaskActionBusy && PendingApprovals.IsEmpty() && !bApprovalsBusy; })
                    .ToolTipText(FText::FromString(TEXT("Turn the local bridge on or off. Available when no task or approval is active.")))
                    [ SNew(STextBlock).Font(Font(9, true))
                        .Text_Lambda([this]()
                        {
                            const auto Process = FNexusBridgeProcess::Get();
                            return FText::FromString(Process && !Process->IsEnabled() ? TEXT("BRIDGE OFF  /  ON")
                                : bBridgeOnline ? TEXT("BRIDGE ONLINE  /  OFF") : TEXT("BRIDGE  /  RETRY"));
                        })
                        .ColorAndOpacity_Lambda([this]() { return bBridgeOnline ? Green : Muted; }) ] ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
            [ SNew(SBox).MaxDesiredHeight(240)
                .Visibility_Lambda([this]() { return RecoveryItems.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
                [ SNew(SScrollBox) + SScrollBox::Slot()[ SAssignNew(RecoveryContainer, SVerticalBox) ] ] ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
            [
                SNew(SWrapBox).UseAllottedSize(true)
                + SWrapBox::Slot().Padding(0, 0, 6, 6)
                [ SNew(SBox).WidthOverride(170)
                    [ SAssignNew(ProviderBox, SComboBox<TSharedPtr<FNexusProvider>>)
                        .OptionsSource(&Providers).ButtonStyle(&QuietButtonStyle).MaxListHeight(320)
                        .IsEnabled_Lambda([this]() { return Turns.IsEmpty() && !bSubmitting && !bHistoryBusy; })
                        .OnGenerateWidget_Lambda([](TSharedPtr<FNexusProvider> P) -> TSharedRef<SWidget>
                        {
                            if (!P) return SNullWidget::NullWidget;
                            return SNew(SBox).WidthOverride(280)
                                [ SNew(SVerticalBox)
                                    + SVerticalBox::Slot().AutoHeight().Padding(8, 6)
                                    [ SNew(STextBlock).Text(FText::FromString(P->Label)).Font(Font(10, true))
                                        .ColorAndOpacity(P->bAvailable ? Text : Muted) ]
                                    + SVerticalBox::Slot().AutoHeight().Padding(8, 0, 8, 6)
                                    [ SNew(STextBlock).Text(FText::FromString(P->bAvailable ? P->Status : GetProviderUnavailableReason(P)))
                                        .Font(Font(8)).ColorAndOpacity(Muted).AutoWrapText(true) ] ];
                        })
                        .OnSelectionChanged_Lambda([this](TSharedPtr<FNexusProvider> P, ESelectInfo::Type)
                        {
                            if (!P) return;
                            if (!P->bAvailable) { if (Selected) ProviderBox->SetSelectedItem(Selected); else ProviderBox->ClearSelection(); return; }
                            Selected = P; RebuildModels(); RebuildAgents();
                        })
                        [ SNew(STextBlock).Font(Font(10, true)).ColorAndOpacity(Text)
                            .Text_Lambda([this]() { return FText::FromString(Selected ? Selected->Label : TEXT("Select agent")); }) ] ] ]
                + SWrapBox::Slot().Padding(0, 0, 6, 6)
                [ SNew(SButton).ButtonStyle(&QuietButtonStyle).OnClicked(this, &SNexusPanel::NewConversation)
                    .IsEnabled_Lambda([this]() { return Turns.IsEmpty() && !bSubmitting && !bHistoryBusy; })
                    [ SNew(STextBlock).Text(FText::FromString(TEXT("+ New chat"))).Font(Font(9)).ColorAndOpacity(Text) ] ]
                + SWrapBox::Slot().Padding(0, 0, 6, 6)
                [ SNew(SButton).ButtonStyle(&QuietButtonStyle).OnClicked(this, &SNexusPanel::CopyConversation)
                    .IsEnabled_Lambda([this]() { return !Log.IsEmpty(); })
                    .ToolTipText(FText::FromString(TEXT("Copy the entire conversation, including tool calls and results.")))
                    [ SNew(STextBlock).Text(FText::FromString(TEXT("Copy chat"))).Font(Font(9)).ColorAndOpacity(Text) ] ]
                + SWrapBox::Slot().Padding(0, 0, 6, 6)[ DetailButton(TEXT("History"), TEXT("History")) ]
                + SWrapBox::Slot().Padding(0, 0, 6, 6)[ DetailButton(TEXT("Connections"), TEXT("Connections")) ]
                + SWrapBox::Slot().Padding(0, 0, 6, 6)[ DetailButton(TEXT("Activity"), TEXT("Activity")) ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
            [ SAssignNew(ModelControls, SVerticalBox).IsEnabled_Lambda([this]() { return Turns.IsEmpty() && !bSubmitting && !bHistoryBusy; }) ]
            + SVerticalBox::Slot().FillHeight(1)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1)
                [
                    SNew(SVerticalBox).Visibility_Lambda([this]()
                    { return !DetailsPage.IsEmpty() && GetCachedGeometry().GetLocalSize().X < 640 ? EVisibility::Collapsed : EVisibility::Visible; })
                    + SVerticalBox::Slot().FillHeight(1).Padding(0, 0, 0, 10)
                    [
                        SNew(SBorder).BorderImage(&SurfaceBrush).Padding(12).Clipping(EWidgetClipping::ClipToBounds)
                        [
                            SNew(SOverlay).Clipping(EWidgetClipping::ClipToBounds)
                            + SOverlay::Slot()
                            [ SAssignNew(ChatScroll, SScrollBox).Clipping(EWidgetClipping::ClipToBounds)
                                + SScrollBox::Slot()[ SAssignNew(MessageList, SVerticalBox) ] ]
                            + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
                            [ SNew(SVerticalBox)
                                .Visibility_Lambda([this]() { return DisplayedMessages == 0 ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
                                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                                [ SNew(STextBlock).Text(FText::FromString(TEXT("What are we creating?"))).Font(Font(17, true))
                                    .ColorAndOpacity(Text).WrapTextAt(260).Justification(ETextJustify::Center) ]
                                + SVerticalBox::Slot().AutoHeight().Padding(0, 8).HAlign(HAlign_Center)
                                [ SNew(STextBlock).Text(FText::FromString(TEXT("Ask about the scene, build an animation,\nor describe the next change.")))
                                    .Font(Font(10)).ColorAndOpacity(Muted).WrapTextAt(260).Justification(ETextJustify::Center) ] ]
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
                    [ SNew(SBox).MaxDesiredHeight(230)
                        [ SNew(SScrollBox).Clipping(EWidgetClipping::ClipToBounds)
                            + SScrollBox::Slot()[ SAssignNew(ApprovalContainer, SVerticalBox) ] ] ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SBorder).BorderImage(&CardBrush).Padding(10)
                        [
                            SNew(SVerticalBox)
                            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
                            [
                                SNew(SHorizontalBox)
                                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0)
                                [
                                    SNew(STextBlock).Text(FText::FromString(TEXT("Preset:"))).Font(Font(9)).ColorAndOpacity(Muted)
                                ]
                                + SHorizontalBox::Slot().FillWidth(1.0f)
                                [
                                    SAssignNew(PresetBox, SComboBox<TSharedPtr<FNexusPreset>>)
                                    .OptionsSource(&Presets)
                                    .ButtonStyle(&QuietButtonStyle)
                                    .MaxListHeight(380)
                                    .OnGenerateWidget_Lambda([](TSharedPtr<FNexusPreset> P) -> TSharedRef<SWidget>
                                    {
                                        if (!P) return SNullWidget::NullWidget;
                                        return SNew(SBox).WidthOverride(320)
                                            [
                                                SNew(SVerticalBox)
                                                + SVerticalBox::Slot().AutoHeight().Padding(6, 4)
                                                [
                                                    SNew(STextBlock).Text(FText::FromString(P->Name)).Font(Font(9, true)).ColorAndOpacity(Text)
                                                ]
                                                + SVerticalBox::Slot().AutoHeight().Padding(6, 0, 6, 4)
                                                [
                                                    SNew(STextBlock).Text(FText::FromString(P->Role + TEXT(" · ") + P->Description))
                                                        .Font(Font(8)).ColorAndOpacity(Muted).AutoWrapText(true)
                                                ]
                                            ];
                                    })
                                    .OnSelectionChanged_Lambda([this](TSharedPtr<FNexusPreset> P, ESelectInfo::Type)
                                    {
                                        if (!P) return;
                                        SelectedPreset = P;
                                        if (PromptBox)
                                        {
                                            PromptBox->SetText(FText::FromString(P->PromptTemplate));
                                        }
                                        // A preset may request Edit mode, but only for a provider that can write (ADR-003).
                                        bAllowWrites = P->bAllowWrites && Selected && Selected->bAvailable && Selected->bCanWrite;
                                        bIncludeContext = P->bIncludeContext;
                                        bIncludeErrors = P->bIncludeErrors;
                                        SaveConversation();
                                        SyncWritePolicy(FNexusResponse());
                                        InvalidateContextPreview();
                                    })
                                    [
                                        SNew(STextBlock).Font(Font(9, true)).ColorAndOpacity(SelectedPreset ? Gold : Text)
                                            .Text_Lambda([this]() { return FText::FromString(SelectedPreset ? SelectedPreset->Name : TEXT("Select a preset...")); })
                                    ]
                                ]
                                + SHorizontalBox::Slot().AutoWidth().Padding(6, 0, 0, 0)
                                [
                                    SNew(SButton).ButtonStyle(&QuietButtonStyle)
                                    .IsEnabled_Lambda([this]() { return SelectedPreset != nullptr; })
                                    .ToolTipText(FText::FromString(TEXT("Clear selected preset")))
                                    .OnClicked_Lambda([this]()
                                    {
                                        SelectedPreset = nullptr;
                                        if (PresetBox) PresetBox->ClearSelection();
                                        return FReply::Handled();
                                    })
                                    [
                                        SNew(STextBlock).Text(FText::FromString(TEXT("✕"))).Font(Font(8)).ColorAndOpacity(Muted)
                                    ]
                                ]
                            ]
                            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
                            [ SNew(STextBlock).Font(Font(9)).ColorAndOpacity(Muted).AutoWrapText(true)
                                .Text(FText::FromString(TEXT("Drop Content Browser assets or Outliner actors here to add context."))) ]
                            + SVerticalBox::Slot().AutoHeight()
                            [ SAssignNew(ContextChips, SWrapBox).UseAllottedSize(true) ]
                            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
                            [ SNew(SButton).ButtonStyle(&QuietButtonStyle).Text(FText::FromString(TEXT("Viewport görüntüsü ekle")))
                                .IsEnabled_Lambda([this]() { return bBridgeOnline && Selected && Selected->bSupportsImages && !bCaptureBusy && !bSubmitting && Turns.IsEmpty() && !bHistoryBusy && !bTaskActionBusy && CaptureThumbnails.Num() < 4; })
                                .OnClicked(this, &SNexusPanel::CaptureViewport) ]
                            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
                            [ SNew(STextBlock).Font(Font(9)).ColorAndOpacity(Gold).AutoWrapText(true)
                                .Text_Lambda([this]() { return FText::FromString(ContextBudgetStatus); }) ]
                            + SVerticalBox::Slot().AutoHeight()
                            [ SNew(SBox).MinDesiredHeight(60).MaxDesiredHeight(110)
                                [ SAssignNew(PromptBox, SMultiLineEditableTextBox).Style(&ComposerStyle).AutoWrapText(true)
                                    .HintText(FText::FromString(TEXT("Describe your task..."))) ] ]
                            + SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
                            [ SNew(SWrapBox).UseAllottedSize(true)
                                + SWrapBox::Slot().Padding(0, 0, 12, 6)
                                [ SNew(SCheckBox).IsChecked_Lambda([this]() { return bIncludeContext ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                                    .OnCheckStateChanged_Lambda([this](ECheckBoxState S) { bIncludeContext = S == ECheckBoxState::Checked; InvalidateContextPreview(); })
                                    [ SNew(STextBlock).Text(FText::FromString(TEXT("Scene context"))).Font(Font(9)).ColorAndOpacity(Muted) ] ]
                                + SWrapBox::Slot().Padding(0, 0, 12, 6)
                                [ SNew(SCheckBox).IsChecked_Lambda([this]() { return bIncludeErrors ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                                    .OnCheckStateChanged_Lambda([this](ECheckBoxState S) { bIncludeErrors = S == ECheckBoxState::Checked; InvalidateContextPreview(); })
                                    .ToolTipText(FText::FromString(TEXT("Include recent Editor warnings and errors.")))
                                    [ SNew(STextBlock).Text(FText::FromString(TEXT("Editor errors"))).Font(Font(9)).ColorAndOpacity(Muted) ] ]
                                + SWrapBox::Slot().Padding(0, 0, 12, 6)
                                [ SNew(SCheckBox).IsEnabled_Lambda([this]() { return bBridgeOnline && Selected && Selected->bAvailable && Selected->bCanWrite && Turns.IsEmpty() && !bSubmitting; })
                                    .IsChecked_Lambda([this]() { return bAllowWrites && Selected && Selected->bCanWrite ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                                    .OnCheckStateChanged_Lambda([this](ECheckBoxState S) { bAllowWrites = S == ECheckBoxState::Checked; SaveConversation(); SyncWritePolicy(FNexusResponse()); })
                                    .ToolTipText_Lambda([this]() { return FText::FromString(Selected && Selected->Transport == TEXT("claude")
                                        ? TEXT("Editor changes require approval. File editing is disabled.")
                                        : TEXT("Can edit workspace files. Editor changes require approval.")); })
                                    [ SNew(STextBlock).Text(FText::FromString(TEXT("Allow edits"))).Font(Font(9))
                                        .ColorAndOpacity_Lambda([this]() { return bAllowWrites && Selected && Selected->bCanWrite ? Gold : Muted; }) ] ]
                                + SWrapBox::Slot().Padding(0, 0, 0, 6)[ DetailButton(TEXT("Preview context"), TEXT("Context")) ] ]
                            + SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
                            [ SNew(SHorizontalBox)
                                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                                [ SNew(STextBlock).Font(Font(8)).ColorAndOpacity(Muted).AutoWrapText(true)
                                    .Text_Lambda([this]() { return FText::FromString(Status); }) ]
                                + SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
                                [ SNew(SButton).ButtonStyle(&QuietButtonStyle)
                                    .IsEnabled_Lambda([this]() { return bBridgeOnline && Turns.IsEmpty() && !bSubmitting && !bRefreshing && !bHistoryBusy && !bTaskActionBusy && !bCaptureBusy; })
                                    .OnClicked_Lambda([this]() { return Send(true); })
                                    [ SNew(STextBlock).Text(FText::FromString(TEXT("Team review"))).Font(Font(9)).ColorAndOpacity(Text) ] ]
                                + SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
                                [ SNew(SButton).ButtonStyle(&PrimaryButtonStyle)
                                    .IsEnabled_Lambda([this]() { return !Turns.IsEmpty() || (bBridgeOnline && Selected && Selected->bAvailable && !bSubmitting && !bRefreshing && !bHistoryBusy && !bTaskActionBusy && !bCaptureBusy); })
                                    .OnClicked_Lambda([this]() { return Turns.IsEmpty() ? Send(false) : Cancel(); })
                                    [ SNew(STextBlock).Font(Font(10, true)).ColorAndOpacity(Color(TEXT("17140C")))
                                        .Text_Lambda([this]() { return FText::FromString(Turns.IsEmpty() ? TEXT("Send") : TEXT("Stop")); }) ] ] ]
                        ]
                    ]
                ]
                + SHorizontalBox::Slot().AutoWidth().Padding(10, 0, 0, 0)
                [
                    SNew(SBox).WidthOverride_Lambda([this]()
                    { const float Width = GetCachedGeometry().GetLocalSize().X; return Width < 640 ? FMath::Max(180.0f, Width - 46.0f) : FMath::Clamp(Width * 0.32f, 220.0f, 310.0f); })
                        .Visibility_Lambda([this]() { return DetailsPage.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
                    [
                        SNew(SBorder).BorderImage(&SurfaceBrush).Padding(12).Clipping(EWidgetClipping::ClipToBounds)
                        [ SNew(SVerticalBox)
                            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
                            [ SNew(SHorizontalBox)
                                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                                [ SNew(STextBlock).Font(Font(11, true)).ColorAndOpacity(Text).Text_Lambda([this]() { return FText::FromString(DetailsPage); }) ]
                                + SHorizontalBox::Slot().AutoWidth()
                                [ SNew(SButton).ButtonStyle(&QuietButtonStyle).OnClicked_Lambda([this]() { DetailsPage.Empty(); return FReply::Handled(); })
                                    [ SNew(STextBlock).Text(FText::FromString(TEXT("Close"))).Font(Font(8)).ColorAndOpacity(Muted) ] ] ]
                            + SVerticalBox::Slot().FillHeight(1)
                            [
                                SNew(SScrollBox).Clipping(EWidgetClipping::ClipToBounds)
                                + SScrollBox::Slot()
                                [ SNew(SVerticalBox)
                                    + SVerticalBox::Slot().AutoHeight()
                                    [ SNew(SVerticalBox).Visibility_Lambda([this]() { return DetailsPage == TEXT("History") ? EVisibility::Visible : EVisibility::Collapsed; })
                                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                                        [ SAssignNew(HistoryBox, SComboBox<TSharedPtr<FNexusConversation>>).OptionsSource(&History).ButtonStyle(&QuietButtonStyle).MaxListHeight(300)
                                            .IsEnabled_Lambda([this]() { return bBridgeOnline && Turns.IsEmpty() && !bSubmitting && !bHistoryBusy; })
                                            .OnGenerateWidget_Lambda([](TSharedPtr<FNexusConversation> C) -> TSharedRef<SWidget>
                                            { return SNew(SBox).WidthOverride(270)[ SNew(STextBlock).Text(FText::FromString(C->Title)).Font(Font(10)).AutoWrapText(true) ]; })
                                            .OnSelectionChanged_Lambda([this](TSharedPtr<FNexusConversation> C, ESelectInfo::Type) { OpenConversation(C); })
                                            [ SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Text).AutoWrapText(true).Text_Lambda([this]() { return FText::FromString(ConversationTitle); }) ] ]
                                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                                        [ SAssignNew(TitleBox, SEditableTextBox).Style(&ComposerStyle).Text(FText::FromString(ConversationTitle)) ]
                                        + SVerticalBox::Slot().AutoHeight()
                                        [ SNew(SHorizontalBox)
                                            + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 6, 0)
                                            [ SNew(SButton).ButtonStyle(&QuietButtonStyle).Text(FText::FromString(TEXT("Rename"))).OnClicked(this, &SNexusPanel::RenameConversation)
                                                .IsEnabled_Lambda([this]() { return bBridgeOnline && Turns.IsEmpty() && !bSubmitting && !bHistoryBusy; }) ]
                                            + SHorizontalBox::Slot().FillWidth(1)
                                            [ SNew(SButton).ButtonStyle(&QuietButtonStyle).Text(FText::FromString(TEXT("Delete"))).OnClicked(this, &SNexusPanel::DeleteConversation)
                                                .IsEnabled_Lambda([this]() { return bBridgeOnline && Turns.IsEmpty() && !bSubmitting && !bHistoryBusy; }) ] ] ]
                                    + SVerticalBox::Slot().AutoHeight()
                                    [ SNew(SVerticalBox).Visibility_Lambda([this]() { return DetailsPage == TEXT("Connections") ? EVisibility::Visible : EVisibility::Collapsed; })
                                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                                        [ SAssignNew(WorkspaceBox, SEditableTextBox).Style(&ComposerStyle).Text(FText::FromString(Workspace))
                                            .IsEnabled_Lambda([this]() { return Turns.IsEmpty() && !bSubmitting && !bHistoryBusy; })
                                            .OnTextChanged_Lambda([this](const FText& T) { Workspace = T.ToString(); InvalidateContextPreview(); }) ]
                                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
                                        [ SNew(SButton).ButtonStyle(&QuietButtonStyle).Text(FText::FromString(TEXT("Refresh connections")))
                                            .IsEnabled_Lambda([this]() { return bBridgeOnline && !bSubmitting && !bRefreshing; })
                                            .OnClicked_Lambda([this]() { Refresh(); return FReply::Handled(); }) ]
                                        + SVerticalBox::Slot().AutoHeight()[ SAssignNew(ConnectionList, SVerticalBox) ] ]
                                    + SVerticalBox::Slot().AutoHeight()
                                    [ SNew(SVerticalBox).Visibility_Lambda([this]() { return DetailsPage == TEXT("Activity") ? EVisibility::Visible : EVisibility::Collapsed; })
                                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                                        [ SNew(SButton).ButtonStyle(&QuietButtonStyle).Text(FText::FromString(TEXT("Refresh activity")))
                                            .IsEnabled_Lambda([this]() { return bBridgeOnline && !bDiagnosticsBusy; })
                                            .OnClicked_Lambda([this]() { RefreshDiagnostics(); return FReply::Handled(); }) ]
                                        + SVerticalBox::Slot().AutoHeight()
                                        [ SAssignNew(DiagnosticsBox, SMultiLineEditableTextBox).Style(&CodeStyle).IsReadOnly(true).AutoWrapText(true)
                                            .Text(FText::FromString(TEXT("Recent bridge activity and Editor errors."))) ] ]
                                    + SVerticalBox::Slot().AutoHeight()
                                    [ SNew(SVerticalBox).Visibility_Lambda([this]() { return DetailsPage == TEXT("Context") ? EVisibility::Visible : EVisibility::Collapsed; })
                                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                                        [ SNew(STextBlock).Text(FText::FromString(TEXT("The context sent with your next message."))).Font(Font(9)).ColorAndOpacity(Muted).AutoWrapText(true) ]
                                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                                        [ SNew(SButton).ButtonStyle(&QuietButtonStyle).Text(FText::FromString(TEXT("Refresh context")))
                                            .OnClicked_Lambda([this]() { RefreshContextPreview(); return FReply::Handled(); }) ]
                                        + SVerticalBox::Slot().AutoHeight()
                                        [ SAssignNew(CapturePreview, SWrapBox).UseAllottedSize(true) ]
                                        + SVerticalBox::Slot().AutoHeight()
                                        [ SAssignNew(ContextPreviewBox, SMultiLineEditableTextBox).Style(&CodeStyle).IsReadOnly(true).AutoWrapText(true) ] ]
                                ]
                            ]
                        ]
                    ]
                ]
            ]
        ]
    ];
    RebuildTranscript();
    RebuildAgents();
    RebuildApprovals();
    RegisterActiveTimer(0.5f, FWidgetActiveTimerDelegate::CreateSP(this, &SNexusPanel::Poll));
    Refresh();
    PollApprovals();
}

SNexusPanel::~SNexusPanel() { Shutdown(); }
void SNexusPanel::Shutdown()
{
    bShutdown = true;
    if (Bridge)
    {
        Bridge->Shutdown();
    }
    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("workspace"), Workspace);
    Data->SetBoolField(TEXT("allow_edits"), bAllowWrites);
    TSharedRef<FJsonObject> Options = MakeShared<FJsonObject>();
    for (const auto& Pair : ModelChoices)
    {
        TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
        Entry->SetStringField(TEXT("model"), Pair.Value);
        Entry->SetStringField(TEXT("effort"), EffortChoices.FindRef(Pair.Key));
        Options->SetObjectField(Pair.Key, Entry);
    }
    Data->SetObjectField(TEXT("provider_options"), Options);
    FString Source;
    FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Source));
    const FString Directory = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MotionSmithNexus"));
    IFileManager::Get().MakeDirectory(*Directory, true);
    FFileHelper::SaveStringToFile(Source, *FPaths::Combine(Directory, TEXT("panel.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void SNexusPanel::SyncWritePolicy(FNexusResponse Callback)
{
    const auto Process = FNexusBridgeProcess::Get();
    if (!Process || !bBridgeOnline)
    {
        Callback.ExecuteIfBound(false, nullptr, TEXT("Editor session is not connected."));
        return;
    }
    auto Policy = MakeShared<FJsonObject>();
    Policy->SetStringField(TEXT("editor_id"), Process->GetEditorRunId());
    Policy->SetBoolField(TEXT("allow_edits"), bAllowWrites);
    Bridge->Post(TEXT("/v1/editor/session/permissions"), Policy, FNexusResponse::CreateSPLambda(this,
        [this, Callback](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
        {
            if (!bOk) Status = TEXT("Write permission update failed: ") + Error;
            Callback.ExecuteIfBound(bOk, Data, Error);
        }));
}

void SNexusPanel::SaveConversation()
{
    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetBoolField(TEXT("allow_edits"), bAllowWrites);
    Data->SetStringField(TEXT("workspace"), Workspace);
    TSharedRef<FJsonObject> Options = MakeShared<FJsonObject>();
    for (const auto& Pair : ModelChoices)
    {
        TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
        Entry->SetStringField(TEXT("model"), Pair.Value);
        Entry->SetStringField(TEXT("effort"), EffortChoices.FindRef(Pair.Key));
        Options->SetObjectField(Pair.Key, Entry);
    }
    Data->SetObjectField(TEXT("provider_options"), Options);
    FString Source;
    FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Source));
    const FString Directory = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MotionSmithNexus"));
    IFileManager::Get().MakeDirectory(*Directory, true);
    FFileHelper::SaveStringToFile(Source, *FPaths::Combine(Directory, TEXT("panel.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void SNexusPanel::Append(const FString& Text)
{
    const FString Full = Log + Text + LINE_TERMINATOR;
    int32 RemovedLines = 0;
    for (int32 I = 0; I < Full.Len() - 60000; ++I) if (Full[I] == '\n') ++RemovedLines;
    for (const auto& Task : TaskCards) if (Task->Line >= 0) Task->Line -= RemovedLines;
    Log = Full.Right(60000);
    RebuildTranscript();
    SaveConversation();
}

void SNexusPanel::Refresh(bool bForce)
{
    if (bRefreshing) return;
    if (const auto Process = FNexusBridgeProcess::Get())
    {
        if (!Process->IsOnline())
        {
            MarkDisconnected(Process->GetStatus());
            return;
        }
    }
    FString Error;
    if (!Bridge->LoadEndpoint(Error)) { MarkDisconnected(Error); return; }
    const FString CurrentPairing = Bridge->GetPairingJson();
    if (!SessionPairing.IsEmpty() && SessionPairing != CurrentPairing)
    {
        // A replacement bridge has purged the old run; discard its in-memory UI too.
        Bridge->Shutdown();
        Turns.Empty();
        bSubmitting = bHistoryBusy = bTaskActionBusy = bTaskQueryBusy = bUndoPolling = false;
        bCaptureBusy = bCapturePolling = bRecoveryBusy = bRecoveryActionBusy = bApprovalsBusy = bDiagnosticsBusy = false;
        UndoCall.Empty(); UndoCard.Reset(); SubmittedPrompt.Empty();
        CaptureCall.Empty(); CaptureConversation.Empty(); CaptureThumbnails.Empty();
        RecoveryItems.Empty(); RecoverySignature.Empty(); PendingApprovals.Empty();
        if (RecoveryContainer) RecoveryContainer->ClearChildren();
        if (ApprovalContainer) ApprovalContainer->ClearChildren();
        History.Empty();
        if (HistoryBox) HistoryBox->RefreshOptions();
        bBridgeOnline = false;
        NewConversation();
    }
    SessionPairing = CurrentPairing;
    bRefreshing = true;
    NextProviderRefresh = FPlatformTime::Seconds() + 5;
    if (bForce) Status = TEXT("Connecting available agents...");
    Bridge->Get(bForce ? TEXT("/v1/providers?refresh=1") : TEXT("/v1/providers"), FNexusResponse::CreateSP(this, &SNexusPanel::OnProviders));
}

void SNexusPanel::OnProviders(bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
{
    bRefreshing = false;
    if (!bOk) { MarkDisconnected(Error); return; }
    const FString Previous = Selected ? Selected->Id : FString();
    const bool bWasOnline = bBridgeOnline;
    const TArray<TSharedPtr<FJsonValue>>* Values;
    if (!Data->TryGetArrayField(TEXT("providers"), Values)) { MarkDisconnected(TEXT("Invalid provider response")); return; }
    const auto Snapshot = MakeShared<FJsonValueArray>(*Values);
    // Keep existing widgets, focus and scroll position when a heartbeat changes nothing.
    if (bWasOnline && LastProviderSnapshot.IsValid() && FJsonValue::CompareEqual(*LastProviderSnapshot, *Snapshot))
    {
        Status = TEXT("Connected | CLI account sessions");
        return;
    }
    LastProviderSnapshot = Snapshot;
    Providers.Empty(); Selected.Reset();
    for (const auto& Value : *Values)
    {
        const TSharedPtr<FJsonObject> Entry = Value->AsObject();
        if (!Entry) continue;
        TSharedPtr<FNexusProvider> Provider = MakeShared<FNexusProvider>();
        Entry->TryGetStringField(TEXT("id"), Provider->Id);
        Entry->TryGetStringField(TEXT("label"), Provider->Label);
        Entry->TryGetStringField(TEXT("status"), Provider->Status);
        Entry->TryGetStringField(TEXT("transport"), Provider->Transport);
        Entry->TryGetStringField(TEXT("version"), Provider->Version);
        Entry->TryGetStringField(TEXT("account_kind"), Provider->AccountKind);
        Entry->TryGetStringField(TEXT("last_error"), Provider->LastError);
        Entry->TryGetStringField(TEXT("login_hint"), Provider->LoginHint);
        Entry->TryGetBoolField(TEXT("installed"), Provider->bInstalled);
        Entry->TryGetBoolField(TEXT("available"), Provider->bAvailable);
        Entry->TryGetBoolField(TEXT("can_write"), Provider->bCanWrite);
        Entry->TryGetBoolField(TEXT("supports_images"), Provider->bSupportsImages);
        Entry->TryGetBoolField(TEXT("manual_model"), Provider->bManualModel);
        auto DefaultModel = MakeShared<FNexusModel>();
        DefaultModel->Label = TEXT("Default");
        DefaultModel->Description = TEXT("Use the provider's default model and reasoning level");
        Provider->Models.Add(DefaultModel);
        const TArray<TSharedPtr<FJsonValue>>* Models;
        if (Entry->TryGetArrayField(TEXT("models"), Models))
            for (const auto& ModelValue : *Models)
            {
                const auto M = ModelValue->AsObject();
                if (!M) continue;
                auto Model = MakeShared<FNexusModel>();
                M->TryGetStringField(TEXT("id"), Model->Id);
                M->TryGetStringField(TEXT("label"), Model->Label);
                M->TryGetStringField(TEXT("description"), Model->Description);
                const TArray<TSharedPtr<FJsonValue>>* Efforts;
                if (M->TryGetArrayField(TEXT("efforts"), Efforts))
                    for (const auto& E : *Efforts) Model->Efforts.Add(MakeShared<FString>(E->AsString()));
                Provider->Models.Add(Model);
            }
        if (Provider->Id.IsEmpty()) continue;
        Providers.Add(Provider);
        if (Provider->Id == Previous && Provider->bAvailable) Selected = Provider;
    }
    if (!Selected)
        for (const auto& Provider : Providers) if (Provider->bAvailable) { Selected = Provider; break; }
    ProviderBox->RefreshOptions();
    if (Selected) ProviderBox->SetSelectedItem(Selected);
    else ProviderBox->ClearSelection();
    RebuildAgents();
    if (!bWasOnline) RebuildTranscript();
    RebuildModels();
    bBridgeOnline = true;
    if (!bWasOnline) SyncWritePolicy(FNexusResponse());
    RebuildConnections();
    Status = TEXT("Connected | CLI account sessions");
    bTransportErrorShown = false;
    if (!bWasOnline)
    {
        SaveConversation();
        LoadHistory();
    }
    RefreshDiagnostics();
}

FReply SNexusPanel::Send(bool bBroadcast)
{
    if (bSubmitting || !Turns.IsEmpty() || bRefreshing || bHistoryBusy || bTaskActionBusy || bCaptureBusy) return FReply::Handled();
    if (!bBridgeOnline) { Status = TEXT("Start the local bridge, then refresh connections."); return FReply::Handled(); }
    const FString Prompt = PromptBox->GetText().ToString().TrimStartAndEnd();
    if (Prompt.IsEmpty()) { Status = TEXT("Enter a message"); return FReply::Handled(); }
    TArray<TSharedPtr<FJsonValue>> Ids;
    if (bBroadcast)
    {
        for (const auto& Provider : Providers)
            if (Provider->bAvailable) Ids.Add(MakeShared<FJsonValueString>(Provider->Id));
    }
    else if (Selected && Selected->bAvailable) Ids.Add(MakeShared<FJsonValueString>(Selected->Id));
    if (Ids.IsEmpty()) { Status = TEXT("No connected provider"); return FReply::Handled(); }
    TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
    Body->SetArrayField(TEXT("providers"), Ids);
    Body->SetStringField(TEXT("conversation_id"), Conversation);
    FString ActiveWorkspace = Workspace.TrimStartAndEnd();
    if (!FPaths::DirectoryExists(ActiveWorkspace))
    {
        ActiveWorkspace = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
        Workspace = ActiveWorkspace;
    }
    Body->SetStringField(TEXT("workspace"), ActiveWorkspace);
    Body->SetStringField(TEXT("prompt"), Prompt);
    TSharedRef<FJsonObject> Options = MakeShared<FJsonObject>();
    for (const auto& Id : Ids)
    {
        const FString ProviderId = Id->AsString();
        TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
        Entry->SetStringField(TEXT("model"), ModelChoices.FindRef(ProviderId));
        Entry->SetStringField(TEXT("effort"), EffortChoices.FindRef(ProviderId));
        Options->SetObjectField(ProviderId, Entry);
    }
    Body->SetObjectField(TEXT("provider_options"), Options);
    bSubmittingWrites = !bBroadcast && bAllowWrites && Selected && Selected->bCanWrite;
    if (const auto Process = FNexusBridgeProcess::Get())
        Body->SetStringField(TEXT("editor_id"), Process->GetEditorRunId());
    Body->SetStringField(TEXT("mode"), bSubmittingWrites ? TEXT("workspace-write") : TEXT("read-only"));
    if (bIncludeContext || bIncludeErrors || !ContextAttachments.IsEmpty())
    {
        auto Context = ContextPreview.IsValid() ? ContextPreview.ToSharedRef() : CaptureRequestContext();
        Body->SetObjectField(TEXT("context"), Context);
    }
    bSubmitting = true;
    SubmittedPrompt = Prompt;
    Status = TEXT("Sending...");
    const FString SubmittedBudgetStatus = ContextBudgetStatus;
    InvalidateContextPreview();
    ContextBudgetStatus = SubmittedBudgetStatus;
    Append(TEXT("You: ") + Prompt);
    if (bSubmittingWrites)
        SyncWritePolicy(FNexusResponse::CreateSPLambda(this,
            [this, Body](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
            {
                if (!bOk) { OnSubmitted(false, Data, Error); return; }
                Bridge->Post(TEXT("/v1/jobs"), Body, FNexusResponse::CreateSP(this, &SNexusPanel::OnSubmitted));
            }));
    else
        Bridge->Post(TEXT("/v1/jobs"), Body, FNexusResponse::CreateSP(this, &SNexusPanel::OnSubmitted));
    return FReply::Handled();
}

void SNexusPanel::OnSubmitted(bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
{
    bSubmitting = false;
    if (!bOk) { Status = Error; Append(Error); SubmittedPrompt.Empty(); return; }
    const TArray<TSharedPtr<FJsonValue>>* Jobs;
    if (!Data->TryGetArrayField(TEXT("jobs"), Jobs)) { Status = TEXT("Invalid job response"); return; }
    for (const auto& Value : *Jobs)
    {
        const TSharedPtr<FJsonObject> Job = Value->AsObject();
        if (!Job) continue;
        FString Id;
        FNexusTurn Turn;
        Turn.bWriting = bSubmittingWrites;
        Job->TryGetStringField(TEXT("id"), Id);
        Job->TryGetStringField(TEXT("provider"), Turn.Provider);
        if (!Id.IsEmpty()) Turns.Add(Id, Turn);
    }
    if (!Turns.IsEmpty() && PromptBox->GetText().ToString().TrimStartAndEnd() == SubmittedPrompt)
        PromptBox->SetText(FText::GetEmpty());
    SubmittedPrompt.Empty();
    Status = TEXT("Waiting for providers...");
    bTransportErrorShown = false;
    SaveConversation();
}

EActiveTimerReturnType SNexusPanel::Poll(double, float)
{
    if (bShutdown) return EActiveTimerReturnType::Stop;
    if (const auto Process = FNexusBridgeProcess::Get())
    {
        const FString ProcessStatus = Process->GetStatus();
        if (ProcessStatus != TEXT("BRIDGE ONLINE"))
        {
            if (bBridgeOnline) MarkDisconnected(ProcessStatus);
            Status = ProcessStatus;
        }
        else if (!bBridgeOnline && !bRefreshing) Refresh();
    }
    PollApprovals();
    PollRecovery();
    PollTasks();
    PollCapture();
    if (bBridgeOnline && !bRefreshing && !bSubmitting && !bHistoryBusy && Turns.IsEmpty() &&
        !bTaskActionBusy && !bCaptureBusy && FPlatformTime::Seconds() >= NextProviderRefresh)
        Refresh(false);
    TArray<FString> Ids;
    Turns.GetKeys(Ids);
    for (const FString& Id : Ids)
    {
        FNexusTurn* Turn = Turns.Find(Id);
        if (!Turn || Turn->bPolling) continue;
        Turn->bPolling = true;
        Bridge->Get(FString::Printf(TEXT("/v1/jobs/%s?after=%d"), *Id, Turn->Cursor),
            FNexusResponse::CreateSPLambda(this, [this, Id](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
            { OnPolled(Id, bOk, Data, Error); }));
    }
    return EActiveTimerReturnType::Continue;
}

void SNexusPanel::PollRecovery()
{
    if (bShutdown || bRecoveryBusy || bRecoveryActionBusy || !bBridgeOnline || FPlatformTime::Seconds() < NextRecoveryPoll) return;
    bRecoveryBusy = true;
    NextRecoveryPoll = FPlatformTime::Seconds() + 2;
    Bridge->Get(TEXT("/v1/recovery"), FNexusResponse::CreateSPLambda(this,
        [this](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString&)
        {
            bRecoveryBusy = false;
            if (bShutdown || !bOk || !Data) return;
            FString Signature;
            FJsonSerializer::Serialize(Data.ToSharedRef(), TJsonWriterFactory<>::Create(&Signature));
            if (Signature == RecoverySignature) return;
            const TArray<TSharedPtr<FJsonValue>>* Items;
            if (!Data->TryGetArrayField(TEXT("items"), Items)) return;
            RecoverySignature = Signature;
            RecoveryItems.Empty();
            for (const auto& Value : *Items)
            {
                const auto Item = Value->AsObject();
                if (!Item) continue;
                FNexusRecoveryItem Entry;
                Item->TryGetStringField(TEXT("id"), Entry.Id);
                Item->TryGetStringField(TEXT("title"), Entry.Title);
                Item->TryGetStringField(TEXT("reason"), Entry.Reason);
                Item->TryGetBoolField(TEXT("writing"), Entry.bWriting);
                if (!Entry.Id.IsEmpty()) RecoveryItems.Add(Entry);
            }
            RebuildRecovery();
        }));
}

void SNexusPanel::RebuildRecovery()
{
    using namespace NexusVisual;
    if (!RecoveryContainer) return;
    RecoveryContainer->ClearChildren();
    RecoveryContainer->AddSlot().AutoHeight().Padding(10, 8)
    [ SNew(STextBlock).Text(FText::FromString(TEXT("Önceki oturumdan yarım kalan işlemler var. Hiçbiri otomatik yeniden çalıştırılmadı.")))
        .Font(Font(10, true)).ColorAndOpacity(Gold).AutoWrapText(true) ];
    for (const auto& Item : RecoveryItems)
    {
        RecoveryContainer->AddSlot().AutoHeight().Padding(10, 0, 10, 8)
        [ SNew(SBorder).BorderImage(&SelectedBrush).Padding(8)
            [ SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [ SNew(STextBlock).Text(FText::FromString(Item.Title)).Font(Font(9, true)).ColorAndOpacity(Text).AutoWrapText(true) ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 4)
                [ SNew(STextBlock).Text(FText::FromString(Item.Reason + (Item.bWriting ? TEXT(" Yazma kısmen uygulanmış olabilir; önce sahneyi/dosyaları kontrol edin.") : TEXT(""))))
                    .Font(Font(9)).ColorAndOpacity(Muted).AutoWrapText(true) ]
                + SVerticalBox::Slot().AutoHeight()
                [ SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth()
                    [ SNew(SButton).ButtonStyle(&QuietButtonStyle).Text(FText::FromString(TEXT("Yeniden çalıştır")))
                        .IsEnabled_Lambda([this]() { return bBridgeOnline && !bRecoveryActionBusy && !bSubmitting && Turns.IsEmpty() && !bHistoryBusy; })
                        .OnClicked_Lambda([this, Item]() { return HandleRecovery(Item.Id, true, Item.bWriting); }) ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(6, 0)
                    [ SNew(SButton).ButtonStyle(&QuietButtonStyle).Text(FText::FromString(TEXT("Kapat")))
                        .IsEnabled_Lambda([this]() { return bBridgeOnline && !bRecoveryActionBusy; })
                        .OnClicked_Lambda([this, Item]() { return HandleRecovery(Item.Id, false, Item.bWriting); }) ] ] ] ];
    }
}

FReply SNexusPanel::HandleRecovery(const FString& Id, bool bRerun, bool bWriting)
{
    if (bRecoveryActionBusy || bTaskActionBusy || (bRerun && (bSubmitting || !Turns.IsEmpty() || bHistoryBusy))) return FReply::Handled();
    if (bRerun && bWriting && FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(
        TEXT("Önceki yazma kısmen uygulanmış olabilir. Sahneyi ve dosyaları kontrol ettiniz mi? İşlem yeniden çalıştırılsın mı?"))) != EAppReturnType::Yes)
        return FReply::Handled();
    bRecoveryActionBusy = true;
    Bridge->Post(TEXT("/v1/recovery/") + FGenericPlatformHttp::UrlEncode(Id) + (bRerun ? TEXT("/rerun") : TEXT("/dismiss")), MakeShared<FJsonObject>(),
        FNexusResponse::CreateSPLambda(this, [this, bWriting](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
        {
            bRecoveryActionBusy = false;
            if (bShutdown) return;
            if (!bOk) { Status = Error; return; }
            FString NewId;
            if (Data && Data->TryGetStringField(TEXT("conversation_id"), NewId))
            {
                SaveConversation();
                TaskCards.Empty();
                Conversation = NewId;
                Data->TryGetStringField(TEXT("title"), ConversationTitle);
                Data->TryGetStringField(TEXT("workspace"), Workspace);
                if (TitleBox) TitleBox->SetText(FText::FromString(ConversationTitle));
                if (WorkspaceBox) WorkspaceBox->SetText(FText::FromString(Workspace));
                ContextAttachments.Empty(); RebuildContextChips(); InvalidateContextPreview();
                Log.Empty();
                bSubmittingWrites = bWriting;
                Append(TEXT("İşlem kullanıcı isteğiyle yeni oturumda yeniden başlatıldı."));
                OnSubmitted(true, Data, FString());
                LoadHistory();
            }
            RecoverySignature.Empty(); NextRecoveryPoll = 0;
            PollRecovery(); PollApprovals();
        }));
    return FReply::Handled();
}

void SNexusPanel::PollApprovals()
{
    if (bShutdown || bApprovalsBusy || !bBridgeOnline) return;
    bApprovalsBusy = true;
    Bridge->Get(TEXT("/v1/editor/approvals"), FNexusResponse::CreateSPLambda(this,
        [this](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString&)
        {
            bApprovalsBusy = false;
            if (!bOk || !Data.IsValid()) return;
            const TArray<TSharedPtr<FJsonValue>>* ApprovalsJson;
            if (!Data->TryGetArrayField(TEXT("approvals"), ApprovalsJson)) return;

            TArray<FNexusPendingApproval> NewApprovals;
            for (const auto& Val : *ApprovalsJson)
            {
                const TSharedPtr<FJsonObject> Obj = Val->AsObject();
                if (!Obj) continue;
                FNexusPendingApproval Appr;
                Obj->TryGetStringField(TEXT("id"), Appr.Id);
                Obj->TryGetStringField(TEXT("tool"), Appr.Tool);
                const TSharedPtr<FJsonObject>* ArgsObj;
                if (Obj->TryGetObjectField(TEXT("arguments"), ArgsObj) && ArgsObj && ArgsObj->IsValid())
                {
                    FString PrettyArgs;
                    auto Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&PrettyArgs);
                    FJsonSerializer::Serialize((*ArgsObj).ToSharedRef(), Writer);
                    Appr.FormattedArguments = PrettyArgs;
                }
                else
                {
                    Appr.FormattedArguments = TEXT("{}");
                }
                const TSharedPtr<FJsonObject>* Preview;
                const TSharedPtr<FJsonObject>* PreviewData;
                const TArray<TSharedPtr<FJsonValue>>* Changes;
                bool bPreviewSuccess = false;
                if (Obj->TryGetObjectField(TEXT("preview"), Preview) && (*Preview)->TryGetBoolField(TEXT("success"), bPreviewSuccess) && bPreviewSuccess && (*Preview)->TryGetObjectField(TEXT("data"), PreviewData) &&
                    (*PreviewData)->TryGetArrayField(TEXT("changes"), Changes) && Changes->Num() > 0)
                {
                    Appr.Changes = *Changes;
                    Appr.FormattedArguments.Empty();
                    auto Format = [](const TSharedPtr<FJsonValue>& V)
                    {
                        FString Result;
                        if (V) FJsonSerializer::Serialize(V.ToSharedRef(), TEXT(""), TJsonWriterFactory<>::Create(&Result));
                        return Result;
                    };
                    for (const auto& Change : *Changes)
                    {
                        const auto Row = Change->AsObject();
                        if (!Row) continue;
                        FString Target, Field;
                        Row->TryGetStringField(TEXT("target"), Target); Row->TryGetStringField(TEXT("field"), Field);
                        Appr.FormattedArguments += Target + TEXT(" · ") + Field + TEXT(": ") + Format(Row->TryGetField(TEXT("before"))) +
                            TEXT(" → ") + Format(Row->TryGetField(TEXT("after"))) + TEXT("\n");
                    }
                }
                if (!Appr.Id.IsEmpty()) NewApprovals.Add(Appr);
            }

            bool bChanged = NewApprovals.Num() != PendingApprovals.Num();
            if (!bChanged)
            {
                for (int32 i = 0; i < NewApprovals.Num(); ++i)
                {
                    if (NewApprovals[i].Id != PendingApprovals[i].Id || NewApprovals[i].FormattedArguments != PendingApprovals[i].FormattedArguments)
                    {
                        bChanged = true;
                        break;
                    }
                }
            }

            if (bChanged)
            {
                PendingApprovals = MoveTemp(NewApprovals);
                RebuildApprovals();
            }
        }));
}

void SNexusPanel::RebuildApprovals()
{
    if (!ApprovalContainer.IsValid()) return;
    ApprovalContainer->ClearChildren();
    using namespace NexusVisual;

    for (const auto& Appr : PendingApprovals)
    {
        const FString Id = Appr.Id;
        const FString ToolName = Appr.Tool;
        const FString ArgsText = Appr.FormattedArguments;
        TSharedRef<SWidget> PreviewWidget = SNew(SMultiLineEditableTextBox).Style(&CodeStyle).IsReadOnly(true).AutoWrapText(true).Text(FText::FromString(ArgsText));
        if (!Appr.Changes.IsEmpty())
        {
            auto Grid = SNew(SGridPanel).FillColumn(0, 1).FillColumn(1, 1).FillColumn(2, 1);
            const TCHAR* Headers[] = {TEXT("Hedef · Alan"), TEXT("Önce"), TEXT("Sonra")};
            for (int32 Column = 0; Column < 3; ++Column)
                Grid->AddSlot(Column, 0).Padding(4)[ SNew(STextBlock).Text(FText::FromString(Headers[Column])).Font(Font(9, true)).ColorAndOpacity(Gold) ];
            int32 RowIndex = 1;
            for (const auto& Change : Appr.Changes)
            {
                const auto Row = Change->AsObject();
                if (!Row) continue;
                FString Target, Field, Before, After;
                Row->TryGetStringField(TEXT("target"), Target); Row->TryGetStringField(TEXT("field"), Field);
                const auto BeforeValue = Row->TryGetField(TEXT("before")), AfterValue = Row->TryGetField(TEXT("after"));
                if (BeforeValue) FJsonSerializer::Serialize(BeforeValue.ToSharedRef(), TEXT(""), TJsonWriterFactory<>::Create(&Before));
                if (AfterValue) FJsonSerializer::Serialize(AfterValue.ToSharedRef(), TEXT(""), TJsonWriterFactory<>::Create(&After));
                const FString Cells[] = {Target + TEXT(" · ") + Field, Before, After};
                for (int32 Column = 0; Column < 3; ++Column)
                    Grid->AddSlot(Column, RowIndex).Padding(4)[ SNew(STextBlock).Text(FText::FromString(Cells[Column])).Font(Font(9)).ColorAndOpacity(Text).AutoWrapText(true) ];
                ++RowIndex;
            }
            PreviewWidget = SNew(SScrollBox) + SScrollBox::Slot()[Grid];
        }

        ApprovalContainer->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
        [
            SNew(SBorder)
            .BorderImage(&CardBrush)
            .Padding(12)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(TEXT("TOOL ONAYI GEREKLİ: ")))
                        .Font(Font(10, true))
                        .ColorAndOpacity(Gold)
                    ]
                    + SHorizontalBox::Slot().FillWidth(1)
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(ToolName))
                        .Font(Font(10, true))
                        .ColorAndOpacity(Text)
                        .AutoWrapText(true)
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SBox).MaxDesiredHeight(160)
                    [
                        PreviewWidget
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1)
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
                    [
                        SNew(SButton)
                        .ButtonStyle(&QuietButtonStyle)
                        .OnClicked_Lambda([this, Id]() { RejectCall(Id); return FReply::Handled(); })
                        [
                            SNew(STextBlock).Text(FText::FromString(TEXT("Reddet"))).Font(Font(10)).ColorAndOpacity(Text)
                        ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(SButton)
                        .ButtonStyle(&PrimaryButtonStyle)
                        .OnClicked_Lambda([this, Id]() { ApproveCall(Id); return FReply::Handled(); })
                        [
                            SNew(STextBlock).Text(FText::FromString(TEXT("Onayla"))).Font(Font(10, true)).ColorAndOpacity(Color(TEXT("17140C")))
                        ]
                    ]
                ]
            ]
        ];
    }
}

void SNexusPanel::ApproveCall(const FString& Id)
{
    if (!bAllowWrites) { Status = TEXT("Allow edits is disabled."); return; }
    auto Body = MakeShared<FJsonObject>();
    Bridge->Post(FString::Printf(TEXT("/v1/editor/calls/%s/approve"), *Id), Body,
        FNexusResponse::CreateSPLambda(this, [this](bool bOk, const TSharedPtr<FJsonObject>&, const FString& Error)
        {
            if (bOk)
            {
                Append(TEXT("Onaylandı: tool çalıştırılıyor..."));
            }
            else
            {
                Append(TEXT("Onay başarısız: ") + Error);
            }
            PollApprovals();
        }));
}

void SNexusPanel::RejectCall(const FString& Id)
{
    auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("reason"), TEXT("Tool call rejected by user in Nexus Panel"));
    Bridge->Post(FString::Printf(TEXT("/v1/editor/calls/%s/reject"), *Id), Body,
        FNexusResponse::CreateSPLambda(this, [this](bool bOk, const TSharedPtr<FJsonObject>&, const FString& Error)
        {
            if (bOk)
            {
                Append(TEXT("Reddedildi: tool çağrısı iptal edildi."));
            }
            else
            {
                Append(TEXT("Ret başarısız: ") + Error);
            }
            PollApprovals();
        }));
}

void SNexusPanel::OnPolled(const FString& Id, bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
{
    FNexusTurn* Turn = Turns.Find(Id);
    if (!Turn) return;
    Turn->bPolling = false;
    if (!bOk)
    {
        MarkDisconnected(Error);
        if (!bTransportErrorShown) { Append(Error); bTransportErrorShown = true; }
        if (Error == TEXT("Unknown job")) { Turns.Remove(Id); SaveConversation(); }
        return;
    }
    bTransportErrorShown = false;
    bBridgeOnline = true;
    const TArray<TSharedPtr<FJsonValue>>* Events = nullptr;
    if (Data->TryGetArrayField(TEXT("events"), Events))
    {
        for (const auto& Value : *Events)
        {
            const TSharedPtr<FJsonObject> Event = Value->AsObject();
            FString Text;
            if (Event && Event->TryGetStringField(TEXT("text"), Text))
            {
                FString Type;
                Event->TryGetStringField(TEXT("type"), Type);
                if (Type == TEXT("tool_call") || Type == TEXT("tool_result")) Text = TEXT("🔧 ") + Type + TEXT(" ") + Text.Replace(TEXT("\n"), TEXT(" "));
                if (Type == TEXT("error")) Text = TEXT("Error: ") + Text;
                Append(TEXT("[") + Turn->Provider + TEXT("] ") + Text);
            }
        }
    }
    if (DetailsPage == TEXT("Activity") && Events && !Events->IsEmpty()) RefreshDiagnostics();
    double Cursor = Turn->Cursor;
    Data->TryGetNumberField(TEXT("cursor"), Cursor);
    Turn->Cursor = static_cast<int32>(Cursor);
    FString State;
    FString Mode;
    if (Data->TryGetStringField(TEXT("mode"), Mode)) Turn->bWriting = Mode == TEXT("workspace-write");
    Data->TryGetStringField(TEXT("status"), State);
    Status = Turn->Provider + TEXT(": ") + State;
    if (State == TEXT("completed") || State == TEXT("failed") || State == TEXT("cancelled"))
    {
        auto Task = MakeShared<FNexusTaskCard>();
        Task->Id = Id; Task->Provider = Turn->Provider;
        Task->Line = 0;
        for (const TCHAR Ch : Log) if (Ch == '\n') ++Task->Line;
        --Task->Line;
        if (!TaskCards.ContainsByPredicate([&Id](const auto& Entry) { return Entry->Id == Id; })) TaskCards.Add(Task);
        FString LastError;
        Data->TryGetStringField(TEXT("connection_error"), LastError);
        for (const auto& Provider : Providers)
            if (Provider->Id == Turn->Provider && State != TEXT("cancelled")) Provider->LastError = LastError;
        Turns.Remove(Id);
        RebuildConnections();
        RebuildAgents();
        LoadHistory();
        RefreshDiagnostics();
        RebuildTranscript();
    }
    SaveConversation();
}

FReply SNexusPanel::Cancel()
{
    TArray<FString> Ids;
    Turns.GetKeys(Ids);
    for (const auto& Id : Ids)
    {
        Bridge->Post(TEXT("/v1/jobs/") + Id + TEXT("/cancel"), MakeShared<FJsonObject>(),
            FNexusResponse::CreateSPLambda(this, [this](bool bOk, const TSharedPtr<FJsonObject>&, const FString& Error)
            { if (!bOk) Append(Error); }));
    }
    return FReply::Handled();
}


FReply SNexusPanel::NewConversation()
{
    if (!Turns.IsEmpty() || bSubmitting || bHistoryBusy || bTaskActionBusy) return FReply::Handled();
    SaveConversation();
    TaskCards.Empty();
    Conversation = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
    ConversationTitle = TEXT("New conversation");
    ContextAttachments.Empty();
    RebuildContextChips();
    InvalidateContextPreview();
    if (TitleBox) TitleBox->SetText(FText::FromString(ConversationTitle));
    if (HistoryBox) HistoryBox->ClearSelection();
    Log.Empty();
    Append(TEXT("New conversation"));
    return FReply::Handled();
}

FReply SNexusPanel::OnDragOver(const FGeometry&, const FDragDropEvent& Event)
{
    if (bSubmitting || !Turns.IsEmpty() || bHistoryBusy) return FReply::Unhandled();
    return Event.GetOperationAs<FAssetDragDropOp>() || Event.GetOperationAs<FActorDragDropOp>()
        ? FReply::Handled() : FReply::Unhandled();
}

FReply SNexusPanel::OnDrop(const FGeometry&, const FDragDropEvent& Event)
{
    if (bSubmitting || !Turns.IsEmpty() || bHistoryBusy) return FReply::Unhandled();
    const auto Entries = NexusContext::FromDrag(Event);
    if (Entries.IsEmpty()) return FReply::Unhandled();
    for (const auto& Entry : Entries)
    {
        const FString Path = Entry->AsObject()->GetStringField(TEXT("path"));
        if (!ContextAttachments.ContainsByPredicate([&Path](const auto& Existing)
            { return Existing->AsObject()->GetStringField(TEXT("path")) == Path; }))
            ContextAttachments.Add(Entry);
    }
    RebuildContextChips();
    InvalidateContextPreview();
    RefreshContextPreview();
    return FReply::Handled();
}

FReply SNexusPanel::CaptureViewport()
{
    if (bCaptureBusy || bSubmitting || !Turns.IsEmpty() || !bBridgeOnline || !Selected || !Selected->bSupportsImages || CaptureThumbnails.Num() >= 4) return FReply::Handled();
    bCaptureBusy = true;
    CaptureConversation = Conversation;
    auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("tool"), TEXT("capture_viewport"));
    auto Arguments = MakeShared<FJsonObject>();
    Arguments->SetStringField(TEXT("filename"), TEXT("panel_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".png"));
    Body->SetObjectField(TEXT("arguments"), Arguments);
    Status = TEXT("Viewport görüntüsü alınıyor…");
    Bridge->Post(TEXT("/v1/editor/calls"), Body, FNexusResponse::CreateSPLambda(this,
        [this](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
        {
            if (!bOk || !Data->TryGetStringField(TEXT("id"), CaptureCall))
            { bCaptureBusy = false; Status = TEXT("Görüntü alınamadı: ") + Error; }
        }));
    return FReply::Handled();
}

void SNexusPanel::PollCapture()
{
    if (CaptureCall.IsEmpty() || bCapturePolling || !bBridgeOnline) return;
    bCapturePolling = true;
    Bridge->Get(TEXT("/v1/editor/calls/") + CaptureCall, FNexusResponse::CreateSPLambda(this,
        [this](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
        {
            bCapturePolling = false;
            if (!bOk)
            {
                Status = TEXT("Görüntü sonucu alınamadı: ") + Error;
                if (Error == TEXT("Unknown tool call")) { CaptureCall.Empty(); bCaptureBusy = false; }
                return;
            }
            FString State;
            Data->TryGetStringField(TEXT("status"), State);
            if (State != TEXT("completed") && State != TEXT("failed")) return;
            CaptureCall.Empty();
            const TSharedPtr<FJsonObject>* Result;
            const TSharedPtr<FJsonObject>* Details;
            FString Filename;
            if (!Data->TryGetObjectField(TEXT("result"), Result) || State == TEXT("failed") ||
                !(*Result)->TryGetObjectField(TEXT("data"), Details) || !(*Details)->TryGetStringField(TEXT("filename"), Filename))
            {
                Status = TEXT("Görüntü alınamadı.");
                if (Data->TryGetObjectField(TEXT("result"), Result)) (*Result)->TryGetStringField(TEXT("error"), Status);
                bCaptureBusy = false; return;
            }
            auto Body = MakeShared<FJsonObject>();
            Body->SetStringField(TEXT("path"), Filename);
            Bridge->Post(TEXT("/v1/captures/read"), Body, FNexusResponse::CreateSPLambda(this,
                [this](bool bRead, const TSharedPtr<FJsonObject>& Image, const FString& Failure)
                {
                    bCaptureBusy = false;
                    if (CaptureConversation != Conversation) return;
                    if (!bRead) { Status = TEXT("Görüntü reddedildi: ") + Failure; return; }
                    AddCapture(Image);
                }));
        }));
}

void SNexusPanel::AddCapture(const TSharedPtr<FJsonObject>& Data)
{
    FString Encoded, Filename, Hash;
    if (!Data->TryGetStringField(TEXT("data"), Encoded) || Encoded.Len() > 7 * 1024 * 1024 ||
        !Data->TryGetStringField(TEXT("sha256"), Hash) || Hash.Len() != 64 ||
        !Data->TryGetStringField(TEXT("filename"), Filename) || Filename.Contains(TEXT("/")) || Filename.Contains(TEXT("\\")) || Filename.Contains(TEXT(":")))
    { Status = TEXT("Geçersiz görüntü yanıtı."); return; }
    TArray<uint8> PNG;
    if (!FBase64::Decode(Encoded, PNG) || PNG.Num() < 24 || PNG.Num() > 5 * 1024 * 1024 || FMemory::Memcmp(PNG.GetData(), "\x89PNG\r\n\x1a\n", 8) != 0)
    { Status = TEXT("Geçersiz PNG görüntüsü."); return; }
    auto Dimension = [&PNG](int32 Start) -> uint32
    { return (uint32(PNG[Start]) << 24) | (uint32(PNG[Start + 1]) << 16) | (uint32(PNG[Start + 2]) << 8) | PNG[Start + 3]; };
    const uint32 Width = Dimension(16), Height = Dimension(20);
    if (!Width || !Height || Width > 8192 || Height > 8192 || uint64(Width) * Height > 16 * 1024 * 1024)
    { Status = TEXT("PNG boyut sınırı aşıldı."); return; }
    FImage Image;
    if (!FImageUtils::DecompressImage(PNG.GetData(), PNG.Num(), Image) || static_cast<uint32>(Image.SizeX) != Width || static_cast<uint32>(Image.SizeY) != Height)
    { Status = TEXT("PNG küçük resmi çözülemedi."); return; }
    const double Scale = FMath::Min(1.0, FMath::Min(240.0 / Width, 140.0 / Height));
    FImage Thumbnail(FMath::Max(1, FMath::RoundToInt(Width * Scale)), FMath::Max(1, FMath::RoundToInt(Height * Scale)), ERawImageFormat::BGRA8, EGammaSpace::sRGB);
    FImageCore::ResizeImage(Image, Thumbnail);
    TArray<uint8> Pixels;
    Pixels.Append(Thumbnail.RawData.GetData(), static_cast<int32>(Thumbnail.RawData.Num()));
    auto Brush = FSlateDynamicImageBrush::CreateWithImageData(
        FName(*(TEXT("NexusCapture_") + FGuid::NewGuid().ToString(EGuidFormats::Digits))), FVector2D(Thumbnail.SizeX, Thumbnail.SizeY), Pixels);
    if (!Brush) { Status = TEXT("Küçük resim kaynağı oluşturulamadı."); return; }
    CaptureThumbnails.Add(Filename, Brush);
    auto Attachment = MakeShared<FJsonObject>();
    Attachment->SetStringField(TEXT("kind"), TEXT("image"));
    Attachment->SetStringField(TEXT("path"), Filename);
    Attachment->SetStringField(TEXT("label"), Filename);
    Attachment->SetStringField(TEXT("sha256"), Hash);
    Attachment->SetNumberField(TEXT("width"), Width);
    Attachment->SetNumberField(TEXT("height"), Height);
    ContextAttachments.RemoveAll([&Filename](const auto& Value) { return Value->AsObject()->GetStringField(TEXT("path")) == Filename; });
    ContextAttachments.Add(MakeShared<FJsonValueObject>(Attachment));
    RebuildContextChips(); InvalidateContextPreview();
    DetailsPage = TEXT("Context");
    RefreshContextPreview();
    Status = TEXT("Viewport görüntüsü eklendi.");
}

void SNexusPanel::RebuildCapturePreview()
{
    if (!CapturePreview) return;
    CapturePreview->ClearChildren();
    const TArray<TSharedPtr<FJsonValue>>* Attachments;
    if (!ContextPreview || !ContextPreview->TryGetArrayField(TEXT("attachments"), Attachments)) return;
    for (const auto& Value : *Attachments)
    {
        const auto Entry = Value->AsObject();
        FString Kind, Path;
        if (!Entry || !Entry->TryGetStringField(TEXT("kind"), Kind) || Kind != TEXT("image") || !Entry->TryGetStringField(TEXT("path"), Path)) continue;
        const auto Thumbnail = CaptureThumbnails.FindRef(Path);
        if (!Thumbnail) continue;
        CapturePreview->AddSlot().Padding(0, 0, 8, 8)
        [ SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [ SNew(SBox).WidthOverride(Thumbnail->ImageSize.X).HeightOverride(Thumbnail->ImageSize.Y)
                [ SNew(SImage).Image_Lambda([Thumbnail]() { return Thumbnail.Get(); }) ] ]
            + SVerticalBox::Slot().AutoHeight()
            [ SNew(STextBlock).Text(FText::FromString(Path)).AutoWrapText(true) ] ];
    }
}

void SNexusPanel::RebuildContextChips()
{
    using namespace NexusVisual;
    if (!ContextChips) return;
    ContextChips->ClearChildren();
    TSet<FString> ImagePaths;
    for (const auto& Entry : ContextAttachments)
        if (Entry->AsObject()->GetStringField(TEXT("kind")) == TEXT("image")) ImagePaths.Add(Entry->AsObject()->GetStringField(TEXT("path")));
    for (auto It = CaptureThumbnails.CreateIterator(); It; ++It) if (!ImagePaths.Contains(It.Key())) It.RemoveCurrent();
    for (const auto& Entry : ContextAttachments)
    {
        const auto Data = Entry->AsObject();
        const FString Path = Data->GetStringField(TEXT("path"));
        ContextChips->AddSlot().Padding(0, 0, 6, 6)
        [ SNew(SButton).ButtonStyle(&QuietButtonStyle)
            .IsEnabled_Lambda([this]() { return !bSubmitting && Turns.IsEmpty() && !bHistoryBusy; })
            .ToolTipText(FText::FromString(Path + TEXT("\nClick to remove from context.")))
            .OnClicked_Lambda([this, Path]()
            {
                ContextAttachments.RemoveAll([&Path](const auto& Value)
                    { return Value->AsObject()->GetStringField(TEXT("path")) == Path; });
                RebuildContextChips();
                InvalidateContextPreview();
                RefreshContextPreview();
                return FReply::Handled();
            })
            [ SNew(STextBlock).Text(FText::FromString(Data->GetStringField(TEXT("label")) + TEXT("  ×")))
                .Font(Font(9)).ColorAndOpacity(Text) ] ];
    }
}

TSharedRef<FJsonObject> SNexusPanel::CaptureRequestContext()
{
    auto Context = bIncludeContext ? FNexusEditorContext::Capture() : MakeShared<FJsonObject>();
    if (bIncludeErrors) Context->SetArrayField(TEXT("output_log"), FNexusEditorContext::CaptureOutputErrors());
    if (!ContextAttachments.IsEmpty()) Context->SetArrayField(TEXT("attachments"), ContextAttachments);
    NexusContext::Trim(Context);
    const TSharedPtr<FJsonObject>* Budget;
    ContextBudgetStatus = Context->TryGetObjectField(TEXT("_context_budget"), Budget)
        ? FString::Printf(TEXT("Context trimmed to 32 KB: %d items omitted. Review Preview context."),
            static_cast<int32>((*Budget)->GetNumberField(TEXT("omitted_items"))))
        : FString::Printf(TEXT("Context: %.1f / 32 KB"), NexusContext::Size(Context) / 1024.0);
    return Context;
}

void SNexusPanel::RefreshContextPreview()
{
    if (bSubmitting || !Turns.IsEmpty() || !ContextPreviewBox) return;
    ContextPreview = CaptureRequestContext();
    FString Json;
    FJsonSerializer::Serialize(ContextPreview.ToSharedRef(), TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Json));
    ContextPreviewBox->SetText(FText::FromString(Json));
    RebuildCapturePreview();
}

void SNexusPanel::InvalidateContextPreview()
{
    ContextPreview.Reset();
    ContextBudgetStatus.Empty();
    if (ContextPreviewBox) ContextPreviewBox->SetText(FText::FromString(TEXT("No captured preview. Refresh to inspect context before the next request.")));
    RebuildCapturePreview();
}

FString SNexusPanel::BuildToolActivityText() const
{
    FString Text = TEXT("TOOL CALLS / RESULTS (current conversation)\n");
    TArray<FString> Lines;
    Log.ParseIntoArrayLines(Lines);
    bool bFound = false;
    for (const FString& Line : Lines)
    {
        if (Line.StartsWith(TEXT("[")) &&
            (Line.Contains(TEXT("] 🔧 tool_call ")) || Line.Contains(TEXT("] 🔧 tool_result "))))
        {
            Text += Line + TEXT("\n\n");
            bFound = true;
        }
    }
    if (!bFound) Text += TEXT("No tool activity in this conversation.\n");
    return Text + TEXT("\n");
}

void SNexusPanel::RefreshDiagnostics()
{
    if (!DiagnosticsBox || bDiagnosticsBusy) return;
    FString EditorText = TEXT("EDITOR WARNINGS / ERRORS (last 20; messages truncated to 256 characters)\n");
    const auto Errors = FNexusEditorContext::CaptureOutputErrors();
    for (const auto& Value : Errors)
    {
        const auto Entry = Value->AsObject();
        EditorText += Entry->GetStringField(TEXT("time")) + TEXT(" [") + Entry->GetStringField(TEXT("level")) + TEXT("] ")
            + Entry->GetStringField(TEXT("category")) + TEXT(": ") + Entry->GetStringField(TEXT("message")) + TEXT("\n");
    }
    if (Errors.IsEmpty()) EditorText += TEXT("No retained warnings or errors.\n");
    DiagnosticsBox->SetText(FText::FromString(BuildToolActivityText() + EditorText));
    if (!bBridgeOnline) return;
    bDiagnosticsBusy = true;
    Bridge->Get(TEXT("/v1/logs?limit=50"), FNexusResponse::CreateSPLambda(this,
        [this, EditorText](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
        {
            bDiagnosticsBusy = false;
            FString Text = TEXT("BRIDGE ACTIVITY (last 50; UTC)\n");
            if (!bOk) Text += Error + TEXT("\n");
            else
            {
                const TArray<TSharedPtr<FJsonValue>>* Lines;
                if (Data->TryGetArrayField(TEXT("logs"), Lines))
                    for (const auto& Value : *Lines)
                    {
                        const auto Entry = Value->AsObject();
                        if (!Entry) continue;
                        FString Time, Event, Provider, Job, State, Reason;
                        Entry->TryGetStringField(TEXT("time"), Time); Entry->TryGetStringField(TEXT("event"), Event);
                        Entry->TryGetStringField(TEXT("provider"), Provider); Entry->TryGetStringField(TEXT("job"), Job);
                        Entry->TryGetStringField(TEXT("status"), State);
                        Entry->TryGetStringField(TEXT("reason"), Reason);
                        Text += Time + TEXT(" ") + Event + TEXT(" ") + Provider + TEXT(" ") + Job.Left(8) + TEXT(" ") + State
                            + (Reason.IsEmpty() ? TEXT("") : TEXT(" | ") + Reason) + TEXT("\n");
                    }
                FString LogError;
                Data->TryGetStringField(TEXT("error"), LogError);
                if (!LogError.IsEmpty()) Text += LogError + TEXT("\n");
            }
            DiagnosticsBox->SetText(FText::FromString(BuildToolActivityText() + Text + TEXT("\n") + EditorText));
        }));
}

void SNexusPanel::LoadHistory()
{
    if (!bBridgeOnline || bHistoryBusy) return;
    bHistoryBusy = true;
    Bridge->Get(TEXT("/v1/conversations"), FNexusResponse::CreateSPLambda(this,
        [this](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
        {
            bHistoryBusy = false;
            if (!bOk) { Status = Error; return; }
            const TArray<TSharedPtr<FJsonValue>>* Values;
            if (!Data->TryGetArrayField(TEXT("conversations"), Values)) { Status = TEXT("Invalid conversation history"); return; }
            History.Empty();
            TSharedPtr<FNexusConversation> Current;
            for (const auto& Value : *Values)
            {
                const auto Entry = Value->AsObject();
                if (!Entry) continue;
                auto Item = MakeShared<FNexusConversation>();
                Entry->TryGetStringField(TEXT("id"), Item->Id);
                Entry->TryGetStringField(TEXT("title"), Item->Title);
                double Updated = 0;
                Entry->TryGetNumberField(TEXT("updated"), Updated);
                Item->Subtitle = FDateTime::FromUnixTimestamp(static_cast<int64>(Updated)).ToString(TEXT("%Y-%m-%d %H:%M")) + TEXT(" UTC");
                const TArray<TSharedPtr<FJsonValue>>* Ids;
                if (Entry->TryGetArrayField(TEXT("providers"), Ids))
                    for (const auto& Id : *Ids) Item->Subtitle += TEXT(" | ") + Id->AsString();
                History.Add(Item);
                if (Item->Id == Conversation) Current = Item;
            }
            HistoryBox->RefreshOptions();
            if (Current)
            {
                ConversationTitle = Current->Title;
                TitleBox->SetText(FText::FromString(ConversationTitle));
                HistoryBox->SetSelectedItem(Current);
                SaveConversation();
            }
            else HistoryBox->ClearSelection();
        }));
}

void SNexusPanel::OpenConversation(TSharedPtr<FNexusConversation> Item)
{
    if (!Item || Item->Id == Conversation || !bBridgeOnline || bHistoryBusy || bSubmitting || !Turns.IsEmpty() || bTaskActionBusy) return;
    bHistoryBusy = true;
    SaveConversation();
    Bridge->Get(TEXT("/v1/conversations/") + FGenericPlatformHttp::UrlEncode(Item->Id), FNexusResponse::CreateSPLambda(this,
        [this, Item](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
        {
            bHistoryBusy = false;
            if (!bOk) { Status = Error; return; }
            Conversation = Item->Id;
            ConversationTitle = Item->Title;
            Data->TryGetStringField(TEXT("workspace"), Workspace);
            Data->TryGetStringField(TEXT("transcript"), Log);
            LoadTaskCards(Data);
            ModelChoices.Empty(); EffortChoices.Empty();
            const TSharedPtr<FJsonObject>* Options;
            if (Data->TryGetObjectField(TEXT("provider_options"), Options))
                for (const auto& Pair : (*Options)->Values)
                {
                    const auto Entry = Pair.Value->AsObject();
                    FString Model, Effort;
                    if (Entry && Entry->TryGetStringField(TEXT("model"), Model)) ModelChoices.Add(FString(Pair.Key.ToView()), Model);
                    if (Entry && Entry->TryGetStringField(TEXT("effort"), Effort)) EffortChoices.Add(FString(Pair.Key.ToView()), Effort);
                }
            const TArray<TSharedPtr<FJsonValue>>* Jobs;
            if (Data->TryGetArrayField(TEXT("jobs"), Jobs))
                for (const auto& Value : *Jobs)
                {
                    const auto Job = Value->AsObject();
                    if (!Job) continue;
                    FString Id;
                    FNexusTurn Turn;
                    double Cursor = 0;
                    Job->TryGetStringField(TEXT("id"), Id);
                    Job->TryGetStringField(TEXT("provider"), Turn.Provider);
                    Job->TryGetNumberField(TEXT("cursor"), Cursor);
                    FString Mode;
                    Job->TryGetStringField(TEXT("mode"), Mode);
                    Turn.bWriting = Mode == TEXT("workspace-write");
                    Turn.Cursor = static_cast<int32>(Cursor);
                    if (!Id.IsEmpty()) Turns.Add(Id, Turn);
                }
            ContextAttachments.Empty();
            RebuildContextChips();
            InvalidateContextPreview();
            WorkspaceBox->SetText(FText::FromString(Workspace));
            FString LastProvider;
            Data->TryGetStringField(TEXT("last_provider"), LastProvider);
            for (const auto& Provider : Providers)
                if (Provider->Id == LastProvider && Provider->bAvailable) { ProviderBox->SetSelectedItem(Provider); break; }
            PromptBox->SetText(FText::GetEmpty());
            TitleBox->SetText(FText::FromString(ConversationTitle));
            RebuildTranscript(); RebuildModels(); RebuildAgents();
            SaveConversation();
            Status = TEXT("Conversation restored");
        }));
}

FReply SNexusPanel::RenameConversation()
{
    if (bHistoryBusy || bSubmitting || !Turns.IsEmpty() || bTaskActionBusy) return FReply::Handled();
    const FString Title = TitleBox->GetText().ToString().TrimStartAndEnd();
    if (Title.IsEmpty() || Title.Len() > 120) { Status = TEXT("Title must contain 1..120 characters"); return FReply::Handled(); }
    bHistoryBusy = true;
    auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("title"), Title);
    Bridge->Post(TEXT("/v1/conversations/") + FGenericPlatformHttp::UrlEncode(Conversation) + TEXT("/rename"), Body,
        FNexusResponse::CreateSPLambda(this, [this](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
        {
            bHistoryBusy = false;
            if (!bOk) { Status = Error; return; }
            Data->TryGetStringField(TEXT("title"), ConversationTitle);
            SaveConversation(); LoadHistory();
        }));
    return FReply::Handled();
}

FReply SNexusPanel::DeleteConversation()
{
    if (bHistoryBusy || bSubmitting || !Turns.IsEmpty() || bTaskActionBusy) return FReply::Handled();
    if (FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(TEXT("Delete this conversation from Nexus history? This removes its saved transcript and Nexus resume links."))) != EAppReturnType::Yes)
        return FReply::Handled();
    bHistoryBusy = true;
    Bridge->Post(TEXT("/v1/conversations/") + FGenericPlatformHttp::UrlEncode(Conversation) + TEXT("/delete"), MakeShared<FJsonObject>(),
        FNexusResponse::CreateSPLambda(this, [this](bool bOk, const TSharedPtr<FJsonObject>&, const FString& Error)
        {
            bHistoryBusy = false;
            if (!bOk) { Status = Error; return; }
            NewConversation(); LoadHistory();
        }));
    return FReply::Handled();
}

void SNexusPanel::MarkDisconnected(const FString& Error)
{
    bBridgeOnline = false;
    bRefreshing = false;
    Status = Error;
    for (const auto& Provider : Providers)
    {
        Provider->bAvailable = false;
        Provider->Status = TEXT("Bridge offline");
        Provider->LastError = Error;
    }
    if (ProviderBox) ProviderBox->RefreshOptions();
    RebuildAgents();
    RebuildConnections();
}

void SNexusPanel::RebuildConnections()
{
    if (!ConnectionList) return;
    using namespace NexusVisual;
    ConnectionList->ClearChildren();
    if (!bBridgeOnline)
    {
        ConnectionList->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
        [ SNew(STextBlock).Font(Font(9)).ColorAndOpacity(Gold).AutoWrapText(true)
            .Text_Lambda([]() { const auto Process = FNexusBridgeProcess::Get(); return FText::FromString(Process ? Process->GetStatus() : TEXT("Bridge offline")); }) ];
        ConnectionList->AddSlot().AutoHeight()
        [ SNew(SButton).ButtonStyle(&QuietButtonStyle)
            .OnClicked_Lambda([this]() { if (const auto Process = FNexusBridgeProcess::Get()) Process->Restart(); Refresh(); return FReply::Handled(); })
            [ SNew(STextBlock).Text(FText::FromString(TEXT("Yeniden başlat"))).Font(Font(9)).ColorAndOpacity(Text) ] ];
    }
    for (const auto& Provider : Providers)
    {
        const FString Version = Provider->Transport == TEXT("relay") ? TEXT("Relay")
            : (Provider->bInstalled ? TEXT("CLI ") + (Provider->Version.IsEmpty() ? TEXT("version unknown") : Provider->Version) : TEXT("Not installed"));
        FString Detail = Version + TEXT(" | ") + Provider->AccountKind + TEXT(" | ") + Provider->Status;
        if (!Provider->LastError.IsEmpty()) Detail += TEXT("\n") + Provider->LastError;
        if (!Provider->bAvailable && !Provider->LoginHint.IsEmpty()) Detail += TEXT("\n") + Provider->LoginHint;
        ConnectionList->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
        [ SNew(SBorder).BorderImage(&CardBrush).Padding(9, 7)
            [ SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [ SNew(STextBlock).Text(FText::FromString(Provider->Label)).Font(Font(9, true)).ColorAndOpacity(Provider->bAvailable ? Green : Muted) ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                [ SNew(STextBlock).Text(FText::FromString(Detail)).Font(Font(8)).ColorAndOpacity(Muted).AutoWrapText(true) ] ] ];
    }
}

void SNexusPanel::RebuildModels()
{
    if (!ModelControls) return;
    ModelControls->ClearChildren();
    if (!Selected || Selected->Models.IsEmpty()) return;
    using namespace NexusVisual;
    const auto Provider = Selected;
    TSharedPtr<FNexusModel> Current = Provider->Models[0];
    for (const auto& M : Provider->Models)
        if (M->Id == ModelChoices.FindRef(Provider->Id)) Current = M;
    if (!Provider->bManualModel) ModelChoices.Add(Provider->Id, Current->Id);
    if (Provider->bManualModel && Current->Efforts.IsEmpty())
        for (const FString E : {FString(TEXT("low")), FString(TEXT("medium")), FString(TEXT("high")), FString(TEXT("max"))})
            Current->Efforts.Add(MakeShared<FString>(E));
    if (!Current->Efforts.ContainsByPredicate([this, Provider](const auto& E) { return *E == EffortChoices.FindRef(Provider->Id); }))
        EffortChoices.Add(Provider->Id, TEXT(""));
    const bool bHasEfforts = !Current->Efforts.IsEmpty();
    if (bHasEfforts && !Current->Efforts.ContainsByPredicate([](const auto& E) { return E->IsEmpty(); }))
        Current->Efforts.Insert(MakeShared<FString>(), 0);

    ModelControls->AddSlot().AutoHeight()
    [ SNew(SWrapBox).UseAllottedSize(true)
        + SWrapBox::Slot().Padding(0, 0, 6, 4)
        [ SNew(SBox).WidthOverride(240)
            [ SNew(SComboBox<TSharedPtr<FNexusModel>>).OptionsSource(&Provider->Models).InitiallySelectedItem(Current)
                .ButtonStyle(&QuietButtonStyle).MaxListHeight(360)
                .ToolTipText(FText::FromString(Current->Description))
                .OnGenerateWidget_Lambda([this, Provider](TSharedPtr<FNexusModel> M) -> TSharedRef<SWidget>
                {
                    const bool bCurrent = M->Id == ModelChoices.FindRef(Provider->Id);
                    return SNew(SBox).WidthOverride(320)
                        [ SNew(SBorder).BorderImage(FAppStyle::GetBrush("NoBorder")).Padding(10, 8)
                            [ SNew(SVerticalBox)
                                + SVerticalBox::Slot().AutoHeight()
                                [ SNew(STextBlock).Text(FText::FromString(M->Label)).Font(Font(10, bCurrent)).ColorAndOpacity(bCurrent ? Gold : Text) ]
                                + SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
                                [ SNew(STextBlock).Text(FText::FromString(M->Description)).Font(Font(8)).ColorAndOpacity(Muted).AutoWrapText(true) ] ] ];
                })
                .OnSelectionChanged_Lambda([this, Provider](TSharedPtr<FNexusModel> M, ESelectInfo::Type)
                {
                    if (!M) return;
                    ModelChoices.Add(Provider->Id, M->Id);
                    EffortChoices.Add(Provider->Id, TEXT(""));
                    RebuildModels(); RebuildAgents(); SaveConversation();
                })
                [ SNew(STextBlock).Font(Font(10)).ColorAndOpacity(Text)
                    .Text(FText::FromString(Provider->bManualModel && Current->Id != ModelChoices.FindRef(Provider->Id)
                        ? TEXT("Custom: ") + ModelChoices.FindRef(Provider->Id) : Current->Label)) ] ] ]
        + SWrapBox::Slot().Padding(0, 0, 6, 4)
        [ SNew(SBox).WidthOverride(125)
            [ SNew(SComboBox<TSharedPtr<FString>>).OptionsSource(&Current->Efforts).ButtonStyle(&QuietButtonStyle)
                .IsEnabled(bHasEfforts).MaxListHeight(300)
                .ToolTipText(FText::FromString(TEXT("Reasoning effort for the selected model.")))
                .OnGenerateWidget_Lambda([](TSharedPtr<FString> E) -> TSharedRef<SWidget>
                { return SNew(SBox).WidthOverride(150)[ SNew(STextBlock).Text(FText::FromString(E->IsEmpty() ? TEXT("Default effort") : *E))
                    .Font(Font(10)).ColorAndOpacity(Text).Margin(FMargin(8, 6)) ]; })
                .OnSelectionChanged_Lambda([this, Provider](TSharedPtr<FString> E, ESelectInfo::Type)
                { if (E) { EffortChoices.Add(Provider->Id, *E); RebuildAgents(); SaveConversation(); } })
                [ SNew(STextBlock).Font(Font(9)).ColorAndOpacity(Muted).Text_Lambda([this, Provider]()
                    { const FString E = EffortChoices.FindRef(Provider->Id); return FText::FromString(E.IsEmpty() ? TEXT("Default effort") : E); }) ] ] ]
        + SWrapBox::Slot().Padding(0, 0, 0, 4).VAlign(VAlign_Center)
        [ SNew(STextBlock).Font(Font(8)).ColorAndOpacity(Muted)
            .Text_Lambda([this]() { return FText::FromString(bAllowWrites && Selected && Selected->bCanWrite ? TEXT("EDIT MODE") : TEXT("READ ONLY")); }) ] ];
    if (Provider->bManualModel)
        ModelControls->AddSlot().AutoHeight().Padding(0, 4, 0, 0)
        [ SNew(SEditableTextBox).Style(&ComposerStyle).HintText(FText::FromString(TEXT("Model name in the connected app")))
            .Text(FText::FromString(ModelChoices.FindRef(Provider->Id)))
            .OnTextCommitted_Lambda([this, Provider](const FText& T, ETextCommit::Type)
            { ModelChoices.Add(Provider->Id, T.ToString().TrimStartAndEnd()); RebuildModels(); SaveConversation(); }) ];
}

FReply SNexusPanel::CopyConversation()
{
    FPlatformApplicationMisc::ClipboardCopy(*Log);
    Status = TEXT("Entire conversation copied");
    return FReply::Handled();
}

FReply SNexusPanel::ToggleBridge()
{
    if (!Turns.IsEmpty() || bSubmitting || bTaskActionBusy || !PendingApprovals.IsEmpty()) return FReply::Handled();
    if (const auto Process = FNexusBridgeProcess::Get())
    {
        const bool bEnable = !Process->IsEnabled() || !Process->IsOnline();
        Process->SetEnabled(bEnable);
        if (!bEnable)
        {
            Bridge->Reset();
            bBridgeOnline = false;
            bRefreshing = false;
            Status = TEXT("Bridge off");
        }
        else Status = TEXT("Bridge starting...");
    }
    return FReply::Handled();
}

void SNexusPanel::RebuildAgents()
{
    if (!AgentList) return;
    using namespace NexusVisual;
    AgentList->ClearChildren();
    for (const auto& Provider : Providers)
    {
        const FString Caption = Provider->Status;

        // Format selected model and effort info for the agent list
        FString ActiveModel = ModelChoices.FindRef(Provider->Id);
        FString ActiveEffort = EffortChoices.FindRef(Provider->Id);
        FString ModelSubtitle;
        if (!ActiveModel.IsEmpty())
        {
            for (const auto& M : Provider->Models)
            {
                if (M->Id == ActiveModel)
                {
                    ActiveModel = M->Label;
                    break;
                }
            }
            ModelSubtitle = ActiveModel;
            if (!ActiveEffort.IsEmpty())
            {
                ModelSubtitle += TEXT(" (") + ActiveEffort + TEXT(")");
            }
        }

        AgentList->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
        [
            SNew(SBorder).BorderImage(Selected == Provider ? &SelectedBrush : &BackgroundBrush).Padding(1)
            [
                SNew(SButton).ButtonStyle(FAppStyle::Get(), "NoBorder").ContentPadding(FMargin(9, 11))
                .IsEnabled(Provider->bAvailable)
                .ToolTipText(FText::FromString(Provider->LastError.IsEmpty() ? Provider->Status : Provider->LastError + TEXT("\n") + Provider->LoginHint))
                .OnClicked_Lambda([this, Provider]() { ProviderBox->SetSelectedItem(Provider); return FReply::Handled(); })
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [ SNew(STextBlock).Text(FText::FromString(Provider->Label)).Font(Font(10, true))
                        .ColorAndOpacity(Selected == Provider ? Gold : Text).AutoWrapText(true) ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth()
                        [ SNew(STextBlock).Text(FText::FromString(Caption)).Font(Font(8)).ColorAndOpacity(Provider->bAvailable ? Green : Muted) ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(6, 0, 0, 0)
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(ModelSubtitle.IsEmpty() ? TEXT("") : TEXT("• ") + ModelSubtitle))
                            .Font(Font(8))
                            .ColorAndOpacity(Gold)
                            .Visibility(ModelSubtitle.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
                        ]
                    ]
                ]
            ]
        ];
    }
    if (Providers.IsEmpty())
    {
        AgentList->AddSlot().AutoHeight()
        [ SNew(STextBlock).Text(FText::FromString(TEXT("Connect your workspace\nto discover agents."))).Font(Font(9)).ColorAndOpacity(Muted).AutoWrapText(true) ];
    }
}

TSharedRef<SWidget> SNexusPanel::BuildMessageBody(const FString& Body)
{
    using namespace NexusVisual;
    if (Body.StartsWith(TEXT("🔧 ")))
    {
        TSharedPtr<FJsonObject> ToolEvent;
        const int32 JsonStart = Body.Find(TEXT("{"));
        FString Name = TEXT("tool");
        if (JsonStart != INDEX_NONE && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body.Mid(JsonStart)), ToolEvent) && ToolEvent)
            ToolEvent->TryGetStringField(TEXT("name"), Name);
        return SNew(SExpandableArea).InitiallyCollapsed(true)
            .HeaderContent()[ SNew(STextBlock).Text(FText::FromString(TEXT("🔧 ") + Name + (Body.StartsWith(TEXT("🔧 tool_result")) ? TEXT(" · sonuç") : TEXT(" · çağrı")))).Font(Font(8)).ColorAndOpacity(Muted) ]
            .BodyContent()[ SNew(SMultiLineEditableTextBox).Style(&CodeStyle).IsReadOnly(true).AutoWrapText(true).Text(FText::FromString(Body)) ];
    }
    struct FBlock { FString Text, Language; bool bCode = false; };
    TArray<FBlock> Blocks;
    TArray<FString> Lines;
    Body.ParseIntoArray(Lines, TEXT("\n"), false);
    FString Fence, Buffer, Language;
    auto Flush = [&]()
    {
        if (!Buffer.IsEmpty() || !Fence.IsEmpty()) Blocks.Add({Buffer, Language, !Fence.IsEmpty()});
        Buffer.Empty();
    };
    for (int32 Index = 0; Index < Lines.Num(); ++Index)
    {
        FString Line = Lines[Index];
        Line.RemoveFromEnd(TEXT("\r"));
        const FString Marker = FenceMarker(Line);
        if (Fence.IsEmpty() && !Marker.IsEmpty())
        {
            Flush();
            Fence = Marker;
            Language = Line.TrimStart().Mid(Marker.Len()).TrimStartAndEnd().Left(32);
        }
        else if (ClosesFence(Line, Fence))
        {
            Flush(); Fence.Empty(); Language.Empty();
        }
        else
        {
            Buffer += Line;
            if (Index < Lines.Num() - 1) Buffer += TEXT("\n");
        }
    }
    Flush();
    auto Content = SNew(SVerticalBox);
    for (const FBlock& Block : Blocks)
    {
        if (!Block.bCode)
        {
            if (!Block.Text.TrimStartAndEnd().IsEmpty())
                Content->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
                [ SNew(SMultiLineEditableTextBox).Style(&MessageStyle).IsReadOnly(true).AutoWrapText(true)
                    .Text(FText::FromString(Block.Text.TrimEnd())) ];
            continue;
        }
        Content->AddSlot().AutoHeight().Padding(0, 4, 0, 8)
        [ SNew(SBorder).BorderImage(&SurfaceBrush).Padding(10)
            [ SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [ SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                    [ SNew(STextBlock).Text(FText::FromString(Block.Language.IsEmpty() ? TEXT("CODE") : Block.Language)).Font(Font(8, true)).ColorAndOpacity(Muted) ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [ SNew(SButton).ButtonStyle(&QuietButtonStyle)
                        .OnClicked_Lambda([Code = Block.Text]() { FPlatformApplicationMisc::ClipboardCopy(*Code); return FReply::Handled(); })
                        [ SNew(STextBlock).Text(FText::FromString(TEXT("Copy code"))).Font(Font(8)).ColorAndOpacity(Text) ] ] ]
                + SVerticalBox::Slot().AutoHeight()
                [ SNew(SBox).MinDesiredHeight(32).MaxDesiredHeight(240)
                    [ SNew(SMultiLineEditableTextBox).Style(&CodeStyle).IsReadOnly(true).AutoWrapText(false).Text(FText::FromString(Block.Text)) ] ] ] ];
    }
    return Content;
}

void SNexusPanel::LoadTaskCards(const TSharedPtr<FJsonObject>& Data)
{
    TaskCards.Empty();
    const TArray<TSharedPtr<FJsonValue>>* Tasks;
    if (!Data->TryGetArrayField(TEXT("tasks"), Tasks)) return;
    for (const auto& Value : *Tasks)
    {
        const auto Entry = Value->AsObject();
        if (!Entry) continue;
        auto Task = MakeShared<FNexusTaskCard>();
        Entry->TryGetStringField(TEXT("id"), Task->Id);
        Entry->TryGetStringField(TEXT("provider"), Task->Provider);
        double Line = -1;
        Entry->TryGetNumberField(TEXT("line"), Line);
        Task->Line = static_cast<int32>(Line);
        if (!Task->Id.IsEmpty()) TaskCards.Add(Task);
    }
    TaskPollIndex = 0;
    NextTaskPoll = 0;
}

void SNexusPanel::UpdateTaskCard(const TSharedPtr<FNexusTaskCard>& Task, const TSharedPtr<FJsonObject>& Data)
{
    Task->bUndoable = false;
    Data->TryGetBoolField(TEXT("undoable"), Task->bUndoable);
    Data->TryGetStringField(TEXT("reason"), Task->Reason);
    const TSharedPtr<FJsonObject>* Editor;
    const TSharedPtr<FJsonObject>* Files;
    int32 Transactions = 0, Packages = 0, FileCount = 0;
    if (Data->TryGetObjectField(TEXT("editor"), Editor))
    {
        const TArray<TSharedPtr<FJsonValue>>* Values;
        if ((*Editor)->TryGetArrayField(TEXT("transactions"), Values)) Transactions = Values->Num();
        if ((*Editor)->TryGetArrayField(TEXT("saved_packages"), Values)) Packages = Values->Num();
    }
    if (Data->TryGetObjectField(TEXT("files"), Files))
    {
        double Remaining = 0;
        (*Files)->TryGetNumberField(TEXT("remaining"), Remaining);
        FileCount = static_cast<int32>(Remaining);
        bool bAvailable = false;
        (*Files)->TryGetBoolField(TEXT("available"), bAvailable);
        if (!bAvailable)
        {
            FString Reason;
            (*Files)->TryGetStringField(TEXT("reason"), Reason);
            Task->Reason += TEXT(" Dosya geri alma kullanılamıyor: ") + Reason;
        }
    }
    Task->Summary = FString::Printf(TEXT("Değişiklikler: %d Editor işlemi, %d dosya, %d kaydedilmiş asset"), Transactions, FileCount, Packages);
}

TSharedRef<SWidget> SNexusPanel::BuildTaskCard(const TSharedPtr<FNexusTaskCard>& Task)
{
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()
        [ SNew(STextBlock).Text(FText::FromString(Task->Provider + TEXT(" · ") + Task->Id.Left(8))).AutoWrapText(true) ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 4)
        [ SNew(STextBlock).Text_Lambda([Task]() { return FText::FromString(Task->Summary + TEXT("\n") + Task->Reason +
            (Task->Outcome.IsEmpty() ? TEXT("") : TEXT("\n") + Task->Outcome)); }).AutoWrapText(true) ]
        + SVerticalBox::Slot().AutoHeight()
        [ SNew(SButton).ButtonStyle(&QuietButtonStyle).Text(FText::FromString(TEXT("Bu görevi geri al")))
            .IsEnabled_Lambda([this, Task]() { return Task->bUndoable && bBridgeOnline && Turns.IsEmpty() && !bSubmitting && !bHistoryBusy && !bTaskActionBusy && !bRecoveryActionBusy; })
            .OnClicked_Lambda([this, Task]() { return UndoTask(Task); }) ];
}

FReply SNexusPanel::UndoTask(const TSharedPtr<FNexusTaskCard>& Task)
{
    if (bTaskActionBusy || bRecoveryActionBusy || bSubmitting || !Turns.IsEmpty()) return FReply::Handled();
    bTaskActionBusy = true;
    Bridge->Get(TEXT("/v1/tasks/") + FGenericPlatformHttp::UrlEncode(Task->Id), FNexusResponse::CreateSPLambda(this,
        [this, Task](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
        {
            if (!bOk) { Task->Reason = Error; Task->bUndoable = false; bTaskActionBusy = false; return; }
            UpdateTaskCard(Task, Data);
            if (!Task->bUndoable) { bTaskActionBusy = false; return; }
            const FText Confirmation = FText::FromString(TEXT("Bu görevin yaptığı tüm değişiklikler geri alınacak:\n") + Task->Summary +
                TEXT("\n") + Task->Reason + TEXT("\nGörevden sonra değişen dosyalar atlanacak ve raporlanacak. Devam edilsin mi?"));
            if (FMessageDialog::Open(EAppMsgType::YesNo, Confirmation) != EAppReturnType::Yes) { bTaskActionBusy = false; return; }
            Bridge->Post(TEXT("/v1/tasks/") + FGenericPlatformHttp::UrlEncode(Task->Id) + TEXT("/undo"), MakeShared<FJsonObject>(),
                FNexusResponse::CreateSPLambda(this, [this, Task](bool bAccepted, const TSharedPtr<FJsonObject>& Result, const FString& Failure)
                {
                    if (!bAccepted || !Result->TryGetStringField(TEXT("id"), UndoCall))
                    {
                        Task->Outcome = TEXT("Geri alma sonucu doğrulanamadı: ") + Failure;
                        bTaskActionBusy = false; NextTaskPoll = 0; return;
                    }
                    UndoCard = Task;
                    Task->Outcome = TEXT("Geri alma bekleniyor…");
                }));
        }));
    return FReply::Handled();
}

void SNexusPanel::PollTasks()
{
    if (!bBridgeOnline || bShutdown) return;
    if (!UndoCall.IsEmpty())
    {
        if (bUndoPolling) return;
        bUndoPolling = true;
        Bridge->Get(TEXT("/v1/editor/calls/") + UndoCall, FNexusResponse::CreateSPLambda(this,
            [this](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
            {
                bUndoPolling = false;
                if (!bOk)
                {
                    if (UndoCard) UndoCard->Outcome = TEXT("Geri alma sonucu doğrulanamadı: ") + Error;
                    if (Error == TEXT("Unknown tool call"))
                    { UndoCall.Empty(); UndoCard.Reset(); bTaskActionBusy = false; NextTaskPoll = 0; }
                    return;
                }
                FString State;
                Data->TryGetStringField(TEXT("status"), State);
                if (State != TEXT("completed") && State != TEXT("failed")) return;
                const TSharedPtr<FJsonObject>* Result;
                if (UndoCard && Data->TryGetObjectField(TEXT("result"), Result))
                {
                    UndoCard->Outcome = TEXT("Görev geri alındı.");
                    if (State == TEXT("failed")) (*Result)->TryGetStringField(TEXT("error"), UndoCard->Outcome);
                    const TSharedPtr<FJsonObject>* Details;
                    const TSharedPtr<FJsonObject>* Files;
                    if ((*Result)->TryGetObjectField(TEXT("data"), Details) && (*Details)->TryGetObjectField(TEXT("files"), Files))
                    {
                        FString Failure;
                        if ((*Files)->TryGetStringField(TEXT("error"), Failure)) UndoCard->Outcome += TEXT("\nDosyalar: ") + Failure;
                        const TArray<TSharedPtr<FJsonValue>>* Skipped;
                        if ((*Files)->TryGetArrayField(TEXT("skipped"), Skipped))
                            for (const auto& Value : *Skipped)
                            {
                                const auto Entry = Value->AsObject();
                                FString Path, Reason;
                                if (!Entry) continue;
                                Entry->TryGetStringField(TEXT("path"), Path); Entry->TryGetStringField(TEXT("reason"), Reason);
                                UndoCard->Outcome += TEXT("\nAtlandı: ") + Path + TEXT(" — ") + Reason;
                            }
                    }
                }
                UndoCall.Empty(); UndoCard.Reset(); bTaskActionBusy = false; NextTaskPoll = 0;
            }));
        return;
    }
    if (bTaskQueryBusy || bTaskActionBusy || bHistoryBusy || TaskCards.IsEmpty() || FPlatformTime::Seconds() < NextTaskPoll) return;
    TaskPollIndex %= TaskCards.Num();
    const auto Task = TaskCards[TaskPollIndex++];
    bTaskQueryBusy = true;
    NextTaskPoll = FPlatformTime::Seconds() + 2;
    Bridge->Get(TEXT("/v1/tasks/") + FGenericPlatformHttp::UrlEncode(Task->Id), FNexusResponse::CreateSPLambda(this,
        [this, Task](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error)
        {
            bTaskQueryBusy = false;
            if (bOk) UpdateTaskCard(Task, Data);
            else { Task->Reason = Error; Task->bUndoable = false; }
        }));
}

void SNexusPanel::RebuildTranscript()
{
    if (!MessageList) return;
    const bool bFollowLatest = !ChatScroll || DisplayedMessages == 0 ||
        ChatScroll->GetScrollOffsetOfEnd() - ChatScroll->GetScrollOffset() < 32.0f;
    using namespace NexusVisual;
    struct FCard { FString Speaker, Body; int32 Turn = 0, StartLine = 0, EndLine = 0; bool bUser = false; bool bSystem = false; };
    TArray<FCard> Cards;
    TArray<FString> Lines;
    FString Fence;
    int32 TurnNumber = 0;
    int32 LineNumber = -1;
    Log.ParseIntoArray(Lines, TEXT("\n"), false);
    for (FString Line : Lines)
    {
        ++LineNumber;
        Line.RemoveFromEnd(TEXT("\r"));
        if (Cards.IsEmpty() && Line == TEXT("New conversation")) continue;
        FCard Card;
        Card.StartLine = Card.EndLine = LineNumber;
        bool bStartsCard = false;
        // Final status/error records also terminate an unfinished code fence.
        if (!Fence.IsEmpty() && Line.StartsWith(TEXT("[")))
        {
            const int32 End = Line.Find(TEXT("] "));
            const FString StatusText = End == INDEX_NONE ? FString() : Line.Mid(End + 2);
            if (StatusText == TEXT("Turn completed") || StatusText == TEXT("Relay turn finished") ||
                StatusText == TEXT("Turn cancelled") || StatusText.StartsWith(TEXT("Error: ")) || StatusText.StartsWith(TEXT("🔧 "))) Fence.Empty();
        }
        if (Fence.IsEmpty() && Line.StartsWith(TEXT("You: ")))
        {
            Card.Speaker = TEXT("YOU"); Card.Body = Line.Mid(5); Card.bUser = true; bStartsCard = true;
        }
        else if (Fence.IsEmpty() && Line.StartsWith(TEXT("[")))
        {
            const int32 End = Line.Find(TEXT("] "));
            const FString Candidate = End != INDEX_NONE ? Line.Mid(1, End - 1) : FString();
            const bool bProvider = Candidate == TEXT("codex") || Candidate == TEXT("claude") ||
                Candidate == TEXT("gemini") || Candidate == TEXT("antigravity") ||
                Candidate.StartsWith(TEXT("browser.")) || Candidate.StartsWith(TEXT("external.")) ||
                Providers.ContainsByPredicate([&Candidate](const auto& P) { return P->Id == Candidate; });
            if (End != INDEX_NONE && bProvider)
            {
                Card.Speaker = Candidate.ToUpper(); Card.Body = Line.Mid(End + 2);
                Card.bSystem = Card.Body == TEXT("Turn completed") || Card.Body == TEXT("Relay turn finished") || Card.Body == TEXT("Turn cancelled") || Card.Body.StartsWith(TEXT("Error: "));
                bStartsCard = true;
            }
        }
        const FString BodyLine = bStartsCard ? Card.Body : Line;
        if (bStartsCard)
        {
            if (Card.bUser) ++TurnNumber;
            Card.Turn = TurnNumber;
            if (!Card.bUser && !Card.bSystem && !Card.Body.StartsWith(TEXT("🔧 ")) && !Cards.IsEmpty() &&
                Cards.Last().Speaker == Card.Speaker && !Cards.Last().bSystem &&
                !Cards.Last().Body.StartsWith(TEXT("🔧 ")) && Cards.Last().Turn == Card.Turn)
                Cards.Last().Body += TEXT("\n\n") + Card.Body;
            else Cards.Add(MoveTemp(Card));
        }
        else if (!Cards.IsEmpty()) Cards.Last().Body += TEXT("\n") + Line;
        else if (!Line.IsEmpty()) { Card.Speaker = TEXT("NEXUS"); Card.Body = Line; Card.bSystem = true; Cards.Add(MoveTemp(Card)); }
        if (!Cards.IsEmpty()) Cards.Last().EndLine = LineNumber;
        if (Fence.IsEmpty()) Fence = FenceMarker(BodyLine);
        else if (ClosesFence(BodyLine, Fence)) Fence.Empty();
    }
    MessageList->ClearChildren();
    DisplayedMessages = 0;
    TSet<FString> RenderedTasks;
    auto AddTaskFooters = [this, &RenderedTasks](const FCard& Card)
    {
        for (const auto& Task : TaskCards)
            if (Task->Line >= Card.StartLine && Task->Line <= Card.EndLine)
            {
                MessageList->AddSlot().AutoHeight().Padding(4, 0, 16, 12)[ BuildTaskCard(Task) ];
                RenderedTasks.Add(Task->Id);
            }
    };
    for (const FCard& Card : Cards)
    {
        if (Card.Body.StartsWith(TEXT("🔧 ")))
        {
            continue;
        }
        ++DisplayedMessages;
        if (Card.bSystem)
        {
            MessageList->AddSlot().AutoHeight().Padding(4, 0, 4, 12)
            [ SNew(STextBlock).Text(FText::FromString(Card.Speaker + TEXT("  /  ") + Card.Body.TrimStartAndEnd()))
                .Font(Font(8)).ColorAndOpacity(Card.Body.StartsWith(TEXT("Error: ")) ? Color(TEXT("ED8B8B")) : Muted).AutoWrapText(true) ];
            AddTaskFooters(Card);
            continue;
        }
        FString CopyText;
        if (Card.bUser) CopyText = Card.Body;
        else for (const FCard& Part : Cards)
            if (Part.Turn == Card.Turn && Part.Speaker == Card.Speaker && !Part.bSystem && !Part.Body.StartsWith(TEXT("🔧 ")))
                CopyText += (CopyText.IsEmpty() ? TEXT("") : TEXT("\n\n")) + Part.Body;
        MessageList->AddSlot().AutoHeight().Padding(Card.bUser ? 12 : 0, 0, Card.bUser ? 0 : 12, 10)
        [
            SNew(SBorder).BorderImage(Card.bUser ? &UserCardBrush : &CardBrush).Padding(16, 12)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 9)
                [ SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                    [ SNew(STextBlock).Text(FText::FromString(Card.Speaker)).Font(Font(8, true)).ColorAndOpacity(Card.bUser ? Gold : Green) ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [ SNew(SButton).ButtonStyle(&QuietButtonStyle)
                        .ToolTipText(FText::FromString(Card.bUser ? TEXT("Copy this message") : TEXT("Copy the complete agent reply for this turn, including all text and code blocks.")))
                        .OnClicked_Lambda([Message = CopyText]() { FPlatformApplicationMisc::ClipboardCopy(*Message); return FReply::Handled(); })
                        [ SNew(STextBlock).Text(FText::FromString(Card.bUser ? TEXT("Copy") : TEXT("Copy reply"))).Font(Font(8)).ColorAndOpacity(Muted) ] ] ]
                + SVerticalBox::Slot().AutoHeight()
                [ BuildMessageBody(Card.Body) ]
            ]
        ];
        AddTaskFooters(Card);
    }
    for (const auto& Task : TaskCards)
        if (!RenderedTasks.Contains(Task->Id))
            MessageList->AddSlot().AutoHeight().Padding(4, 0, 16, 12)[ BuildTaskCard(Task) ];
    if (ChatScroll && bFollowLatest) ChatScroll->ScrollToEnd();
}

void SNexusPanel::InitializePresets()
{
    Presets.Reset();
    if (const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("MotionSmithNexus")))
    {
        FString Source;
        TArray<TSharedPtr<FJsonValue>> Values;
        if (FFileHelper::LoadFileToString(Source, *FPaths::Combine(Plugin->GetBaseDir(), TEXT("Config/presets.json"))) &&
            FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Source), Values) && Values.Num() > 0 && Values.Num() <= 64)
        {
            TArray<TSharedPtr<FNexusPreset>> Loaded;
            bool bValid = true;
            for (const auto& Value : Values)
            {
                const auto Entry = Value->AsObject();
                auto Preset = MakeShared<FNexusPreset>();
                if (!Entry || !Entry->TryGetStringField(TEXT("name"), Preset->Name) || Preset->Name.TrimStartAndEnd().IsEmpty() ||
                    !Entry->TryGetStringField(TEXT("role"), Preset->Role) ||
                    !Entry->TryGetStringField(TEXT("description"), Preset->Description) ||
                    !Entry->TryGetStringField(TEXT("prompt_template"), Preset->PromptTemplate) || Preset->PromptTemplate.TrimStartAndEnd().IsEmpty() ||
                    !Entry->TryGetBoolField(TEXT("allow_writes"), Preset->bAllowWrites) ||
                    !Entry->TryGetBoolField(TEXT("include_context"), Preset->bIncludeContext) ||
                    !Entry->TryGetBoolField(TEXT("include_errors"), Preset->bIncludeErrors))
                { bValid = false; break; }
                Loaded.Add(Preset);
            }
            if (bValid) { Presets = MoveTemp(Loaded); return; }
        }
        UE_LOG(LogTemp, Warning, TEXT("MotionSmith Nexus: invalid or missing Config/presets.json; using built-in presets."));
    }

    auto AddPreset = [this](const FString& Name, const FString& Role, const FString& Desc, const FString& Prompt, bool bWrite, bool bCtx, bool bErr)
    {
        TSharedPtr<FNexusPreset> P = MakeShared<FNexusPreset>();
        P->Name = Name;
        P->Role = Role;
        P->Description = Desc;
        P->PromptTemplate = Prompt;
        P->bAllowWrites = bWrite;
        P->bIncludeContext = bCtx;
        P->bIncludeErrors = bErr;
        Presets.Add(P);
    };

    AddPreset(
        TEXT("Code Review"),
        TEXT("Code Reviewer"),
        TEXT("Read-only inspection of recent changes, logs, and dirty packages"),
        TEXT("Perform a read-only code and log review for MotionSmith Nexus. Use get_recent_log_errors(level=\"all\", limit=50) to detect recent issues and get_dirty_packages(filter_prefix=\"/Game\") to inspect unsaved packages. Review recent changes against architectural invariants and report findings without modifying files."),
        false, true, true
    );

    AddPreset(
        TEXT("Fix Compile Errors"),
        TEXT("Blueprint Specialist"),
        TEXT("Detect, resolve, compile and verify Blueprint compilation errors"),
        TEXT("Inspect and fix compile errors in Blueprints. Check get_recent_log_errors(level=\"error\", category=\"LogBlueprint\") and get_blueprint_summary for target graphs. Resolve connections, run compile_blueprint, and verify is_up_to_date == true and error_count == 0. Then save with save_assets(only_if_dirty=true)."),
        true, true, true
    );

    AddPreset(
        TEXT("Analyze Blueprint"),
        TEXT("Blueprint Architect"),
        TEXT("Deep graph analysis of variables, functions, pins and dependencies"),
        TEXT("Analyze the Blueprint graph architecture. Inspect get_blueprint_summary for variables, functions, and event graph connections. Use get_asset_references to check package dependencies. Verify memory status vs unsaved dirty packages without mutating the graph."),
        false, true, false
    );

    AddPreset(
        TEXT("Optimize Level"),
        TEXT("Optimization Specialist"),
        TEXT("Audit scene actors, lighting, and heavy assets for performance"),
        TEXT("Audit current level performance and actors. Use list_level_actors(class_filter=..., limit=100) and search_assets(class_name=...) to find heavy assets. Inspect actor properties using get_actor_properties(actor=..., property_filter=...) and provide optimization recommendations."),
        false, true, true
    );

    AddPreset(
        TEXT("Animate Selection"),
        TEXT("Sequencer Animator"),
        TEXT("Keyframe selected actors in LevelSequence with channel readback"),
        TEXT("Add transform keyframes to selected actor in the active LevelSequence. Use get_selection to find the target actor, bind_actor_to_sequence if needed, and set_keyframes with specified positions and interpolation=\"auto\". Verify via get_sequence_keys by inspecting channel values and cubic interpolation readback."),
        true, true, false
    );

    AddPreset(
        TEXT("Set Up Camera Shot"),
        TEXT("Cinematographer"),
        TEXT("Create CineCameraActor, bind to sequence, and add camera cuts"),
        TEXT("Create and bind a CineCameraActor in LevelSequence. Use add_camera(camera_name=..., focal_length=35.0, bind_to_sequence=true) and add_camera_cut(binding=..., start_frame=0, end_frame=121). Verify camera cut section under root_tracks in get_sequence_summary, then save assets."),
        true, true, false
    );

    AddPreset(
        TEXT("Analyze Material & Shaders"),
        TEXT("Material Specialist"),
        TEXT("Inspect parameters, expression nodes, and root connections"),
        TEXT("Inspect material and shader graph parameters. Call get_material_summary(asset_path=...) to analyze scalar/vector/texture/switch parameters, expression nodes, and connections to MaterialRoot. Check asset dependencies with get_asset_references."),
        false, true, false
    );

    AddPreset(
        TEXT("Inspect Niagara System"),
        TEXT("VFX Specialist"),
        TEXT("Check emitters, user parameters, and simulation scripts"),
        TEXT("Inspect Niagara System and emitter health. Call get_niagara_summary(asset_path=...) to check emitter count, active emitters, user parameters, and system scripts. Check get_recent_log_errors(category=\"Niagara\") for simulation warnings."),
        false, true, true
    );

    AddPreset(
        TEXT("Stage Scene Actor"),
        TEXT("Scene Staging Artist"),
        TEXT("Spawn, configure transform/properties, and establish hierarchy"),
        TEXT("Spawn, configure, and organize actors in the level. Use spawn_actor with class_path or asset_path, adjust properties via set_actor_property, set transform, and attach to parent using attach_actor(keep_world_transform=true). Verify details with get_actor_properties."),
        true, true, false
    );

    AddPreset(
        TEXT("Asset Refactor & Migration"),
        TEXT("Asset Manager"),
        TEXT("Safe reorganization, duplicate/rename with reference updates and save"),
        TEXT("Organize and refactor assets. Search candidates with search_assets, verify referencers with get_asset_references, safely relocate using rename_asset or duplicate_asset, check get_dirty_packages, and save affected packages with save_assets."),
        true, true, false
    );
}

