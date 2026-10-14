#include "Tools/NexusEditorToolExecutor.h"
#include "Tools/NexusToolGetSelection.h"
#include "Tools/NexusToolListLevelActors.h"
#include "Tools/NexusToolGetActorProperties.h"
#include "Tools/NexusToolSearchAssets.h"
#include "Tools/NexusToolGetAssetReferences.h"
#include "Tools/NexusToolGetSequenceSummary.h"
#include "Tools/NexusToolGetContentBrowserSelection.h"
#include "Tools/NexusToolGetOpenAssetEditors.h"
#include "Tools/NexusToolGetBlueprintSummary.h"
#include "Tools/NexusToolSetActorTransform.h"
#include "Tools/NexusToolAddTransformKeyframe.h"
#include "Tools/NexusToolSpawnActor.h"
#include "Tools/NexusToolRenameActor.h"
#include "Tools/NexusToolSetActorProperty.h"
#include "Tools/NexusToolAttachActor.h"
#include "Tools/NexusToolDuplicateAsset.h"
#include "Tools/NexusToolRenameAsset.h"
#include "Tools/NexusToolCreateLevelSequence.h"
#include "Tools/NexusToolBindActorToSequence.h"
#include "Tools/NexusToolAddCamera.h"
#include "Tools/NexusToolAddCameraCut.h"
#include "Tools/NexusToolSetKeyframes.h"
#include "Tools/NexusToolSetPlaybackRange.h"
#include "Tools/NexusToolGetSequenceKeys.h"
#include "Tools/NexusToolSaveAssets.h"
#include "Tools/NexusToolGetDirtyPackages.h"
#include "Tools/NexusToolCompileBlueprint.h"
#include "Tools/NexusToolGetRecentLogErrors.h"
#include "Tools/NexusToolAddBlueprintVariable.h"
#include "Tools/NexusToolCreateBlueprint.h"
#include "Tools/NexusToolAddBlueprintFunctionCall.h"
#include "Tools/NexusToolGetMaterialSummary.h"
#include "Tools/NexusToolGetNiagaraSummary.h"
#include "Tools/NexusToolStartPie.h"
#include "Tools/NexusToolStopPie.h"
#include "Tools/NexusToolRunAutomationTests.h"
#include "Tools/NexusToolGetAutomationResults.h"
#include "Tools/NexusToolDeleteActor.h"
#include "Tools/NexusToolDeleteAsset.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "Editor/Transactor.h"

FNexusEditorToolExecutor& FNexusEditorToolExecutor::Get()
{
    static TSharedRef<FNexusEditorToolExecutor> Singleton = MakeShared<FNexusEditorToolExecutor>();
    return *Singleton;
}

FNexusEditorToolExecutor::FNexusEditorToolExecutor()
{
    RegisterDefaultTools();
}

void FNexusEditorToolExecutor::RegisterDefaultTools()
{
    RegisterTool(MakeShared<FNexusToolGetSelection>());
    RegisterTool(MakeShared<FNexusToolListLevelActors>());
    RegisterTool(MakeShared<FNexusToolGetActorProperties>());
    RegisterTool(MakeShared<FNexusToolSearchAssets>());
    RegisterTool(MakeShared<FNexusToolGetAssetReferences>());
    RegisterTool(MakeShared<FNexusToolGetSequenceSummary>());
    RegisterTool(MakeShared<FNexusToolGetContentBrowserSelection>());
    RegisterTool(MakeShared<FNexusToolGetOpenAssetEditors>());
    RegisterTool(MakeShared<FNexusToolGetBlueprintSummary>());
    RegisterTool(MakeShared<FNexusToolGetMaterialSummary>());
    RegisterTool(MakeShared<FNexusToolGetNiagaraSummary>());
    RegisterTool(MakeShared<FNexusToolSetActorTransform>());
    RegisterTool(MakeShared<FNexusToolAddTransformKeyframe>());

    // F08: Scene & Asset Write
    RegisterTool(MakeShared<FNexusToolSpawnActor>());
    RegisterTool(MakeShared<FNexusToolRenameActor>());
    RegisterTool(MakeShared<FNexusToolSetActorProperty>());
    RegisterTool(MakeShared<FNexusToolAttachActor>());
    RegisterTool(MakeShared<FNexusToolDuplicateAsset>());
    RegisterTool(MakeShared<FNexusToolRenameAsset>());

    // F10: Sequencer Write & Read
    RegisterTool(MakeShared<FNexusToolCreateLevelSequence>());
    RegisterTool(MakeShared<FNexusToolBindActorToSequence>());
    RegisterTool(MakeShared<FNexusToolAddCamera>());
    RegisterTool(MakeShared<FNexusToolAddCameraCut>());
    RegisterTool(MakeShared<FNexusToolSetKeyframes>());
    RegisterTool(MakeShared<FNexusToolSetPlaybackRange>());
    RegisterTool(MakeShared<FNexusToolGetSequenceKeys>());

    // F11: Validation
    RegisterTool(MakeShared<FNexusToolSaveAssets>());
    RegisterTool(MakeShared<FNexusToolGetDirtyPackages>());
    RegisterTool(MakeShared<FNexusToolCompileBlueprint>());
    RegisterTool(MakeShared<FNexusToolGetRecentLogErrors>());

    // F09: Blueprint Write
    RegisterTool(MakeShared<FNexusToolCreateBlueprint>());
    RegisterTool(MakeShared<FNexusToolAddBlueprintVariable>());
    RegisterTool(MakeShared<FNexusToolAddBlueprintFunctionCall>());

    // Phase 4 / F11: PIE & Automation (T17)
    RegisterTool(MakeShared<FNexusToolStartPie>());
    RegisterTool(MakeShared<FNexusToolStopPie>());
    RegisterTool(MakeShared<FNexusToolRunAutomationTests>());
    RegisterTool(MakeShared<FNexusToolGetAutomationResults>());

    // Cleanup & Lifecycle
    RegisterTool(MakeShared<FNexusToolDeleteActor>());
    RegisterTool(MakeShared<FNexusToolDeleteAsset>());
}

void FNexusEditorToolExecutor::RegisterTool(const TSharedRef<INexusEditorTool>& Tool)
{
    FScopeLock Lock(&ToolsLock);
    RegisteredTools.Add(Tool->GetName(), Tool);
}

void FNexusEditorToolExecutor::UnregisterTool(const FString& ToolName)
{
    FScopeLock Lock(&ToolsLock);
    RegisteredTools.Remove(ToolName);
}

TSharedPtr<INexusEditorTool> FNexusEditorToolExecutor::FindTool(const FString& ToolName) const
{
    FScopeLock Lock(&ToolsLock);
    const TSharedRef<INexusEditorTool>* Found = RegisteredTools.Find(ToolName);
    return Found ? *Found : TSharedPtr<INexusEditorTool>();
}

TArray<TSharedPtr<INexusEditorTool>> FNexusEditorToolExecutor::GetTools() const
{
    FScopeLock Lock(&ToolsLock);
    TArray<TSharedPtr<INexusEditorTool>> Result;
    Result.Reserve(RegisteredTools.Num());
    for (const auto& Pair : RegisteredTools)
    {
        Result.Add(Pair.Value);
    }
    return Result;
}

void FNexusEditorToolExecutor::ExecuteToolAsync(
    const FString& ToolName,
    const TSharedPtr<FJsonObject>& Arguments,
    const FOnNexusToolExecutionComplete& OnComplete)
{
    if (IsInGameThread())
    {
        FNexusToolResult Result = ExecuteToolDirect(ToolName, Arguments);
        OnComplete.ExecuteIfBound(Result);
        return;
    }

    // Dispatch safely to Game Thread
    TWeakPtr<FNexusEditorToolExecutor> WeakSelf = AsShared();
    AsyncTask(ENamedThreads::GameThread, [WeakSelf, ToolName, Arguments, OnComplete]()
    {
        TSharedPtr<FNexusEditorToolExecutor> Pinned = WeakSelf.Pin();
        if (!Pinned.IsValid())
        {
            OnComplete.ExecuteIfBound(FNexusToolResult::Fail(TEXT("Tool executor was destroyed before execution.")));
            return;
        }

        FNexusToolResult Result = Pinned->ExecuteToolDirect(ToolName, Arguments);
        OnComplete.ExecuteIfBound(Result);
    });
}

FNexusToolResult FNexusEditorToolExecutor::ExecuteToolDirect(
    const FString& ToolName,
    const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    TSharedPtr<INexusEditorTool> Tool = FindTool(ToolName);
    if (!Tool.IsValid())
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Tool '%s' is not registered."), *ToolName));
    }

    const ENexusToolClass ToolClass = Tool->GetClass();
    if (ToolClass == ENexusToolClass::Read)
    {
        return Tool->Execute(Arguments);
    }

    // Write/Destructive tools run inside one Undo transaction.
    // FScopedTransaction::Cancel() only drops the undo record and leaves partial edits in place,
    // so on failure the transaction is committed and then undone to restore the previous state.
    // A transaction without changes is discarded by the undo buffer, so undo only when ours was recorded;
    // otherwise UndoTransaction() would revert the user's previous action.
    auto TopTransactionId = []() -> FGuid
    {
        const UTransactor* Trans = GEditor ? GEditor->Trans.Get() : nullptr;
        const FTransaction* Top = Trans && Trans->GetQueueLength() > 0 ? Trans->GetTransaction(Trans->GetQueueLength() - 1) : nullptr;
        return Top ? Top->GetContext().TransactionId : FGuid();
    };
    const FGuid TopBefore = TopTransactionId();
    FNexusToolResult Result;
    {
        const FScopedTransaction Transaction(FText::FromString(FString::Printf(TEXT("MotionSmith Nexus: %s"), *ToolName)));
        Result = Tool->Execute(Arguments);
    }
    if (!Result.bSuccess && GEditor && GEditor->Trans && GEditor->Trans->GetUndoCount() == 0 && TopTransactionId() != TopBefore)
    {
        GEditor->UndoTransaction(false);
    }

    return Result;
}

FNexusToolResult FNexusEditorToolExecutor::PreviewToolDirect(
    const FString& ToolName,
    const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    TSharedPtr<INexusEditorTool> Tool = FindTool(ToolName);
    if (!Tool.IsValid())
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Tool '%s' is not registered."), *ToolName));
    }
    if (!Tool->SupportsPreview())
    {
        return FNexusToolResult::Fail(TEXT("Preview is not supported by this tool."));
    }
    return Tool->Preview(Arguments);
}

TSharedRef<FJsonObject> FNexusEditorToolExecutor::GetCatalogJson() const
{
    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    TArray<TSharedPtr<FJsonValue>> ToolArray;

    TArray<TSharedPtr<INexusEditorTool>> ToolList = GetTools();
    for (const TSharedPtr<INexusEditorTool>& Tool : ToolList)
    {
        if (!Tool.IsValid()) continue;

        TSharedRef<FJsonObject> ToolObj = MakeShared<FJsonObject>();
        ToolObj->SetStringField(TEXT("name"), Tool->GetName());
        ToolObj->SetStringField(TEXT("description"), Tool->GetDescription());

        FString ClassStr;
        switch (Tool->GetClass())
        {
            case ENexusToolClass::Read: ClassStr = TEXT("read"); break;
            case ENexusToolClass::Write: ClassStr = TEXT("write"); break;
            case ENexusToolClass::Destructive: ClassStr = TEXT("destructive"); break;
        }
        ToolObj->SetStringField(TEXT("class"), ClassStr);
        ToolObj->SetBoolField(TEXT("supports_preview"), Tool->SupportsPreview());

        TSharedPtr<FJsonObject> InputSchema = Tool->GetInputSchema();
        if (InputSchema.IsValid())
        {
            ToolObj->SetObjectField(TEXT("input_schema"), InputSchema);
        }

        ToolArray.Add(MakeShared<FJsonValueObject>(ToolObj));
    }

    Root->SetArrayField(TEXT("tools"), ToolArray);
    return Root;
}
