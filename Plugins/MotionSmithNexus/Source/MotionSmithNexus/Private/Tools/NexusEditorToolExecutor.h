#pragma once

#include "CoreMinimal.h"
#include "Tools/NexusEditorTool.h"
#include "Async/Async.h"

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
     * Synchronous execution on the Game Thread. Must only be called from Game Thread.
     */
    FNexusToolResult ExecuteToolDirect(
        const FString& ToolName,
        const TSharedPtr<FJsonObject>& Arguments);

    /** Runs a tool's side-effect-free Preview() on the Game Thread (see INexusEditorTool::Preview). */
    FNexusToolResult PreviewToolDirect(
        const FString& ToolName,
        const TSharedPtr<FJsonObject>& Arguments);

    /** Generates a JSON array containing descriptors (name, description, class, schema) of all tools */
    TSharedRef<FJsonObject> GetCatalogJson() const;

private:
    void RegisterDefaultTools();

    TMap<FString, TSharedRef<INexusEditorTool>> RegisteredTools;
    mutable FCriticalSection ToolsLock;
};
