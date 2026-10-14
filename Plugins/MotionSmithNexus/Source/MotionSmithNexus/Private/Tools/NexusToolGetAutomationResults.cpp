#include "Tools/NexusToolGetAutomationResults.h"
#include "Tools/NexusAutomationRunner.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolGetAutomationResults::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> RunIdProp = MakeShared<FJsonObject>();
    RunIdProp->SetStringField(TEXT("type"), TEXT("string"));
    RunIdProp->SetStringField(TEXT("description"), TEXT("Optional identifier of the automation test run. If omitted, returns the latest run."));
    Properties->SetObjectField(TEXT("run_id"), RunIdProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    Schema->SetArrayField(TEXT("required"), TArray<TSharedPtr<FJsonValue>>());

    return Schema;
}

FNexusToolResult FNexusToolGetAutomationResults::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString RunId;
    if (Arguments.IsValid())
    {
        Arguments->TryGetStringField(TEXT("run_id"), RunId);
    }
    RunId = RunId.TrimStartAndEnd();

    TSharedPtr<FNexusAutomationRunSession> Session = FNexusAutomationRunner::Get().GetSession(RunId);
    if (!Session.IsValid())
    {
        if (RunId.IsEmpty())
        {
            return FNexusToolResult::Fail(TEXT("No automation test runs have been started."));
        }
        return FNexusToolResult::Fail(FString::Printf(TEXT("Automation run '%s' was not found."), *RunId));
    }

    int32 PassedCount = 0;
    int32 FailedCount = 0;
    int32 AbortedCount = 0;
    double TotalDuration = 0.0;
    TArray<TSharedPtr<FJsonValue>> TestsArray;

    for (const FNexusAutomationTestItemResult& Item : Session->CompletedResults)
    {
        if (Item.bAborted)
        {
            AbortedCount++;
            FailedCount++;
        }
        else if (Item.bPassed)
        {
            PassedCount++;
        }
        else
        {
            FailedCount++;
        }
        TotalDuration += Item.DurationSeconds;

        TArray<TSharedPtr<FJsonValue>> ErrorsJson;
        for (const FString& Err : Item.Errors)
        {
            ErrorsJson.Add(MakeShared<FJsonValueString>(Err));
        }

        TArray<TSharedPtr<FJsonValue>> WarningsJson;
        for (const FString& Warn : Item.Warnings)
        {
            WarningsJson.Add(MakeShared<FJsonValueString>(Warn));
        }

        TSharedRef<FJsonObject> TestObj = MakeShared<FJsonObject>();
        TestObj->SetStringField(TEXT("test_name"), Item.TestName);
        TestObj->SetStringField(TEXT("full_path"), Item.FullPath);
        TestObj->SetStringField(TEXT("display_name"), Item.DisplayName);
        TestObj->SetBoolField(TEXT("passed"), Item.bPassed);
        TestObj->SetBoolField(TEXT("aborted"), Item.bAborted);
        TestObj->SetNumberField(TEXT("duration_seconds"), Item.DurationSeconds);
        TestObj->SetNumberField(TEXT("error_count"), Item.ErrorCount);
        TestObj->SetNumberField(TEXT("warning_count"), Item.WarningCount);
        TestObj->SetArrayField(TEXT("errors"), ErrorsJson);
        TestObj->SetArrayField(TEXT("warnings"), WarningsJson);

        TestsArray.Add(MakeShared<FJsonValueObject>(TestObj));
    }

    const int32 NumToRun = FMath::Min(Session->MatchedTests.Num(), Session->MaxTests);

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("run_id"), Session->RunId);
    Data->SetStringField(TEXT("status"), Session->Status);
    Data->SetStringField(TEXT("filter"), Session->Filter);
    Data->SetNumberField(TEXT("total_matched"), Session->MatchedTests.Num());
    Data->SetNumberField(TEXT("total_to_run"), NumToRun);
    Data->SetNumberField(TEXT("completed_count"), Session->CompletedResults.Num());
    Data->SetNumberField(TEXT("passed_count"), PassedCount);
    Data->SetNumberField(TEXT("failed_count"), FailedCount);
    Data->SetNumberField(TEXT("aborted_count"), AbortedCount);
    Data->SetNumberField(TEXT("total_duration_seconds"), TotalDuration);
    Data->SetArrayField(TEXT("tests"), TestsArray);

    const FString Summary = FString::Printf(
        TEXT("Automation test run '%s': status '%s' (%d/%d completed, %d passed, %d failed%s)."),
        *Session->RunId,
        *Session->Status,
        Session->CompletedResults.Num(),
        NumToRun,
        PassedCount,
        FailedCount,
        AbortedCount > 0 ? *FString::Printf(TEXT(", %d aborted"), AbortedCount) : TEXT(""));

    return FNexusToolResult::Ok(Data, Summary);
}
