#include "Tools/NexusToolRunAutomationTests.h"
#include "Tools/NexusAutomationRunner.h"
#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolRunAutomationTests::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> FilterProp = MakeShared<FJsonObject>();
    FilterProp->SetStringField(TEXT("type"), TEXT("string"));
    FilterProp->SetStringField(TEXT("description"), TEXT("Optional substring filter to match test name, path, or display name (e.g. 'System', 'Smoke', 'Project')."));
    Properties->SetObjectField(TEXT("filter"), FilterProp);

    TSharedPtr<FJsonObject> MaxProp = MakeShared<FJsonObject>();
    MaxProp->SetStringField(TEXT("type"), TEXT("integer"));
    MaxProp->SetStringField(TEXT("description"), TEXT("Maximum number of matching tests to execute (default: 20, max: 100)."));
    Properties->SetObjectField(TEXT("max_tests"), MaxProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    Schema->SetArrayField(TEXT("required"), TArray<TSharedPtr<FJsonValue>>());

    return Schema;
}

FNexusToolResult FNexusToolRunAutomationTests::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString Filter;
    if (Arguments.IsValid())
    {
        Arguments->TryGetStringField(TEXT("filter"), Filter);
    }
    Filter = Filter.TrimStartAndEnd();

    int32 MaxTests = 20;
    if (Arguments.IsValid() && Arguments->HasField(TEXT("max_tests")))
    {
        MaxTests = FMath::Clamp(Arguments->GetIntegerField(TEXT("max_tests")), 1, 100);
    }

    FString RunId;
    int32 TotalMatched = 0;
    FString ErrorMsg;

    const bool bStarted = FNexusAutomationRunner::Get().StartRun(Filter, MaxTests, RunId, TotalMatched, ErrorMsg);
    if (!bStarted)
    {
        return FNexusToolResult::Fail(ErrorMsg.IsEmpty() ? TEXT("Failed to start automation test run.") : ErrorMsg);
    }

    const int32 NumToRun = FMath::Min(TotalMatched, MaxTests);

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("run_id"), RunId);
    Data->SetStringField(TEXT("status"), TEXT("running"));
    Data->SetStringField(TEXT("filter"), Filter);
    Data->SetNumberField(TEXT("total_matched"), TotalMatched);
    Data->SetNumberField(TEXT("total_to_run"), NumToRun);

    const FString Summary = FString::Printf(TEXT("Started automation test run '%s' with %d test(s)%s."),
        *RunId, NumToRun,
        Filter.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" matching filter '%s'"), *Filter));

    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolRunAutomationTests::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString Filter;
    if (Arguments.IsValid())
    {
        Arguments->TryGetStringField(TEXT("filter"), Filter);
    }
    Filter = Filter.TrimStartAndEnd();

    int32 MaxTests = 20;
    if (Arguments.IsValid() && Arguments->HasField(TEXT("max_tests")))
    {
        MaxTests = FMath::Clamp(Arguments->GetIntegerField(TEXT("max_tests")), 1, 100);
    }

    FAutomationTestFramework& Framework = FAutomationTestFramework::Get();
    Framework.LoadTestModules();

    TArray<FAutomationTestInfo> AllTests;
    Framework.GetValidTestNames(AllTests);

    int32 MatchedCount = 0;
    for (const FAutomationTestInfo& Test : AllTests)
    {
        if (Filter.IsEmpty())
        {
            if (!!(Test.GetTestFlags() & EAutomationTestFlags::SmokeFilter) || Test.GetFullTestPath().StartsWith(TEXT("System.")))
            {
                MatchedCount++;
            }
        }
        else
        {
            if (Test.GetTestName().Contains(Filter, ESearchCase::IgnoreCase) ||
                Test.GetFullTestPath().Contains(Filter, ESearchCase::IgnoreCase) ||
                Test.GetDisplayName().Contains(Filter, ESearchCase::IgnoreCase))
            {
                MatchedCount++;
            }
        }
    }

    if (!Filter.IsEmpty() && MatchedCount == 0)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("No automation tests matched filter '%s'."), *Filter));
    }

    const int32 NumToRun = FMath::Min(MatchedCount > 0 ? MatchedCount : AllTests.Num(), MaxTests);

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), TEXT("AutomationRunner"));
    Change->SetStringField(TEXT("field"), TEXT("active_run"));
    Change->SetStringField(TEXT("before"), TEXT("Idle"));
    Change->SetStringField(TEXT("after"), FString::Printf(TEXT("Run %d test(s)%s"),
        NumToRun,
        Filter.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" matching '%s'"), *Filter)));
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would start automation test run with %d test(s)%s."),
        NumToRun,
        Filter.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" matching filter '%s'"), *Filter));

    return FNexusToolResult::Ok(RootData, Summary);
}
