#include "Tools/NexusToolStartPie.h"
#include "Editor.h"
#include "PlayInEditorDataTypes.h"
#include "Misc/PackageName.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolStartPie::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> ModeProp = MakeShared<FJsonObject>();
    ModeProp->SetStringField(TEXT("type"), TEXT("string"));
    ModeProp->SetStringField(TEXT("description"), TEXT("Session mode: 'pie' (Play in Editor with player controller) or 'simulate' (Simulate in Editor). Defaults to 'pie'."));
    TArray<TSharedPtr<FJsonValue>> EnumValues;
    EnumValues.Add(MakeShared<FJsonValueString>(TEXT("pie")));
    EnumValues.Add(MakeShared<FJsonValueString>(TEXT("simulate")));
    EnumValues.Add(MakeShared<FJsonValueString>(TEXT("PlayInEditor")));
    EnumValues.Add(MakeShared<FJsonValueString>(TEXT("SimulateInEditor")));
    ModeProp->SetArrayField(TEXT("enum"), EnumValues);
    Properties->SetObjectField(TEXT("mode"), ModeProp);

    TSharedPtr<FJsonObject> MapProp = MakeShared<FJsonObject>();
    MapProp->SetStringField(TEXT("type"), TEXT("string"));
    MapProp->SetStringField(TEXT("description"), TEXT("Optional map asset path override to load for the PIE session, e.g. '/Game/Maps/NexusTest'."));
    Properties->SetObjectField(TEXT("map"), MapProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    Schema->SetArrayField(TEXT("required"), TArray<TSharedPtr<FJsonValue>>());

    return Schema;
}

FNexusToolResult FNexusToolStartPie::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("Editor engine is not available."));
    }

    if (GEditor->PlayWorld != nullptr || GEditor->IsPlayingSessionInEditor() || GEditor->IsSimulatingInEditor() || GEditor->GetPlaySessionRequest().IsSet())
    {
        return FNexusToolResult::Fail(TEXT("A Play-In-Editor (PIE) session is already running or requested."));
    }

    FString MapPath;
    if (Arguments.IsValid() && Arguments->TryGetStringField(TEXT("map"), MapPath))
    {
        MapPath = MapPath.TrimStartAndEnd();
        if (!MapPath.IsEmpty() && MapPath.StartsWith(TEXT("/")) && !FPackageName::DoesPackageExist(MapPath))
        {
            return FNexusToolResult::Fail(FString::Printf(TEXT("Map package '%s' could not be found."), *MapPath));
        }
    }

    bool bSimulate = false;
    FString ModeStr;
    if (Arguments.IsValid() && Arguments->TryGetStringField(TEXT("mode"), ModeStr))
    {
        ModeStr = ModeStr.TrimStartAndEnd();
        if (ModeStr.Equals(TEXT("simulate"), ESearchCase::IgnoreCase) || ModeStr.Equals(TEXT("SimulateInEditor"), ESearchCase::IgnoreCase))
        {
            bSimulate = true;
        }
        else if (!ModeStr.IsEmpty() && !ModeStr.Equals(TEXT("pie"), ESearchCase::IgnoreCase) && !ModeStr.Equals(TEXT("PlayInEditor"), ESearchCase::IgnoreCase))
        {
            return FNexusToolResult::Fail(FString::Printf(TEXT("Invalid mode '%s'. Expected 'pie' or 'simulate'."), *ModeStr));
        }
    }

    FRequestPlaySessionParams Params;
    Params.SessionDestination = EPlaySessionDestinationType::InProcess;
    Params.WorldType = bSimulate ? EPlaySessionWorldType::SimulateInEditor : EPlaySessionWorldType::PlayInEditor;
    if (!MapPath.IsEmpty())
    {
        Params.GlobalMapOverride = MapPath;
    }

    GEditor->RequestPlaySession(Params);

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("mode"), bSimulate ? TEXT("SimulateInEditor") : TEXT("PlayInEditor"));
    if (!MapPath.IsEmpty())
    {
        Data->SetStringField(TEXT("map"), MapPath);
    }
    Data->SetBoolField(TEXT("session_requested"), true);

    const FString Summary = FString::Printf(TEXT("Requested Play-In-Editor session in '%s' mode%s."),
        bSimulate ? TEXT("SimulateInEditor") : TEXT("PlayInEditor"),
        MapPath.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" for map '%s'"), *MapPath));

    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolStartPie::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString MapPath;
    if (Arguments.IsValid() && Arguments->TryGetStringField(TEXT("map"), MapPath))
    {
        MapPath = MapPath.TrimStartAndEnd();
        if (!MapPath.IsEmpty() && MapPath.StartsWith(TEXT("/")) && !FPackageName::DoesPackageExist(MapPath))
        {
            return FNexusToolResult::Fail(FString::Printf(TEXT("Map package '%s' could not be found."), *MapPath));
        }
    }

    bool bSimulate = false;
    FString ModeStr;
    if (Arguments.IsValid() && Arguments->TryGetStringField(TEXT("mode"), ModeStr))
    {
        ModeStr = ModeStr.TrimStartAndEnd();
        if (ModeStr.Equals(TEXT("simulate"), ESearchCase::IgnoreCase) || ModeStr.Equals(TEXT("SimulateInEditor"), ESearchCase::IgnoreCase))
        {
            bSimulate = true;
        }
        else if (!ModeStr.IsEmpty() && !ModeStr.Equals(TEXT("pie"), ESearchCase::IgnoreCase) && !ModeStr.Equals(TEXT("PlayInEditor"), ESearchCase::IgnoreCase))
        {
            return FNexusToolResult::Fail(FString::Printf(TEXT("Invalid mode '%s'. Expected 'pie' or 'simulate'."), *ModeStr));
        }
    }

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), TEXT("EditorSession"));
    Change->SetStringField(TEXT("field"), TEXT("pie_state"));
    Change->SetStringField(TEXT("before"), TEXT("Stopped"));
    Change->SetStringField(TEXT("after"), bSimulate ? TEXT("SimulateInEditor") : TEXT("PlayInEditor"));
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would start Play-In-Editor session (mode: %s)."),
        bSimulate ? TEXT("SimulateInEditor") : TEXT("PlayInEditor"));

    return FNexusToolResult::Ok(RootData, Summary);
}
