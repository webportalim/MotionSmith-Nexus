#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Interfaces/IHttpRequest.h"

DECLARE_DELEGATE_ThreeParams(FNexusResponse, bool, const TSharedPtr<FJsonObject>&, const FString&);

/** Versioned local transport; providers and their auth remain outside the Editor UI. */
class FNexusBridgeClient : public TSharedFromThis<FNexusBridgeClient>
{
public:
    bool LoadEndpoint(FString& Error);
    void Get(const FString& Route, FNexusResponse Callback);
    void Post(const FString& Route, const TSharedRef<FJsonObject>& Body, FNexusResponse Callback);
    bool EndSession(bool bStopBridge, const FString& RunId);
    void Shutdown();
    void Reset() { Url.Empty(); Token.Empty(); EditorToken.Empty(); RelayToken.Empty(); Shutdown(); }
    bool IsConfigured() const { return !Url.IsEmpty() && !Token.IsEmpty(); }
    FString GetPairingJson() const;

private:
    void Request(const FString& Verb, const FString& Route, const FString& Body, FNexusResponse Callback);
    FString Url;
    FString Token;
    FString EditorToken;
    FString RelayToken;
    TArray<TSharedPtr<IHttpRequest, ESPMode::ThreadSafe>> Requests;
};
