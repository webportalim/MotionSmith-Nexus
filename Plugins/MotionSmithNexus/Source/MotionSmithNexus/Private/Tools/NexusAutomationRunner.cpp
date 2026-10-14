#include "Tools/NexusAutomationRunner.h"
#include "HAL/PlatformTime.h"
#include "Misc/Guid.h"
#include "Misc/ScopeLock.h"

FNexusAutomationRunner& FNexusAutomationRunner::Get()
{
    static FNexusAutomationRunner Singleton;
    return Singleton;
}

FNexusAutomationRunner::FNexusAutomationRunner()
{
}

FNexusAutomationRunner::~FNexusAutomationRunner()
{
    if (TickerHandle.IsValid())
    {
        FTSTicker::RemoveTicker(TickerHandle);
        TickerHandle.Reset();
    }
}

bool FNexusAutomationRunner::HasActiveRun() const
{
    return CurrentSession.IsValid() && CurrentSession->Status == TEXT("running");
}

void FNexusAutomationRunner::AbortCurrentRun()
{
    check(IsInGameThread());
    FScopeLock Lock(&SessionLock);

    if (CurrentSession.IsValid() && CurrentSession->Status == TEXT("running"))
    {
        FAutomationTestFramework& Framework = FAutomationTestFramework::Get();
        if (CurrentSession->bTestInProgress)
        {
            if (!Framework.IsLatentCommandQueueEmpty())
            {
                Framework.DequeueAllCommands();
            }
            if (GIsAutomationTesting)
            {
                FAutomationTestExecutionInfo ExecInfo;
                Framework.StopTest(ExecInfo);
            }

            const int32 TestIdx = CurrentSession->CurrentTestIndex;
            if (CurrentSession->MatchedTests.IsValidIndex(TestIdx))
            {
                const FAutomationTestInfo& TestInfo = CurrentSession->MatchedTests[TestIdx];
                FNexusAutomationTestItemResult Item;
                Item.TestName = TestInfo.GetTestName();
                Item.FullPath = TestInfo.GetFullTestPath();
                Item.DisplayName = TestInfo.GetDisplayName();
                Item.bPassed = false;
                Item.bAborted = true;
                Item.DurationSeconds = FPlatformTime::Seconds() - CurrentSession->CurrentTestStartTime;
                Item.Errors.Add(TEXT("Execution aborted by new run or cancellation."));
                CurrentSession->CompletedResults.Add(Item);
            }
            CurrentSession->bTestInProgress = false;
        }

        CurrentSession->Status = TEXT("aborted");
        CurrentSession->EndTime = FPlatformTime::Seconds();
    }

    if (TickerHandle.IsValid())
    {
        FTSTicker::RemoveTicker(TickerHandle);
        TickerHandle.Reset();
    }
}

bool FNexusAutomationRunner::StartRun(const FString& Filter, int32 MaxTests, FString& OutRunId, int32& OutTotalMatched, FString& OutError)
{
    check(IsInGameThread());
    FScopeLock Lock(&SessionLock);

    // Abort any ongoing run cleanly
    if (HasActiveRun())
    {
        AbortCurrentRun();
    }

    FAutomationTestFramework& Framework = FAutomationTestFramework::Get();
    Framework.LoadTestModules();

    TArray<FAutomationTestInfo> AllTests;
    Framework.GetValidTestNames(AllTests);

    TArray<FAutomationTestInfo> MatchedTests;
    for (const FAutomationTestInfo& Test : AllTests)
    {
        if (Filter.IsEmpty())
        {
            if (!!(Test.GetTestFlags() & EAutomationTestFlags::SmokeFilter) || Test.GetFullTestPath().StartsWith(TEXT("System.")))
            {
                MatchedTests.Add(Test);
            }
        }
        else
        {
            if (Test.GetTestName().Contains(Filter, ESearchCase::IgnoreCase) ||
                Test.GetFullTestPath().Contains(Filter, ESearchCase::IgnoreCase) ||
                Test.GetDisplayName().Contains(Filter, ESearchCase::IgnoreCase))
            {
                MatchedTests.Add(Test);
            }
        }
    }

    if (!Filter.IsEmpty() && MatchedTests.Num() == 0)
    {
        OutError = FString::Printf(TEXT("No automation tests matched filter '%s'."), *Filter);
        return false;
    }

    if (Filter.IsEmpty() && MatchedTests.Num() == 0 && AllTests.Num() > 0)
    {
        const int32 FallbackNum = FMath::Min(AllTests.Num(), MaxTests);
        for (int32 i = 0; i < FallbackNum; ++i)
        {
            MatchedTests.Add(AllTests[i]);
        }
    }

    const FString RunId = FString::Printf(TEXT("auto_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short).ToLower());

    CurrentSession = MakeShared<FNexusAutomationRunSession>();
    CurrentSession->RunId = RunId;
    CurrentSession->Filter = Filter;
    CurrentSession->Status = TEXT("running");
    CurrentSession->MaxTests = FMath::Clamp(MaxTests, 1, 100);
    CurrentSession->CurrentTestIndex = 0;
    CurrentSession->MatchedTests = MatchedTests;
    CurrentSession->StartTime = FPlatformTime::Seconds();
    CurrentSession->bTestInProgress = false;

    History.Add(RunId, CurrentSession);
    LatestRunId = RunId;

    OutRunId = RunId;
    OutTotalMatched = MatchedTests.Num();

    TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateLambda([this](float DeltaTime) -> bool
        {
            return this->Tick(DeltaTime);
        }),
        0.0f
    );

    return true;
}

TSharedPtr<FNexusAutomationRunSession> FNexusAutomationRunner::GetSession(const FString& InRunId)
{
    FScopeLock Lock(&SessionLock);

    const FString LookupId = InRunId.IsEmpty() ? LatestRunId : InRunId;
    if (LookupId.IsEmpty())
    {
        return nullptr;
    }

    if (TSharedPtr<FNexusAutomationRunSession>* Found = History.Find(LookupId))
    {
        return *Found;
    }

    return nullptr;
}

bool FNexusAutomationRunner::Tick(float DeltaTime)
{
    check(IsInGameThread());
    FScopeLock Lock(&SessionLock);

    if (!CurrentSession.IsValid() || CurrentSession->Status != TEXT("running"))
    {
        return false;
    }

    FAutomationTestFramework& Framework = FAutomationTestFramework::Get();

    // 1. If not currently executing a test, start the next one
    if (!CurrentSession->bTestInProgress)
    {
        if (CurrentSession->CurrentTestIndex >= CurrentSession->MatchedTests.Num() ||
            CurrentSession->CurrentTestIndex >= CurrentSession->MaxTests)
        {
            CurrentSession->Status = TEXT("completed");
            CurrentSession->EndTime = FPlatformTime::Seconds();
            return false;
        }

        const FAutomationTestInfo& TestInfo = CurrentSession->MatchedTests[CurrentSession->CurrentTestIndex];
        const int32 RoleIndex = 0;
        Framework.StartTestByName(TestInfo.GetTestName(), RoleIndex, TestInfo.GetFullTestPath());

        CurrentSession->bTestInProgress = true;
        CurrentSession->CurrentTestStartTime = FPlatformTime::Seconds();
        return true;
    }

    // 2. A test is executing: check timeout and latent commands
    const double Elapsed = FPlatformTime::Seconds() - CurrentSession->CurrentTestStartTime;
    const bool bTimedOut = Elapsed > CurrentSession->TimeoutSecondsPerTest;

    if (!Framework.IsLatentCommandQueueEmpty())
    {
        if (bTimedOut)
        {
            Framework.DequeueAllCommands();

            int32 ExtraErrors = 1;
            int32 ExtraWarnings = 0;
            if (GIsAutomationTesting)
            {
                FAutomationTestExecutionInfo CurExecutionInfo;
                Framework.StopTest(CurExecutionInfo);
                ExtraErrors += CurExecutionInfo.GetErrorTotal();
                ExtraWarnings += CurExecutionInfo.GetWarningTotal();
            }

            const FAutomationTestInfo& TestInfo = CurrentSession->MatchedTests[CurrentSession->CurrentTestIndex];
            FNexusAutomationTestItemResult Item;
            Item.TestName = TestInfo.GetTestName();
            Item.FullPath = TestInfo.GetFullTestPath();
            Item.DisplayName = TestInfo.GetDisplayName();
            Item.bPassed = false;
            Item.bAborted = true;
            Item.DurationSeconds = Elapsed;
            Item.ErrorCount = ExtraErrors;
            Item.WarningCount = ExtraWarnings;
            Item.Errors.Add(TEXT("Test did not complete within timeout and was aborted."));

            CurrentSession->CompletedResults.Add(Item);
            CurrentSession->bTestInProgress = false;
            CurrentSession->CurrentTestIndex++;
            return true;
        }

        Framework.ExecuteLatentCommands();
        if (!Framework.IsLatentCommandQueueEmpty())
        {
            return true;
        }
    }

    // All latent commands completed (or there were none)
    const FAutomationTestInfo& TestInfo = CurrentSession->MatchedTests[CurrentSession->CurrentTestIndex];
    FNexusAutomationTestItemResult Item;
    Item.TestName = TestInfo.GetTestName();
    Item.FullPath = TestInfo.GetFullTestPath();
    Item.DisplayName = TestInfo.GetDisplayName();

    if (GIsAutomationTesting)
    {
        FAutomationTestExecutionInfo CurExecutionInfo;
        const bool bTestRan = Framework.StopTest(CurExecutionInfo);
        Item.bPassed = bTestRan && CurExecutionInfo.bSuccessful && CurExecutionInfo.GetErrorTotal() == 0;
        Item.bAborted = false;
        Item.DurationSeconds = CurExecutionInfo.Duration > 0.0 ? CurExecutionInfo.Duration : Elapsed;
        Item.ErrorCount = CurExecutionInfo.GetErrorTotal();
        Item.WarningCount = CurExecutionInfo.GetWarningTotal();

        for (const FAutomationExecutionEntry& Entry : CurExecutionInfo.GetEntries())
        {
            if (Entry.Event.Type == EAutomationEventType::Error && Item.Errors.Num() < 16)
            {
                Item.Errors.Add(Entry.Event.Message.Left(512));
            }
            else if (Entry.Event.Type == EAutomationEventType::Warning && Item.Warnings.Num() < 8)
            {
                Item.Warnings.Add(Entry.Event.Message.Left(512));
            }
        }
    }
    else
    {
        Item.bPassed = false;
        Item.bAborted = true;
        Item.DurationSeconds = Elapsed;
        Item.ErrorCount = 1;
        Item.Errors.Add(TEXT("Test failed to start in automation framework."));
    }

    CurrentSession->CompletedResults.Add(Item);
    CurrentSession->bTestInProgress = false;
    CurrentSession->CurrentTestIndex++;

    return true;
}
