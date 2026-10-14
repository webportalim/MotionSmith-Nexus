#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Misc/AutomationTest.h"
#include "Misc/AutomationEvent.h"
#include "Dom/JsonObject.h"

struct FNexusAutomationTestItemResult
{
    FString TestName;
    FString FullPath;
    FString DisplayName;
    bool bPassed = false;
    bool bAborted = false;
    double DurationSeconds = 0.0;
    int32 ErrorCount = 0;
    int32 WarningCount = 0;
    TArray<FString> Errors;
    TArray<FString> Warnings;
};

struct FNexusAutomationRunSession
{
    FString RunId;
    FString Filter;
    FString Status; // "running", "completed", "aborted"
    int32 MaxTests = 20;
    int32 CurrentTestIndex = 0;
    TArray<FAutomationTestInfo> MatchedTests;
    TArray<FNexusAutomationTestItemResult> CompletedResults;
    double StartTime = 0.0;
    double EndTime = 0.0;

    // Per-test tracking
    bool bTestInProgress = false;
    double CurrentTestStartTime = 0.0;
    double TimeoutSecondsPerTest = 30.0;
};

class FNexusAutomationRunner
{
public:
    static FNexusAutomationRunner& Get();

    bool StartRun(const FString& Filter, int32 MaxTests, FString& OutRunId, int32& OutTotalMatched, FString& OutError);
    TSharedPtr<FNexusAutomationRunSession> GetSession(const FString& InRunId = FString());

    bool HasActiveRun() const;
    void AbortCurrentRun();

private:
    FNexusAutomationRunner();
    ~FNexusAutomationRunner();

    bool Tick(float DeltaTime);

    FTSTicker::FDelegateHandle TickerHandle;
    TSharedPtr<FNexusAutomationRunSession> CurrentSession;
    TMap<FString, TSharedPtr<FNexusAutomationRunSession>> History;
    FString LatestRunId;
    FCriticalSection SessionLock;
};
