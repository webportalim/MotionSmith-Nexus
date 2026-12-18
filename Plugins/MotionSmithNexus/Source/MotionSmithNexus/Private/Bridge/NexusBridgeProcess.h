#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformProcess.h"
#include "Bridge/NexusBridgeClient.h"

/** Owns only the child it launched. A reused bridge survives Editor shutdown. */
class FNexusBridgeProcess : public TSharedFromThis<FNexusBridgeProcess>
{
public:
    static TSharedPtr<FNexusBridgeProcess> Get();
    void Start();
    void Stop();
    void Restart();
    void SetEnabled(bool bEnabled);
    bool IsEnabled() const { return !bUserPaused; }
    bool IsSwitching() const { return bSwitching; }
    FString GetStatus() const { return Status; }
    bool IsOnline() const { return Status == TEXT("BRIDGE ONLINE"); }
    FString GetEditorToken(bool bManual) const;
    FString GetEditorRunId() const { return EditorRunId; }
private:
    bool Tick(float);
    void Launch();
    void CloseChild();
    void DeleteStaleBridgeJson();
    void LoadStderrLog(FString& OutError);
    TSharedPtr<FNexusBridgeClient> Bridge;
    FProcHandle Child;
    FTSTicker::FDelegateHandle Ticker;
    FString Status = TEXT("Bridge starting...");
    FString EditorToken;
    FString EditorRunId;
    bool bSessionStarted = false;
    double NextCheck = 0, LaunchTime = 0;
    int32 Attempts = 0;
    bool bBusy = false, bStopped = true, bFailed = false, bReplacing = false;
    bool bUserPaused = false, bManualStart = false;
    bool bSwitching = false;
};
