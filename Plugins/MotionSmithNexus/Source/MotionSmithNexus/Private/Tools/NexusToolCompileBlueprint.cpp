#include "Tools/NexusToolCompileBlueprint.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Logging/TokenizedMessage.h"
#include "UObject/SoftObjectPath.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolCompileBlueprint::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> BpProp = MakeShared<FJsonObject>();
    BpProp->SetStringField(TEXT("type"), TEXT("string"));
    BpProp->SetStringField(TEXT("description"), TEXT("Asset path of the Blueprint to compile, e.g. '/Game/Blueprints/BP_MyActor'."));
    Properties->SetObjectField(TEXT("blueprint_path"), BpProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("blueprint_path")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("asset_path"), TEXT("blueprint_path"));
    return Schema;
}

static FString BlueprintCompileStatusToString(EBlueprintStatus Status)
{
    switch (Status)
    {
        case BS_Unknown: return TEXT("Unknown");
        case BS_Dirty: return TEXT("Dirty");
        case BS_Error: return TEXT("Error");
        case BS_UpToDate: return TEXT("UpToDate");
        case BS_BeingCreated: return TEXT("BeingCreated");
        case BS_UpToDateWithWarnings: return TEXT("UpToDateWithWarnings");
        default: return TEXT("Unknown");
    }
}

static UBlueprint* LoadBlueprintFromPath(const TSharedPtr<FJsonObject>& Arguments, FString& OutPath, FString& OutError)
{
    if (!Arguments.IsValid())
    {
        OutError = TEXT("Missing arguments.");
        return nullptr;
    }

    INexusEditorTool::TryGetArgument(Arguments, TEXT("asset_path"), TEXT("blueprint_path"), OutPath);
    OutPath = OutPath.TrimStartAndEnd();

    if (OutPath.IsEmpty())
    {
        OutError = TEXT("'asset_path' is required.");
        return nullptr;
    }

    UBlueprint* BP = Cast<UBlueprint>(FSoftObjectPath(OutPath).TryLoad());
    if (!BP)
    {
        BP = LoadObject<UBlueprint>(nullptr, *OutPath);
    }

    if (!BP)
    {
        OutError = FString::Printf(TEXT("Could not find or load Blueprint at '%s'."), *OutPath);
        return nullptr;
    }

    return BP;
}

FNexusToolResult FNexusToolCompileBlueprint::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString BpPath, Error;
    UBlueprint* BP = LoadBlueprintFromPath(Arguments, BpPath, Error);
    if (!BP) return FNexusToolResult::Fail(Error);

    BP->Modify();

    const EBlueprintStatus StatusBefore = BP->Status;
    FCompilerResultsLog CompilerLog;
    FKismetEditorUtilities::CompileBlueprint(BP, EBlueprintCompileOptions::None, &CompilerLog);
    const EBlueprintStatus StatusAfter = BP->Status;

    BP->MarkPackageDirty();

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("blueprint_path"), BpPath);
    Data->SetStringField(TEXT("status_before"), BlueprintCompileStatusToString(StatusBefore));
    Data->SetStringField(TEXT("status_after"), BlueprintCompileStatusToString(StatusAfter));
    Data->SetBoolField(TEXT("is_up_to_date"), StatusAfter == BS_UpToDate || StatusAfter == BS_UpToDateWithWarnings);
    Data->SetBoolField(TEXT("has_errors"), StatusAfter == BS_Error);

    TArray<TSharedPtr<FJsonValue>> Errors, Warnings;
    for (const auto& Message : CompilerLog.Messages)
    {
        // Bound payload size while ensuring early warnings cannot hide later errors.
        const auto Text = MakeShared<FJsonValueString>(Message->ToText().ToString().Left(512));
        if (Message->GetSeverity() == EMessageSeverity::Error && Errors.Num() < 16) Errors.Add(Text);
        else if (Message->GetSeverity() == EMessageSeverity::Warning && Warnings.Num() < 8) Warnings.Add(Text);
    }
    Data->SetArrayField(TEXT("errors"), Errors);
    Data->SetArrayField(TEXT("warnings"), Warnings);
    Data->SetNumberField(TEXT("error_count"), CompilerLog.NumErrors);
    Data->SetNumberField(TEXT("warning_count"), CompilerLog.NumWarnings);

    const FString Summary = FString::Printf(TEXT("Compiled Blueprint '%s': %s (was %s)."),
        *BP->GetName(), *BlueprintCompileStatusToString(StatusAfter), *BlueprintCompileStatusToString(StatusBefore));
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolCompileBlueprint::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString BpPath, Error;
    UBlueprint* BP = LoadBlueprintFromPath(Arguments, BpPath, Error);
    if (!BP) return FNexusToolResult::Fail(Error);

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), BP->GetName());
    Change->SetStringField(TEXT("field"), TEXT("compile_status"));
    Change->SetStringField(TEXT("before"), BlueprintCompileStatusToString(BP->Status));
    Change->SetStringField(TEXT("after"), TEXT("UpToDate"));
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would compile Blueprint '%s' (current status: %s)."),
        *BP->GetName(), *BlueprintCompileStatusToString(BP->Status));
    return FNexusToolResult::Ok(RootData, Summary);
}
