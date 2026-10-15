#include "Tools/NexusToolDescribeTask.h"
#include "Tools/NexusEditorToolExecutor.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolDescribeTask::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> TaskIdProp = MakeShared<FJsonObject>();
    TaskIdProp->SetStringField(TEXT("type"), TEXT("string"));
    TaskIdProp->SetStringField(TEXT("description"), TEXT("The task identifier to describe."));
    Properties->SetObjectField(TEXT("task_id"), TaskIdProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    Schema->SetArrayField(TEXT("required"), {MakeShared<FJsonValueString>(TEXT("task_id"))});
    return Schema;
}

FNexusToolResult FNexusToolDescribeTask::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    if (!Arguments.IsValid())
    {
        return FNexusToolResult::Fail(TEXT("Missing arguments object."));
    }

    FString TaskId;
    if (!Arguments->TryGetStringField(TEXT("task_id"), TaskId) || TaskId.TrimStartAndEnd().IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("Field 'task_id' is required and must be non-empty."));
    }
    TaskId = TaskId.TrimStartAndEnd();

    TSharedRef<FJsonObject> TaskData = FNexusEditorToolExecutor::Get().DescribeTask(TaskId);
    return FNexusToolResult::Ok(TaskData, FString::Printf(TEXT("Described task '%s'."), *TaskId));
}
