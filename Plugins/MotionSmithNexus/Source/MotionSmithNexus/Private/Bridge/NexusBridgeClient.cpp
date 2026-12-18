#include "Bridge/NexusBridgeClient.h"
#include "Bridge/NexusBridgeProcess.h"
#include "Bridge/NexusSettings.h"
#include "HTTPModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Internationalization/Regex.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include <bcrypt.h>
#endif

namespace
{
    bool VerifyPairing(const FString& Key, const FString& Message, const FString& Signature)
    {
#if PLATFORM_WINDOWS
        if (Signature.Len() != 64) return false;
        BCRYPT_ALG_HANDLE Algorithm = nullptr;
        BCRYPT_HASH_HANDLE Hash = nullptr;
        uint8 Digest[32];
        const FTCHARToUTF8 KeyBytes(*Key), MessageBytes(*Message);
        const bool bOk = BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) >= 0 &&
            BCryptCreateHash(Algorithm, &Hash, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<ANSICHAR*>(KeyBytes.Get())), KeyBytes.Length(), 0) >= 0 &&
            BCryptHashData(Hash, reinterpret_cast<PUCHAR>(const_cast<ANSICHAR*>(MessageBytes.Get())), MessageBytes.Length(), 0) >= 0 &&
            BCryptFinishHash(Hash, Digest, sizeof(Digest), 0) >= 0;
        if (Hash) BCryptDestroyHash(Hash);
        if (Algorithm) BCryptCloseAlgorithmProvider(Algorithm, 0);
        if (!bOk) return false;
        const FString Expected = BytesToHex(Digest, sizeof(Digest)).ToLower();
        uint32 Difference = 0;
        for (int32 Index = 0; Index < Expected.Len(); ++Index) Difference |= Expected[Index] ^ Signature[Index];
        return Difference == 0;
#else
        return false;
#endif
    }
}

bool FNexusBridgeClient::LoadEndpoint(FString& Error)
{
    Url.Empty();
    Token.Empty();
    EditorToken.Empty();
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
    double Protocol = 0, AuthVersion = 0;
    Data->TryGetNumberField(TEXT("protocol_version"), Protocol);
    Data->TryGetNumberField(TEXT("auth_version"), AuthVersion);
    Data->TryGetStringField(TEXT("url"), Candidate);
    Data->TryGetStringField(TEXT("token"), Credential);
    FRegexMatcher Match(FRegexPattern(TEXT("^http://127\\.0\\.0\\.1:([0-9]{1,5})$")), Candidate);
    FRegexMatcher TokenMatch(FRegexPattern(TEXT("^[A-Za-z0-9_-]{32,128}$")), Credential);
    if (Protocol != 1 || AuthVersion != 2 || !Match.FindNext() || !TokenMatch.FindNext())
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
    FString EditorAuth;
    Data->TryGetStringField(TEXT("editor_auth"), EditorAuth);
    Data->TryGetStringField(TEXT("relay_token"), RelayToken);
    if (const auto Process = FNexusBridgeProcess::Get())
        EditorToken = Process->GetEditorToken(EditorAuth == TEXT("local-user"));
    FRegexMatcher EditorTokenMatch(FRegexPattern(TEXT("^[A-Za-z0-9_-]{32,128}$")), EditorToken);
    FString Signature;
    Data->TryGetStringField(TEXT("editor_signature"), Signature);
    if (!EditorTokenMatch.FindNext() || (EditorAuth != TEXT("memory") && EditorAuth != TEXT("local-user")) ||
        !VerifyPairing(EditorToken, FString::Printf(TEXT("1|2|%s|%s|%s"), *EditorAuth, *Url, *Token), Signature))
    {
        Url.Empty(); Token.Empty(); EditorToken.Empty();
        Error = TEXT("Unverified Editor pairing. Restart the bridge from this Editor.");
        return false;
    }
    return true;
}

FString FNexusBridgeClient::GetPairingJson() const
{
    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("url"), Url);
    Data->SetStringField(TEXT("token"), RelayToken);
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
    const bool bEditorOnly = Verb == TEXT("POST") && (Route == TEXT("/v1/shutdown") ||
        Route == TEXT("/v1/editor/catalog") || Route == TEXT("/v1/editor/poll") || Route == TEXT("/v1/editor/reply") ||
        (Route.StartsWith(TEXT("/v1/editor/calls/")) && (Route.EndsWith(TEXT("/approve")) || Route.EndsWith(TEXT("/reject")))) ||
        (Route.StartsWith(TEXT("/v1/recovery/")) && (Route.EndsWith(TEXT("/rerun")) || Route.EndsWith(TEXT("/dismiss")))) ||
        (Route.StartsWith(TEXT("/v1/tasks/")) && Route.EndsWith(TEXT("/undo"))));
    if (bEditorOnly && EditorToken.IsEmpty())
    {
        Callback.ExecuteIfBound(false, nullptr, TEXT("Editor authorization unavailable. Restart the bridge from this Editor."));
        return;
    }
    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Http = FHttpModule::Get().CreateRequest();
    Http->SetURL(Url + Route);
    Http->SetVerb(Verb);
    Http->SetDelegateThreadPolicy(EHttpRequestDelegateThreadPolicy::CompleteOnGameThread);
    Http->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + EditorToken);
    Http->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    float Timeout = 15.0f;
    if (const auto Settings = GetDefault<UNexusSettings>())
    {
        Timeout = FMath::Clamp(Settings->HttpRequestTimeout, 3.0f, 120.0f);
    }
    Http->SetTimeout(Timeout);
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

bool FNexusBridgeClient::EndSession(bool bStopBridge, const FString& RunId)
{
    if (!IsConfigured() || EditorToken.IsEmpty()) return false;
    Shutdown();
    // No plugin callbacks or client-owned request: module unload cannot cancel the end ACK.
    const auto Http = FHttpModule::Get().CreateRequest();
    Http->SetURL(Url + TEXT("/v1/editor/session/end"));
    Http->SetVerb(TEXT("POST"));
    Http->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + EditorToken);
    Http->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("editor_id"), RunId);
    Body->SetBoolField(TEXT("stop_bridge"), bStopBridge);
    FString Payload;
    FJsonSerializer::Serialize(Body, TJsonWriterFactory<>::Create(&Payload));
    Http->SetContentAsString(Payload);
    Http->SetTimeout(5.0f);
    return Http->ProcessRequest();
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
