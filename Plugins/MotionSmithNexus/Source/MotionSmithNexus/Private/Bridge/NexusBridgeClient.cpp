#include "Bridge/NexusBridgeClient.h"
#include "HTTPModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Internationalization/Regex.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

bool FNexusBridgeClient::LoadEndpoint(FString& Error)
{
    Url.Empty();
    Token.Empty();
    FString Source;
    const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MotionSmithNexus/bridge.json"));
    TSharedPtr<FJsonObject> Data;
    if (!FFileHelper::LoadFileToString(Source, *Path) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Source), Data) || !Data.IsValid())
    {
        Error = TEXT("Start the Nexus bridge for this project, then refresh.");
        return false;
    }
    FString Candidate, Credential;
    double Protocol = 0;
    Data->TryGetNumberField(TEXT("protocol_version"), Protocol);
    Data->TryGetStringField(TEXT("url"), Candidate);
    Data->TryGetStringField(TEXT("token"), Credential);
    FRegexMatcher Match(FRegexPattern(TEXT("^http://127\\.0\\.0\\.1:([0-9]{1,5})$")), Candidate);
    FRegexMatcher TokenMatch(FRegexPattern(TEXT("^[A-Za-z0-9_-]{32,128}$")), Credential);
    if (Protocol != 1 || !Match.FindNext() || !TokenMatch.FindNext())
    {
        Error = TEXT("Invalid or incompatible local pairing file.");
        return false;
    }
    const int32 Port = FCString::Atoi(*Match.GetCaptureGroup(1));
    if (Port < 1 || Port > 65535)
    {
        Error = TEXT("Invalid local bridge port.");
        return false;
    }
    Url = MoveTemp(Candidate);
    Token = MoveTemp(Credential);
    return true;
}

FString FNexusBridgeClient::GetPairingJson() const
{
    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("url"), Url);
    Data->SetStringField(TEXT("token"), Token);
    FString Result;
    FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Result));
    return Result;
}

void FNexusBridgeClient::Get(const FString& Route, FNexusResponse Callback)
{
    Request(TEXT("GET"), Route, FString(), MoveTemp(Callback));
}

void FNexusBridgeClient::Post(const FString& Route, const TSharedRef<FJsonObject>& Body, FNexusResponse Callback)
{
    FString Payload;
    FJsonSerializer::Serialize(Body, TJsonWriterFactory<>::Create(&Payload));
    Request(TEXT("POST"), Route, Payload, MoveTemp(Callback));
}

void FNexusBridgeClient::Request(const FString& Verb, const FString& Route, const FString& Body, FNexusResponse Callback)
{
    if (!IsConfigured())
    {
        Callback.ExecuteIfBound(false, nullptr, TEXT("Bridge is not connected."));
        return;
    }
    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
    Http->SetURL(Url + Route);
    Http->SetVerb(Verb);
    Http->SetDelegateThreadPolicy(EHttpRequestDelegateThreadPolicy::CompleteOnGameThread);
    Http->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
    Http->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    Http->SetTimeout(15.0f);
    if (!Body.IsEmpty()) Http->SetContentAsString(Body);
    Requests.Add(Http);
    TWeakPtr<FNexusBridgeClient> WeakSelf = AsShared();
    Http->OnProcessRequestComplete().BindLambda(
        [WeakSelf, Callback](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnected)
        {
            const TSharedPtr<FNexusBridgeClient> Self = WeakSelf.Pin();
            if (!Self) return;
            Self->Requests.Remove(Request);
            TSharedPtr<FJsonObject> Data;
            const bool bParsed = Response.IsValid() &&
                FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Data) && Data.IsValid();
            const bool bSuccess = bConnected && bParsed && Response->GetResponseCode() >= 200 && Response->GetResponseCode() < 300;
            FString Error;
            if (!bSuccess)
            {
                if (!bParsed || !Data->TryGetStringField(TEXT("error"), Error))
                    Error = TEXT("Local bridge unavailable. Restart it and refresh.");
            }
            Callback.ExecuteIfBound(bSuccess, Data, Error);
        });
    if (!Http->ProcessRequest())
    {
        Http->OnProcessRequestComplete().Unbind();
        Requests.Remove(Http);
        Callback.ExecuteIfBound(false, nullptr, TEXT("Could not contact the local bridge."));
    }
}

void FNexusBridgeClient::Shutdown()
{
    for (const auto& Request : Requests)
    {
        Request->OnProcessRequestComplete().Unbind();
        Request->CancelRequest();
    }
    Requests.Empty();
}
