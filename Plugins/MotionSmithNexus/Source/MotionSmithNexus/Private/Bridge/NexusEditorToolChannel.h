#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Bridge/NexusBridgeClient.h"

/** Editor-lifetime polling channel; independent of whether the Nexus panel is open. */
class FNexusEditorToolChannel : public TSharedFromThis<FNexusEditorToolChannel>
{
public:
    void Start();
    void Stop();
    ~FNexusEditorToolChannel();

private:
    bool Tick(float DeltaTime);
    void RegisterCatalog();
    void PollCall();
    void SendResult();
    TSharedPtr<FNexusBridgeClient> Bridge;
    TSharedPtr<FJsonObject> PendingReply;
    FTSTicker::FDelegateHandle Ticker;
    FString EditorId, Pairing;
    double CatalogTime = 0, RetryTime = 0;
    bool bBusy = false, bRegistered = false, bStopped = true;
};
