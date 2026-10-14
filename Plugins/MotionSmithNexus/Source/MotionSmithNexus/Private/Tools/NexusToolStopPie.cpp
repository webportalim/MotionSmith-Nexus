#include "Tools/NexusToolStopPie.h"
#include "Editor.h"
#include "PlayInEditorDataTypes.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolStopPie::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));
    Schema->SetObjectField(TEXT("properties"), MakeShared<FJsonObject>());
    Schema->SetArrayField(TEXT("required"), TArray<TSharedPtr<FJsonValue>>());
    return Schema;
}

FNexusToolResult FNexusToolStopPie::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("Editor engine is not available."));
    }

    const bool bHasPlayWorld = GEditor->PlayWorld != nullptr;
    const bool bIsPlaying = GEditor->IsPlayingSessionInEditor();
    const bool bIsSimulating = GEditor->IsSimulatingInEditor();
    const bool bHasRequest = GEditor->GetPlaySessionRequest().IsSet();

    if (!bHasPlayWorld && !bIsPlaying && !bIsSimulating && !bHasRequest)
    {
        return FNexusToolResult::Fail(TEXT("No active Play-In-Editor (PIE) session is running."));
    }

    if (bHasRequest)
    {
        GEditor->CancelRequestPlaySession();
    }

    if (bHasPlayWorld || bIsPlaying || bIsSimulating)
    {
        GEditor->RequestEndPlayMap();
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetBoolField(TEXT("session_stopped"), true);
    Data->SetBoolField(TEXT("was_running"), bHasPlayWorld || bIsPlaying || bIsSimulating);

    const FString Summary = TEXT("Stopped Play-In-Editor session.");
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolStopPie::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), TEXT("EditorSession"));
    Change->SetStringField(TEXT("field"), TEXT("pie_state"));
    Change->SetStringField(TEXT("before"), TEXT("Running"));
    Change->SetStringField(TEXT("after"), TEXT("Stopped"));
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    return FNexusToolResult::Ok(RootData, TEXT("Preview: would stop active Play-In-Editor session."));
}
