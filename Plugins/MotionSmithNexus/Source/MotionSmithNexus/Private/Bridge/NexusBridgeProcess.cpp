#include "Bridge/NexusBridgeProcess.h"
#include "Bridge/NexusSettings.h"
#include "Interfaces/IPluginManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/SecureHash.h"
#include "HAL/PlatformMisc.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include <bcrypt.h>
#endif

namespace { TWeakPtr<FNexusBridgeProcess> NexusProcess; }
TSharedPtr<FNexusBridgeProcess> FNexusBridgeProcess::Get() { return NexusProcess.Pin(); }

FString FNexusBridgeProcess::GetEditorToken(bool bManual) const
{
    if (!bManual) return EditorToken;
    FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
    FPaths::NormalizeDirectoryName(Project);
    Project = Project.ToLower();
    const FTCHARToUTF8 Utf8(*Project);
    const FString Key = FMD5::HashBytes(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
    const FString Root = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
    if (Root.IsEmpty()) return FString();
    FString Credential;
    const FString Path = FPaths::Combine(Root, TEXT("MotionSmithNexus"), Key, TEXT("editor.token"));
    if (FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(Path), Project)) return FString();
    FFileHelper::LoadFileToString(Credential, *Path);
    return Credential.TrimStartAndEnd();
}

void FNexusBridgeProcess::Start()
{
    if (!bStopped) return;
    DeleteStaleConversations();
    NexusProcess = AsShared();
    bStopped = false;
    bFailed = false;
    Attempts = 0;
    NextCheck = 0;
    Bridge = MakeShared<FNexusBridgeClient>();
    Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FNexusBridgeProcess::Tick), 0.5f);
}

void FNexusBridgeProcess::DeleteStaleBridgeJson()
{
    const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MotionSmithNexus/bridge.json"));
    if (IFileManager::Get().FileExists(*Path))
    {
        IFileManager::Get().Delete(*Path, false, true);
    }
}

void FNexusBridgeProcess::DeleteStaleConversations()
{
    const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MotionSmithNexus"));
    const FString ConvoPath = FPaths::Combine(Dir, TEXT("conversations.json"));
    if (IFileManager::Get().FileExists(*ConvoPath))
    {
        IFileManager::Get().Delete(*ConvoPath, false, true);
    }
    const FString JobsPath = FPaths::Combine(Dir, TEXT("jobs.json"));
    if (IFileManager::Get().FileExists(*JobsPath))
    {
        IFileManager::Get().Delete(*JobsPath, false, true);
    }
    const FString PanelPath = FPaths::Combine(Dir, TEXT("panel.json"));
    FString PanelContent;
    TSharedPtr<FJsonObject> PanelJson;
    if (FFileHelper::LoadFileToString(PanelContent, *PanelPath) &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(PanelContent), PanelJson) && PanelJson.IsValid())
    {
        bool bDirty = false;
        if (PanelJson->HasField(TEXT("conversation_id"))) { PanelJson->RemoveField(TEXT("conversation_id")); bDirty = true; }
        if (PanelJson->HasField(TEXT("transcript"))) { PanelJson->RemoveField(TEXT("transcript")); bDirty = true; }
        if (PanelJson->HasField(TEXT("title"))) { PanelJson->RemoveField(TEXT("title")); bDirty = true; }
        if (PanelJson->HasField(TEXT("jobs"))) { PanelJson->RemoveField(TEXT("jobs")); bDirty = true; }
        if (bDirty)
        {
            FString OutStr;
            TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutStr);
            FJsonSerializer::Serialize(PanelJson.ToSharedRef(), Writer);
            FFileHelper::SaveStringToFile(OutStr, *PanelPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        }
    }
}

void FNexusBridgeProcess::LoadStderrLog(FString& OutError)
{
    const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MotionSmithNexus/bridge.stderr.log"));
    FString Content;
    if (FFileHelper::LoadFileToString(Content, *Path))
    {
        Content.TrimStartAndEndInline();
        TArray<FString> Lines;
        Content.ParseIntoArrayLines(Lines);
        for (int32 i = Lines.Num() - 1; i >= 0; --i)
        {
            FString Line = Lines[i].TrimStartAndEnd();
            if (!Line.IsEmpty())
            {
                OutError = Line.Left(120);
                return;
            }
        }
    }
    OutError.Empty();
}

void FNexusBridgeProcess::CloseChild()
{
    if (!Child.IsValid()) return;
    if (FPlatformProcess::IsProcRunning(Child))
    {
        FPlatformProcess::TerminateProc(Child, true);
    }
    FPlatformProcess::CloseProc(Child);
    Child.Reset();
}

void FNexusBridgeProcess::Stop()
{
    bStopped = true;
    FTSTicker::RemoveTicker(Ticker);
    if (Bridge && Bridge->IsConfigured())
    {
        Bridge->Post(TEXT("/v1/shutdown"), MakeShared<FJsonObject>(), FNexusResponse());
    }
    if (Bridge) Bridge->Shutdown();
    CloseChild();
    DeleteStaleBridgeJson();
    DeleteStaleConversations();
    NexusProcess.Reset();
}

void FNexusBridgeProcess::Restart()
{
    if (Bridge && Bridge->IsConfigured())
    {
        Bridge->Post(TEXT("/v1/shutdown"), MakeShared<FJsonObject>(), FNexusResponse());
    }
    if (Bridge) Bridge->Shutdown();
    Bridge = MakeShared<FNexusBridgeClient>();
    bBusy = false;
    CloseChild();
    DeleteStaleBridgeJson();
    DeleteStaleConversations();
    bFailed = false;
    bReplacing = false;
    Attempts = 0;
    NextCheck = 0;
    Status = TEXT("Bridge yeniden başlatılıyor...");
}

void FNexusBridgeProcess::SetEnabled(bool bEnabled)
{
    if (bSwitching) return;
    if (bEnabled)
    {
        bUserPaused = false;
        bManualStart = true;
        bFailed = false;
        Attempts = 0;
        NextCheck = 0;
        Status = TEXT("Bridge starting...");
        return;
    }
    bUserPaused = true;
    Status = TEXT("BRIDGE OFF");
    bBusy = false;
    if (Bridge && Bridge->IsConfigured())
    {
        Bridge->Shutdown();
        bSwitching = true;
        Bridge->Post(TEXT("/v1/shutdown"), MakeShared<FJsonObject>(), FNexusResponse::CreateSPLambda(this,
            [this](bool, const TSharedPtr<FJsonObject>&, const FString&)
            {
                CloseChild();
                Bridge->Reset();
                DeleteStaleBridgeJson();
                bSwitching = false;
            }));
    }
    else
    {
        CloseChild();
        if (Bridge) Bridge->Reset();
        DeleteStaleBridgeJson();
    }
}

void FNexusBridgeProcess::Launch()
{
    if (!bManualStart && !GetDefault<UNexusSettings>()->bAutoStartBridge)
    {
        Status = TEXT("Bridge otomatik başlatma kapalı (Project Settings > Plugins > MotionSmith Nexus).");
        NextCheck = FPlatformTime::Seconds() + 3;
        return;
    }
    if (++Attempts > 5)
    {
        bFailed = true;
        FString Err;
        LoadStderrLog(Err);
        Status = Err.IsEmpty()
            ? TEXT("Bridge başlatılamadı (5 deneme). Python ayarını kontrol edip Yeniden başlat'a basın.")
            : FString::Printf(TEXT("Bridge başlatılamadı: %s. Python ayarını kontrol edin."), *Err);
        return;
    }
    const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("MotionSmithNexus"));
    if (!Plugin)
    {
        bFailed = true;
        Status = TEXT("MotionSmith Nexus plugin klasörü bulunamadı.");
        return;
    }
    FString Python = GetDefault<UNexusSettings>()->PythonPath.FilePath;
    if (Python.IsEmpty())
    {
        Python = FPaths::Combine(FPaths::EngineDir(), TEXT("Binaries/ThirdParty/Python3/Win64/python.exe"));
    }
    Python = FPaths::ConvertRelativePathToFull(Python);
    const FString Script = FPaths::ConvertRelativePathToFull(FPaths::Combine(Plugin->GetBaseDir(), TEXT("Bridge/server.py")));
    const FString State = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MotionSmithNexus")));
    if (!FPaths::FileExists(Python) || !FPaths::FileExists(Script))
    {
        bFailed = true;
        Status = TEXT("Bridge Python veya server.py bulunamadı. Project Settings > Plugins > MotionSmith Nexus ayarını kontrol edin.");
        return;
    }
    IFileManager::Get().MakeDirectory(*State, true);
    DeleteStaleBridgeJson();

    const FString Args = FString::Printf(TEXT("-u \"%s\" --state-dir \"%s\""), *Script, *State);
    const FString WorkingDirectory = FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir());
    uint8 RandomBytes[32];
#if PLATFORM_WINDOWS
    if (BCryptGenRandom(nullptr, RandomBytes, sizeof(RandomBytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
#else
    if (true)
#endif
    {
        bFailed = true;
        Status = TEXT("Secure Editor credential generation failed.");
        return;
    }
    EditorToken = BytesToHex(RandomBytes, sizeof(RandomBytes));
    const FString PreviousToken = FPlatformMisc::GetEnvironmentVariable(TEXT("NEXUS_EDITOR_TOKEN"));
    FPlatformMisc::SetEnvironmentVar(TEXT("NEXUS_EDITOR_TOKEN"), *EditorToken);
    Child = FPlatformProcess::CreateProc(*Python, *Args, false, true, true, nullptr, 0, *WorkingDirectory, nullptr);
    FPlatformMisc::SetEnvironmentVar(TEXT("NEXUS_EDITOR_TOKEN"), *PreviousToken);
    if (!Child.IsValid())
    {
        FString Err;
        LoadStderrLog(Err);
        Status = Err.IsEmpty()
            ? TEXT("Bridge süreci oluşturulamadı (CreateProc başarısız).")
            : FString::Printf(TEXT("Bridge başlatılamadı: %s"), *Err);
        NextCheck = FPlatformTime::Seconds() + 2;
        return;
    }
    LaunchTime = FPlatformTime::Seconds();
    NextCheck = LaunchTime + 1;
    Status = TEXT("Bridge starting...");
}

bool FNexusBridgeProcess::Tick(float)
{
    if (bStopped) return false;
    if (bUserPaused) return true;
    if (bBusy || bFailed || FPlatformTime::Seconds() < NextCheck) return true;

    if (Child.IsValid() && !FPlatformProcess::IsProcRunning(Child))
    {
        CloseChild();
        DeleteStaleBridgeJson();
        FString Err;
        LoadStderrLog(Err);
        if ((bManualStart || GetDefault<UNexusSettings>()->bAutoStartBridge) && Attempts < 5)
        {
            Status = Err.IsEmpty()
                ? TEXT("Bridge beklenmedik şekilde durdu, yeniden başlatılıyor...")
                : FString::Printf(TEXT("Bridge durdu (%s), yeniden başlatılıyor..."), *Err);
            NextCheck = FPlatformTime::Seconds() + 1;
            Launch();
            return true;
        }
        else
        {
            bFailed = true;
            Status = Err.IsEmpty()
                ? TEXT("Bridge süreci durdu. Yeniden başlat'a basın; Python ayarını kontrol edin.")
                : FString::Printf(TEXT("Bridge süreci durdu: %s. Yeniden başlat'a basın."), *Err);
            return true;
        }
    }

    FString Error;
    if (!Bridge->LoadEndpoint(Error))
    {
        if (Child.IsValid() && FPlatformTime::Seconds() - LaunchTime < 20)
        {
            NextCheck = FPlatformTime::Seconds() + 0.5;
            return true;
        }
        CloseChild();
        DeleteStaleBridgeJson();
        if (bManualStart || GetDefault<UNexusSettings>()->bAutoStartBridge)
        {
            Launch();
        }
        else
        {
            Status = TEXT("Bridge bulunamadı; otomatik başlatma kapalı.");
            NextCheck = FPlatformTime::Seconds() + 3;
        }
        return true;
    }

    bBusy = true;
    Bridge->Get(TEXT("/v1/health"), FNexusResponse::CreateSPLambda(this,
        [this](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString&)
        {
            bBusy = false;
            if (bStopped || bUserPaused) return;
            double Started = 0, Protocol = 0;
            FString Name;
            if (Data)
            {
                Data->TryGetNumberField(TEXT("start_time"), Started);
                Data->TryGetNumberField(TEXT("protocol_version"), Protocol);
                Data->TryGetStringField(TEXT("name"), Name);
            }
            if (!bOk || Protocol != 1 || Name != TEXT("MotionSmith Nexus"))
            {
                if (Child.IsValid() && FPlatformTime::Seconds() - LaunchTime < 20)
                {
                    NextCheck = FPlatformTime::Seconds() + 0.5;
                    return;
                }
                CloseChild();
                DeleteStaleBridgeJson();
                Bridge->Reset();
                if (bManualStart || GetDefault<UNexusSettings>()->bAutoStartBridge)
                {
                    Launch();
                }
                else
                {
                    Status = TEXT("Bridge yanıt vermiyor; otomatik başlatma kapalı.");
                    NextCheck = FPlatformTime::Seconds() + 3;
                }
                return;
            }
            Attempts = 0;
            bFailed = false;

            bool bStale = Started <= 0;
            if (const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("MotionSmithNexus")))
            {
                const FString Dir = FPaths::Combine(Plugin->GetBaseDir(), TEXT("Bridge"));
                TArray<FString> Files;
                IFileManager::Get().FindFiles(Files, *FPaths::Combine(Dir, TEXT("*.py")), true, false);
                for (const FString& File : Files)
                {
                    if ((IFileManager::Get().GetTimeStamp(*FPaths::Combine(Dir, File)) - FDateTime(1970, 1, 1)).GetTotalSeconds() > Started)
                    {
                        bStale = true;
                    }
                }
            }
            if (bStale && !bReplacing)
            {
                if (!bManualStart && !GetDefault<UNexusSettings>()->bAutoStartBridge)
                {
                    Status = TEXT("Bridge kodu güncel değil; otomatik başlatma kapalı. Manuel bridge'i yeniden başlatın.");
                    NextCheck = FPlatformTime::Seconds() + 3;
                    return;
                }
                bReplacing = true;
                bBusy = true;
                Bridge->Post(TEXT("/v1/shutdown"), MakeShared<FJsonObject>(), FNexusResponse::CreateSPLambda(this,
                    [this](bool bStoppedOld, const TSharedPtr<FJsonObject>&, const FString&)
                    {
                        bBusy = false;
                        CloseChild();
                        DeleteStaleBridgeJson();
                        Bridge->Reset();
                        NextCheck = FPlatformTime::Seconds() + 1;
                    }));
                return;
            }
            bReplacing = false;
            Status = TEXT("BRIDGE ONLINE");
            NextCheck = FPlatformTime::Seconds() + 3;
        }));
    return true;
}
