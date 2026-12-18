#include "Bridge/NexusEditorToolChannel.h"
#include "Tools/NexusEditorToolExecutor.h"
#include "Serialization/JsonSerializer.h"
#include "Bridge/NexusSettings.h"
#include "Bridge/NexusBridgeProcess.h"

FNexusEditorToolChannel::~FNexusEditorToolChannel() { Stop(); }

void FNexusEditorToolChannel::Start()
{
    check(IsInGameThread());
    if (!bStopped) return;
    bStopped = false;
    Bridge = MakeShared<FNexusBridgeClient>();
    const auto Process = FNexusBridgeProcess::Get();
    EditorId = Process ? Process->GetEditorRunId() : FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
    Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &FNexusEditorToolChannel::Tick), 0.5f);
}

void FNexusEditorToolChannel::Stop()
{
    if (bStopped) return;
    bStopped = true;
    FTSTicker::RemoveTicker(Ticker);
    if (Bridge) Bridge->Shutdown();
    PendingReply.Reset();
}

bool FNexusEditorToolChannel::Tick(float)
{
    check(IsInGameThread());
    if (bStopped) return false;
    if (bBusy || FPlatformTime::Seconds() < RetryTime) return true;
    if (const auto Process = FNexusBridgeProcess::Get())
    {
        if (!Process->IsOnline())
        {
            bRegistered = false;
            RetryTime = FPlatformTime::Seconds() + 0.5;
            return true;
        }
    }
    FString Error;
    if (!Bridge->LoadEndpoint(Error)) { bRegistered = false; RetryTime = FPlatformTime::Seconds() + 2; return true; }
    const FString CurrentPairing = Bridge->GetPairingJson();
    if (CurrentPairing != Pairing)
    {
        Pairing = CurrentPairing;
        bRegistered = false;
        PendingReply.Reset(); // Results from an old bridge instance must never attach to new calls.
    }
    if (!bRegistered || FPlatformTime::Seconds() - CatalogTime >= 10) RegisterCatalog();
    else if (PendingReply) SendResult();
    else PollCall();
    return true;
}

void FNexusEditorToolChannel::RegisterCatalog()
{
    auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("editor_id"), EditorId);
    const auto Catalog = FNexusEditorToolExecutor::Get().GetCatalogJson();
    const TArray<TSharedPtr<FJsonValue>>* Tools;
    if (Catalog->TryGetArrayField(TEXT("tools"), Tools))
        for (const auto& Value : *Tools)
        {
            const auto Descriptor = Value->AsObject();
            FString Name;
            if (!Descriptor || !Descriptor->TryGetStringField(TEXT("name"), Name)) continue;
            const auto Tool = FNexusEditorToolExecutor::Get().FindTool(Name);
            if (!Tool) continue;
            TArray<TSharedPtr<FJsonValue>> Targets;
            for (const FString& Target : Tool->GetWritePathArguments()) Targets.Add(MakeShared<FJsonValueString>(Target));
            Descriptor->SetArrayField(TEXT("write_path_arguments"), Targets);
        }
    Body->SetObjectField(TEXT("catalog"), Catalog);
    TArray<TSharedPtr<FJsonValue>> Paths;
    for (const FString& Path : GetDefault<UNexusSettings>()->AllowedContentPaths) Paths.Add(MakeShared<FJsonValueString>(Path));
    Body->SetArrayField(TEXT("allowed_paths"), Paths);
    bBusy = true;
    Bridge->Post(TEXT("/v1/editor/catalog"), Body, FNexusResponse::CreateSPLambda(this,
        [this](bool bOk, const TSharedPtr<FJsonObject>&, const FString&)
        {
            bBusy = false;
            bRegistered = bOk;
            if (bOk) CatalogTime = FPlatformTime::Seconds();
            else RetryTime = FPlatformTime::Seconds() + 2;
        }));
}

void FNexusEditorToolChannel::PollCall()
{
    auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("editor_id"), EditorId);
    bBusy = true;
    Bridge->Post(TEXT("/v1/editor/poll"), Body, FNexusResponse::CreateSPLambda(this,
        [this](bool bOk, const TSharedPtr<FJsonObject>& Data, const FString&)
        {
            if (!bOk) { bBusy = false; bRegistered = false; RetryTime = FPlatformTime::Seconds() + 2; return; }
            const TSharedPtr<FJsonObject>* Call;
            if (!Data->TryGetObjectField(TEXT("call"), Call)) { bBusy = false; return; }
            FString Id, Lease, ToolName, Kind, TaskId;
            (*Call)->TryGetStringField(TEXT("kind"), Kind);
            (*Call)->TryGetStringField(TEXT("id"), Id);
            (*Call)->TryGetStringField(TEXT("lease"), Lease);
            (*Call)->TryGetStringField(TEXT("tool"), ToolName);
            (*Call)->TryGetStringField(TEXT("task_id"), TaskId);
            const TSharedPtr<FJsonObject>* Arguments;
            const bool bArgumentsOk = (*Call)->TryGetObjectField(TEXT("arguments"), Arguments);
            auto Complete = FOnNexusToolExecutionComplete::CreateSPLambda(this,
                [this, Id, Lease](const FNexusToolResult& Result)
                {
                    if (bStopped) return;
                    auto Json = Result.ToJsonObject();
                    FString Serialized;
                    FJsonSerializer::Serialize(Json, TJsonWriterFactory<>::Create(&Serialized));
                    if (FTCHARToUTF8(*Serialized).Length() > 32 * 1024)
                        Json = FNexusToolResult::Fail(TEXT("Tool result exceeds channel limit; narrow the query.")).ToJsonObject();
                    PendingReply = MakeShared<FJsonObject>();
                    PendingReply->SetStringField(TEXT("id"), Id);
                    PendingReply->SetStringField(TEXT("editor_id"), EditorId);
                    PendingReply->SetStringField(TEXT("lease"), Lease);
                    PendingReply->SetObjectField(TEXT("result"), Json);
                    bBusy = false;
                });
            const auto Tool = FNexusEditorToolExecutor::Get().FindTool(ToolName);
            if (Id.IsEmpty() || Lease.IsEmpty())
                Complete.Execute(FNexusToolResult::Fail(TEXT("Invalid Editor call identity.")));
            else if (Kind == TEXT("describe_task") && !TaskId.IsEmpty())
                Complete.Execute(FNexusToolResult::Ok(FNexusEditorToolExecutor::Get().DescribeTask(TaskId)));
            else if (Kind == TEXT("undo_task") && !TaskId.IsEmpty())
            {
                bool bFileOnly = false;
                if (bArgumentsOk) (*Arguments)->TryGetBoolField(TEXT("file_only"), bFileOnly);
                const auto Description = FNexusEditorToolExecutor::Get().DescribeTask(TaskId);
                FString Reason;
                Description->TryGetStringField(TEXT("reason"), Reason);
                Complete.Execute(bFileOnly && Reason == TEXT("unknown task")
                    ? FNexusToolResult::Ok(nullptr, TEXT("File-only task; no Editor transactions."))
                    : FNexusEditorToolExecutor::Get().UndoTask(TaskId));
            }
            else if (!Kind.IsEmpty() && Kind != TEXT("preview"))
                Complete.Execute(FNexusToolResult::Fail(TEXT("Unknown Editor call kind.")));
            else if (!bArgumentsOk || !Tool)
                Complete.Execute(FNexusToolResult::Fail(TEXT("Invalid or unknown Editor tool call.")));
            else if (Tool->GetClass() == ENexusToolClass::Destructive)
                Complete.Execute(FNexusToolResult::Fail(TEXT("Destructive Editor tools are disabled.")));
            else if (Kind == TEXT("preview"))
                Complete.Execute(FNexusEditorToolExecutor::Get().PreviewToolDirect(ToolName, *Arguments));
            else
                FNexusEditorToolExecutor::Get().ExecuteToolAsync(ToolName, *Arguments, TaskId, Complete);
        }));
}

void FNexusEditorToolChannel::SendResult()
{
    bBusy = true;
    Bridge->Post(TEXT("/v1/editor/reply"), PendingReply.ToSharedRef(), FNexusResponse::CreateSPLambda(this,
        [this](bool bOk, const TSharedPtr<FJsonObject>&, const FString& Error)
        {
            bBusy = false;
            if (bOk || Error == TEXT("Unknown tool call") || Error == TEXT("Tool call is no longer active") ||
                Error == TEXT("Tool call owner or lease mismatch")) PendingReply.Reset();
            if (!bOk) { bRegistered = false; RetryTime = FPlatformTime::Seconds() + 2; }
        }));
}
