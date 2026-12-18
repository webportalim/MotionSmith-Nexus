#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SComboBox.h"
#include "Bridge/NexusBridgeClient.h"

class SMultiLineEditableTextBox;
class SEditableTextBox;
class SScrollBox;
class SVerticalBox;
class SWrapBox;
struct FSlateDynamicImageBrush;

struct FNexusModel
{
    FString Id, Label, Description;
    TArray<TSharedPtr<FString>> Efforts;
};

struct FNexusProvider
{
    FString Id;
    FString Label;
    FString Status;
    FString Transport;
    FString Version, AccountKind, LastError, LoginHint;
    bool bInstalled = false;
    bool bAvailable = false;
    bool bCanWrite = false;
    bool bSupportsImages = false;
    bool bManualModel = false;
    TArray<TSharedPtr<FNexusModel>> Models;
};

struct FNexusTurn
{
    FString Provider;
    int32 Cursor = 0;
    bool bPolling = false;
    bool bWriting = false;
};

struct FNexusConversation
{
    FString Id, Title, Subtitle;
};

struct FNexusPreset
{
    FString Name;
    FString Role;
    FString Description;
    FString PromptTemplate;
    bool bAllowWrites = false;
    bool bIncludeContext = true;
    bool bIncludeErrors = false;
};

struct FNexusPendingApproval
{
    FString Id;
    FString Tool;
    FString FormattedArguments;
    TArray<TSharedPtr<FJsonValue>> Changes;
};

struct FNexusRecoveryItem
{
    FString Id, Title, Reason;
    bool bWriting = false;
};

struct FNexusTaskCard
{
    FString Id, Provider, Summary, Reason = TEXT("Görev durumu sorgulanıyor…"), Outcome;
    int32 Line = -1;
    bool bUndoable = false;
};

class SNexusPanel : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SNexusPanel) {}
    SLATE_END_ARGS()
    void Construct(const FArguments&);
    virtual ~SNexusPanel() override;
    void Shutdown();
    virtual FReply OnDragOver(const FGeometry&, const FDragDropEvent&) override;
    virtual FReply OnDrop(const FGeometry&, const FDragDropEvent&) override;

private:
    void Refresh(bool bForce = true);
    void Append(const FString& Text);
    void SaveConversation();
    void SyncWritePolicy(FNexusResponse Callback);
    void BuildVisualStyle();
    void RebuildAgents();
    void RebuildTranscript();
    void LoadTaskCards(const TSharedPtr<FJsonObject>& Data);
    void PollTasks();
    void UpdateTaskCard(const TSharedPtr<FNexusTaskCard>& Task, const TSharedPtr<FJsonObject>& Data);
    TSharedRef<SWidget> BuildTaskCard(const TSharedPtr<FNexusTaskCard>& Task);
    FReply UndoTask(const TSharedPtr<FNexusTaskCard>& Task);
    void RebuildModels();
    void RebuildConnections();
    void RebuildApprovals();
    void PollApprovals();
    void PollRecovery();
    void RebuildRecovery();
    FReply HandleRecovery(const FString& Id, bool bRerun, bool bWriting);
    void ApproveCall(const FString& Id);
    void RejectCall(const FString& Id);
    void MarkDisconnected(const FString& Error);
    void LoadHistory();
    void OpenConversation(TSharedPtr<FNexusConversation> Item);
    FReply RenameConversation();
    FReply DeleteConversation();
    void RefreshDiagnostics();
    FString BuildToolActivityText() const;
    TSharedRef<SWidget> BuildMessageBody(const FString& Body);
    TSharedRef<FJsonObject> CaptureRequestContext();
    void RebuildContextChips();
    FReply CaptureViewport();
    void PollCapture();
    void AddCapture(const TSharedPtr<FJsonObject>& Data);
    void RebuildCapturePreview();
    void RefreshContextPreview();
    void InvalidateContextPreview();
    FReply NewConversation();
    FReply Send(bool bBroadcast);
    FReply Cancel();
    FReply ToggleBridge();
    FReply CopyConversation();
    EActiveTimerReturnType Poll(double, float);
    void OnProviders(bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error);
    void OnSubmitted(bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error);
    void OnPolled(const FString& Id, bool bOk, const TSharedPtr<FJsonObject>& Data, const FString& Error);
    void InitializePresets();

    TSharedPtr<FNexusBridgeClient> Bridge;
    TSharedPtr<FJsonValue> LastProviderSnapshot;
    TArray<TSharedPtr<FNexusProvider>> Providers;
    TSharedPtr<FNexusProvider> Selected;
    TSharedPtr<SComboBox<TSharedPtr<FNexusProvider>>> ProviderBox;
    TArray<TSharedPtr<FNexusPreset>> Presets;
    TSharedPtr<FNexusPreset> SelectedPreset;
    TSharedPtr<SComboBox<TSharedPtr<FNexusPreset>>> PresetBox;
    TSharedPtr<SMultiLineEditableTextBox> PromptBox;
    TSharedPtr<SScrollBox> ChatScroll;
    TSharedPtr<SVerticalBox> MessageList;
    TSharedPtr<SVerticalBox> AgentList;
    TSharedPtr<SVerticalBox> ModelControls;
    TSharedPtr<SVerticalBox> ConnectionList;
    TSharedPtr<SVerticalBox> ApprovalContainer;
    TSharedPtr<SVerticalBox> RecoveryContainer;
    TArray<FNexusRecoveryItem> RecoveryItems;
    FString RecoverySignature;
    double NextRecoveryPoll = 0;
    bool bRecoveryBusy = false, bRecoveryActionBusy = false;
    TArray<FNexusPendingApproval> PendingApprovals;
    bool bApprovalsBusy = false;
    TArray<TSharedPtr<FNexusConversation>> History;
    TSharedPtr<SComboBox<TSharedPtr<FNexusConversation>>> HistoryBox;
    TSharedPtr<SEditableTextBox> TitleBox;
    TSharedPtr<SEditableTextBox> WorkspaceBox;
    FString ConversationTitle = TEXT("New conversation");
    bool bHistoryBusy = false;
    bool bRefreshing = false;
    double NextProviderRefresh = 0;
    bool bDiagnosticsBusy = false;
    bool bIncludeErrors = false;
    TSharedPtr<SMultiLineEditableTextBox> DiagnosticsBox;
    TSharedPtr<SMultiLineEditableTextBox> ContextPreviewBox;
    TSharedPtr<FJsonObject> ContextPreview;
    TArray<TSharedPtr<FJsonValue>> ContextAttachments;
    TSharedPtr<SWrapBox> ContextChips;
    TSharedPtr<SWrapBox> CapturePreview;
    TMap<FString, TSharedPtr<FSlateDynamicImageBrush>> CaptureThumbnails;
    FString CaptureCall, CaptureConversation;
    bool bCaptureBusy = false, bCapturePolling = false;
    FString ContextBudgetStatus;
    bool bSubmittingWrites = false;
    TMap<FString, FString> ModelChoices, EffortChoices;
    FSlateBrush BackgroundBrush, SurfaceBrush, CardBrush, UserCardBrush, SelectedBrush;
    FButtonStyle QuietButtonStyle, PrimaryButtonStyle;
    FEditableTextBoxStyle ComposerStyle, MessageStyle, CodeStyle;
    int32 DisplayedMessages = 0;
    bool bBridgeOnline = false;
    TMap<FString, FNexusTurn> Turns;
    TArray<TSharedPtr<FNexusTaskCard>> TaskCards;
    FString UndoCall;
    TSharedPtr<FNexusTaskCard> UndoCard;
    bool bTaskQueryBusy = false, bTaskActionBusy = false, bUndoPolling = false;
    double NextTaskPoll = 0;
    int32 TaskPollIndex = 0;
    FString Workspace;
    FString SessionPairing;
    FString Conversation;
    FString Log;
    FString Status = TEXT("Disconnected");
    bool bIncludeContext = true;
    bool bAllowWrites = true;
    bool bSubmitting = false;
    bool bTransportErrorShown = false;
    bool bShutdown = false;
    FString DetailsPage;
    FString SubmittedPrompt;
};
