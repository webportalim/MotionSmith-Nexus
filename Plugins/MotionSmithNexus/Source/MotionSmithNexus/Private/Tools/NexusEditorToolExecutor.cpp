#include "Tools/NexusEditorToolExecutor.h"
#include "Bridge/NexusSettings.h"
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
#include "Tools/NexusToolDescribeTask.h"
#include "Tools/NexusToolCaptureViewport.h"
#include "Tools/NexusToolCaptureSequenceFrame.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "Editor/Transactor.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "PackageTools.h"
#include "UObject/Package.h"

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

    // Task Inspection (T16)
    RegisterTool(MakeShared<FNexusToolDescribeTask>());

    // Visual Context (T18)
    RegisterTool(MakeShared<FNexusToolCaptureViewport>());
    RegisterTool(MakeShared<FNexusToolCaptureSequenceFrame>());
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
    ExecuteToolAsync(ToolName, Arguments, FString(), OnComplete);
}

void FNexusEditorToolExecutor::ExecuteToolAsync(
    const FString& ToolName,
    const TSharedPtr<FJsonObject>& Arguments,
    const FString& TaskId,
    const FOnNexusToolExecutionComplete& OnComplete)
{
    if (IsInGameThread())
    {
        FNexusToolResult Result = ExecuteToolDirect(ToolName, Arguments, TaskId);
        OnComplete.ExecuteIfBound(Result);
        return;
    }

    // Dispatch safely to Game Thread
    TWeakPtr<FNexusEditorToolExecutor> WeakSelf = AsShared();
    AsyncTask(ENamedThreads::GameThread, [WeakSelf, ToolName, Arguments, TaskId, OnComplete]()
    {
        TSharedPtr<FNexusEditorToolExecutor> Pinned = WeakSelf.Pin();
        if (!Pinned.IsValid())
        {
            OnComplete.ExecuteIfBound(FNexusToolResult::Fail(TEXT("Tool executor was destroyed before execution.")));
            return;
        }

        FNexusToolResult Result = Pinned->ExecuteToolDirect(ToolName, Arguments, TaskId);
        OnComplete.ExecuteIfBound(Result);
    });
}

FNexusToolResult FNexusEditorToolExecutor::ExecuteToolDirect(
    const FString& ToolName,
    const TSharedPtr<FJsonObject>& Arguments,
    const FString& TaskId)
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

    // Revalidate against current Editor policy before any backup or transaction.
    if (!Arguments.IsValid()) return FNexusToolResult::Fail(TEXT("Missing arguments."));
    for (const FString& Key : Tool->GetWritePathArguments())
    {
        const auto Value = Arguments->TryGetField(Key);
        if (!Value) continue;
        TArray<TSharedPtr<FJsonValue>> Paths;
        if (Value->Type == EJson::Array) Paths = Value->AsArray();
        else Paths.Add(Value);
        for (const auto& PathValue : Paths)
        {
            FString Path;
            if (!PathValue.IsValid() || !PathValue->TryGetString(Path) || Path.Contains(TEXT("..")) || Path.Contains(TEXT("\\")))
                return FNexusToolResult::Fail(TEXT("Invalid content write path."));
            bool bAllowed = false;
            for (FString Root : GetDefault<UNexusSettings>()->AllowedContentPaths)
            {
                Root.RemoveFromEnd(TEXT("/"));
                if (Path == Root || Path.StartsWith(Root + TEXT("/"), ESearchCase::CaseSensitive)) { bAllowed = true; break; }
            }
            if (!bAllowed) return FNexusToolResult::Fail(TEXT("Content path is outside the allowed project paths."));
        }
    }

    if (ToolName == TEXT("save_assets") && !TaskId.IsEmpty())
    {
        BackupPackagesForTask(TaskId, Arguments);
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
    const FString TxTitle = FString::Printf(TEXT("MotionSmith Nexus: %s"), *ToolName);
    {
        const FScopedTransaction Transaction(FText::FromString(TxTitle));
        Result = Tool->Execute(Arguments);
    }
    if (!Result.bSuccess && GEditor && GEditor->Trans && GEditor->Trans->GetUndoCount() == 0 && TopTransactionId() != TopBefore)
    {
        GEditor->UndoTransaction(false);
    }

    if (Result.bSuccess && !TaskId.IsEmpty())
    {
        const FGuid TopAfter = TopTransactionId();
        if (TopAfter.IsValid() && TopAfter != TopBefore)
        {
            FScopeLock TasksScopeLock(&TasksLock);
            FNexusTaskRecord& Record = TaskRecords.FindOrAdd(TaskId);
            Record.TaskId = TaskId;
            FNexusTaskTransaction Tx;
            Tx.Id = TopAfter;
            Tx.Tool = ToolName;
            Tx.Title = TxTitle;
            Record.Transactions.Add(Tx);
        }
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

void FNexusEditorToolExecutor::BackupPackagesForTask(const FString& TaskId, const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());
    if (TaskId.IsEmpty() || !Arguments.IsValid())
    {
        return;
    }

    const TArray<TSharedPtr<FJsonValue>>* PackageValues = nullptr;
    if (!Arguments->TryGetArrayField(TEXT("packages"), PackageValues) || !PackageValues || PackageValues->Num() == 0)
    {
        return;
    }

    FScopeLock Lock(&TasksLock);
    FNexusTaskRecord& Record = TaskRecords.FindOrAdd(TaskId);
    Record.TaskId = TaskId;

    const FString BackupBaseDir = FPaths::ProjectSavedDir() / TEXT("MotionSmithNexus/task-backups") / TaskId;

    for (const TSharedPtr<FJsonValue>& Value : *PackageValues)
    {
        if (!Value.IsValid() || Value->Type != EJson::String)
        {
            continue;
        }

        const FString RequestedPath = Value->AsString().TrimStartAndEnd();
        if (RequestedPath.IsEmpty())
        {
            continue;
        }

        const FString PackageName = FPackageName::ObjectPathToPackageName(RequestedPath);

        const bool bAlreadyBackedUp = Record.SavedPackageBackups.ContainsByPredicate(
            [&PackageName](const FNexusTaskPackageBackup& Item)
            {
                return Item.PackageName == PackageName;
            });
        if (bAlreadyBackedUp)
        {
            continue;
        }

        UPackage* Pkg = FindPackage(nullptr, *PackageName);
        const bool bIsMap = Pkg && Pkg->ContainsMap();
        FString TargetFilePath = FPackageName::LongPackageNameToFilename(
            PackageName,
            bIsMap ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension());

        if (!IFileManager::Get().FileExists(*TargetFilePath))
        {
            FString AltFilePath = FPackageName::LongPackageNameToFilename(
                PackageName,
                bIsMap ? FPackageName::GetAssetPackageExtension() : FPackageName::GetMapPackageExtension());
            if (IFileManager::Get().FileExists(*AltFilePath))
            {
                TargetFilePath = AltFilePath;
            }
        }

        const bool bExistsOnDisk = IFileManager::Get().FileExists(*TargetFilePath);

        FNexusTaskPackageBackup Backup;
        Backup.PackageName = PackageName;
        Backup.TargetFilePath = TargetFilePath;

        if (bExistsOnDisk)
        {
            Backup.bCreatedNew = false;

            FString SafeName = PackageName;
            SafeName.ReplaceInline(TEXT("/"), TEXT("_"));
            if (SafeName.StartsWith(TEXT("_")))
            {
                SafeName.RemoveAt(0);
            }
            const FString Ext = FPaths::GetExtension(TargetFilePath, true);
            Backup.BackupFilePath = BackupBaseDir / (SafeName + Ext);

            IFileManager::Get().MakeDirectory(*BackupBaseDir, true);
            IFileManager::Get().Copy(*Backup.BackupFilePath, *TargetFilePath, true);
        }
        else
        {
            Backup.BackupFilePath = TEXT("");
            Backup.bCreatedNew = true;
        }

        Record.SavedPackageBackups.Add(Backup);
    }
}

TSharedRef<FJsonObject> FNexusEditorToolExecutor::DescribeTask(const FString& TaskId) const
{
    TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
    Result->SetStringField(TEXT("task_id"), TaskId);

    FScopeLock Lock(&TasksLock);
    const FNexusTaskRecord* FoundRecord = TaskRecords.Find(TaskId);

    TArray<TSharedPtr<FJsonValue>> TxArray;
    TArray<TSharedPtr<FJsonValue>> SavedPkgsArray;

    if (!FoundRecord)
    {
        Result->SetArrayField(TEXT("transactions"), TxArray);
        Result->SetBoolField(TEXT("undoable"), false);
        Result->SetStringField(TEXT("reason"), TEXT("unknown task"));
        Result->SetArrayField(TEXT("saved_packages"), SavedPkgsArray);
        Result->SetBoolField(TEXT("undone"), false);
        return Result;
    }

    if (FoundRecord->Transactions.IsEmpty() && FoundRecord->SavedPackageBackups.IsEmpty())
    {
        Result->SetArrayField(TEXT("transactions"), TxArray);
        Result->SetBoolField(TEXT("undoable"), true);
        Result->SetStringField(TEXT("reason"), TEXT("Nothing to undo."));
        Result->SetArrayField(TEXT("saved_packages"), SavedPkgsArray);
        Result->SetBoolField(TEXT("undone"), FoundRecord->bUndone);
        return Result;
    }

    for (const FNexusTaskTransaction& Tx : FoundRecord->Transactions)
    {
        TSharedRef<FJsonObject> TxObj = MakeShared<FJsonObject>();
        TxObj->SetStringField(TEXT("id"), Tx.Id.ToString(EGuidFormats::DigitsWithHyphens));
        TxObj->SetStringField(TEXT("title"), Tx.Title);
        TxObj->SetStringField(TEXT("tool"), Tx.Tool);
        TxArray.Add(MakeShared<FJsonValueObject>(TxObj));
    }
    Result->SetArrayField(TEXT("transactions"), TxArray);

    for (const FNexusTaskPackageBackup& Pkg : FoundRecord->SavedPackageBackups)
    {
        SavedPkgsArray.Add(MakeShared<FJsonValueString>(Pkg.PackageName));
    }
    Result->SetArrayField(TEXT("saved_packages"), SavedPkgsArray);
    Result->SetBoolField(TEXT("undone"), FoundRecord->bUndone);

    if (FoundRecord->bUndone)
    {
        Result->SetBoolField(TEXT("undoable"), false);
        Result->SetStringField(TEXT("reason"), TEXT("Task has already been undone."));
        return Result;
    }

    const int32 N = FoundRecord->Transactions.Num();
    if (N == 0)
    {
        Result->SetBoolField(TEXT("undoable"), true);
        Result->SetStringField(TEXT("reason"), TEXT(""));
        return Result;
    }

    const UTransactor* Trans = GEditor ? GEditor->Trans.Get() : nullptr;
    if (!Trans)
    {
        Result->SetBoolField(TEXT("undoable"), false);
        Result->SetStringField(TEXT("reason"), TEXT("Transaction manager is not available."));
        return Result;
    }

    if (Trans->GetUndoCount() != 0)
    {
        Result->SetBoolField(TEXT("undoable"), false);
        Result->SetStringField(TEXT("reason"), TEXT("Later edits exist after this task; undo them first or use Ctrl+Z manually."));
        return Result;
    }

    const int32 QueueLen = Trans->GetQueueLength();
    if (QueueLen < N)
    {
        Result->SetBoolField(TEXT("undoable"), false);
        Result->SetStringField(TEXT("reason"), TEXT("Later edits exist after this task; undo them first or use Ctrl+Z manually."));
        return Result;
    }

    bool bMatches = true;
    for (int32 i = 0; i < N; ++i)
    {
        const FTransaction* TransTx = Trans->GetTransaction(QueueLen - 1 - i);
        if (!TransTx || TransTx->GetContext().TransactionId != FoundRecord->Transactions[N - 1 - i].Id)
        {
            bMatches = false;
            break;
        }
    }

    if (!bMatches)
    {
        Result->SetBoolField(TEXT("undoable"), false);
        Result->SetStringField(TEXT("reason"), TEXT("Later edits exist after this task; undo them first or use Ctrl+Z manually."));
    }
    else
    {
        Result->SetBoolField(TEXT("undoable"), true);
        Result->SetStringField(TEXT("reason"), TEXT(""));
    }

    return Result;
}

FNexusToolResult FNexusEditorToolExecutor::UndoTask(const FString& TaskId)
{
    check(IsInGameThread());

    FScopeLock Lock(&TasksLock);
    FNexusTaskRecord* FoundRecord = TaskRecords.Find(TaskId);

    if (!FoundRecord)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Unknown task '%s'."), *TaskId));
    }

    if (FoundRecord->Transactions.IsEmpty() && FoundRecord->SavedPackageBackups.IsEmpty())
    {
        return FNexusToolResult::Ok(nullptr, TEXT("Nothing to undo."));
    }

    if (FoundRecord->bUndone)
    {
        return FNexusToolResult::Ok(nullptr, TEXT("Task has already been undone."));
    }

    const int32 N = FoundRecord->Transactions.Num();
    if (N > 0)
    {
        UTransactor* Trans = GEditor ? GEditor->Trans.Get() : nullptr;
        if (!Trans)
        {
            return FNexusToolResult::Fail(TEXT("Transaction manager is not available."));
        }

        if (Trans->GetUndoCount() != 0 || Trans->GetQueueLength() < N)
        {
            return FNexusToolResult::Fail(TEXT("Later edits exist after this task; undo them first or use Ctrl+Z manually."));
        }

        const int32 QueueLen = Trans->GetQueueLength();
        for (int32 i = 0; i < N; ++i)
        {
            const FTransaction* TransTx = Trans->GetTransaction(QueueLen - 1 - i);
            if (!TransTx || TransTx->GetContext().TransactionId != FoundRecord->Transactions[N - 1 - i].Id)
            {
                return FNexusToolResult::Fail(TEXT("Later edits exist after this task; undo them first or use Ctrl+Z manually."));
            }
        }

        for (int32 Step = 0; Step < N; ++Step)
        {
            const FGuid ExpectedId = FoundRecord->Transactions[N - 1 - Step].Id;
            // UndoTransaction() keeps undone entries in the queue and advances the undo count,
            // so the next entry to undo sits below the already-undone ones.
            const int32 NextIndex = Trans->GetQueueLength() - 1 - Trans->GetUndoCount();
            const FTransaction* CurrentTop = NextIndex >= 0 ? Trans->GetTransaction(NextIndex) : nullptr;
            if (!CurrentTop || CurrentTop->GetContext().TransactionId != ExpectedId)
            {
                return FNexusToolResult::Fail(FString::Printf(
                    TEXT("Undo failed at step %d: transaction mismatch on top of undo stack."), Step));
            }

            const bool bUndone = GEditor->UndoTransaction(false);
            if (!bUndone)
            {
                return FNexusToolResult::Fail(FString::Printf(
                    TEXT("Undo failed at step %d: GEditor->UndoTransaction returned false."), Step));
            }
        }
    }

    int32 RestoredPackages = 0;
    int32 DeletedPackages = 0;
    TArray<UPackage*> PackagesToReload;

    for (const FNexusTaskPackageBackup& Backup : FoundRecord->SavedPackageBackups)
    {
        if (Backup.bCreatedNew)
        {
            if (Backup.PackageName.StartsWith(TEXT("/Game/")))
            {
                if (IFileManager::Get().FileExists(*Backup.TargetFilePath))
                {
                    if (IFileManager::Get().Delete(*Backup.TargetFilePath, false, true))
                    {
                        DeletedPackages++;
                    }
                }
                UPackage* Pkg = FindPackage(nullptr, *Backup.PackageName);
                if (Pkg)
                {
                    Pkg->SetDirtyFlag(false);
                }
            }
        }
        else
        {
            if (IFileManager::Get().FileExists(*Backup.BackupFilePath))
            {
                if (IFileManager::Get().Copy(*Backup.TargetFilePath, *Backup.BackupFilePath, true, true) == COPY_OK)
                {
                    RestoredPackages++;
                    UPackage* Pkg = FindPackage(nullptr, *Backup.PackageName);
                    if (Pkg)
                    {
                        PackagesToReload.AddUnique(Pkg);
                    }
                }
            }
        }
    }

    if (PackagesToReload.Num() > 0)
    {
        FText ErrorMessage;
        UPackageTools::ReloadPackages(PackagesToReload, ErrorMessage, UPackageTools::EReloadPackagesInteractionMode::AssumePositive);
    }

    FoundRecord->bUndone = true;

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("task_id"), TaskId);
    Data->SetNumberField(TEXT("undone_transactions"), N);
    Data->SetNumberField(TEXT("restored_packages"), RestoredPackages);
    Data->SetNumberField(TEXT("deleted_packages"), DeletedPackages);

    return FNexusToolResult::Ok(Data, FString::Printf(TEXT("Successfully undid task '%s'."), *TaskId));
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
