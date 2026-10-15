#pragma once

#include "CoreMinimal.h"
#include "Tools/NexusEditorTool.h"
#include "Async/Async.h"

struct FNexusTaskTransaction
{
    FGuid Id;
    FString Tool;
    FString Title;
};

struct FNexusTaskPackageBackup
{
    FString PackageName;
    FString BackupFilePath;
    FString TargetFilePath;
    bool bCreatedNew = false;
};

struct FNexusTaskRecord
{
    FString TaskId;
    TArray<FNexusTaskTransaction> Transactions;
    TArray<FNexusTaskPackageBackup> SavedPackageBackups;
    bool bUndone = false;
};

DECLARE_DELEGATE_OneParam(FOnNexusToolExecutionComplete, const FNexusToolResult&);

/**
 * Executes Editor tools safely on the Game Thread with transaction tracking and permission barriers.
 */
class FNexusEditorToolExecutor : public TSharedFromThis<FNexusEditorToolExecutor>
{
public:
    static FNexusEditorToolExecutor& Get();

    FNexusEditorToolExecutor();
    ~FNexusEditorToolExecutor() = default;

    /** Registers a tool with the executor */
    void RegisterTool(const TSharedRef<INexusEditorTool>& Tool);

    /** Unregisters a tool by name */
    void UnregisterTool(const FString& ToolName);

    /** Finds a registered tool */
    TSharedPtr<INexusEditorTool> FindTool(const FString& ToolName) const;

    /** Returns all registered tools */
    TArray<TSharedPtr<INexusEditorTool>> GetTools() const;

    /**
     * Executes a tool by name. If not on the game thread, marshals execution to the Game Thread.
     * Write/Destructive tools are automatically wrapped in an FScopedTransaction.
     *
     * @param ToolName Name of the tool to execute.
     * @param Arguments Input parameters as a JSON object.
     * @param OnComplete Completion callback invoked with the result.
     */
    void ExecuteToolAsync(
        const FString& ToolName,
        const TSharedPtr<FJsonObject>& Arguments,
        const FOnNexusToolExecutionComplete& OnComplete);

    /**
     * Overload accepting an optional TaskId for task-scoped transaction tracking and undo.
     */
    void ExecuteToolAsync(
        const FString& ToolName,
        const TSharedPtr<FJsonObject>& Arguments,
        const FString& TaskId,
        const FOnNexusToolExecutionComplete& OnComplete);

    /**
     * Synchronous execution on the Game Thread. Must only be called from Game Thread.
     */
    FNexusToolResult ExecuteToolDirect(
        const FString& ToolName,
        const TSharedPtr<FJsonObject>& Arguments,
        const FString& TaskId = FString());

    /** Runs a tool's side-effect-free Preview() on the Game Thread (see INexusEditorTool::Preview). */
    FNexusToolResult PreviewToolDirect(
        const FString& ToolName,
        const TSharedPtr<FJsonObject>& Arguments);

    /**
     * Queries recorded transactions and undoability status for a task (T16). Game thread.
     * Returns JSON: { task_id, transactions: [{id, title, tool}], undoable: bool, reason: string, saved_packages: [...], undone: bool }
     */
    TSharedRef<FJsonObject> DescribeTask(const FString& TaskId) const;

    /**
     * Reverts all Editor transactions and restores saved packages associated with a task (T16). Game thread.
     */
    FNexusToolResult UndoTask(const FString& TaskId);

    /** Generates a JSON array containing descriptors (name, description, class, schema) of all tools */
    TSharedRef<FJsonObject> GetCatalogJson() const;

private:
    void RegisterDefaultTools();
    void BackupPackagesForTask(const FString& TaskId, const TSharedPtr<FJsonObject>& Arguments);

    TMap<FString, TSharedRef<INexusEditorTool>> RegisteredTools;
    mutable FCriticalSection ToolsLock;

    mutable FCriticalSection TasksLock;
    TMap<FString, FNexusTaskRecord> TaskRecords;
};
