#include "Editor/NexusEditorContext.h"
#include "Editor.h"
#include "Engine/Selection.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/EngineVersion.h"
#include "Misc/Paths.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/ScopeLock.h"
#include "Misc/DateTime.h"

namespace
{
    struct FNexusLogEntry { FString Time, Category, Level, Message; };
    class FNexusOutputCapture final : public FOutputDevice
    {
    public:
        FCriticalSection Mutex;
        TArray<FNexusLogEntry> Entries;
        bool bRegistered = false;
        virtual bool CanBeUsedOnAnyThread() const override { return true; }
        virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
        {
            const auto Level = static_cast<ELogVerbosity::Type>(Verbosity & ELogVerbosity::VerbosityMask);
            if (Level == ELogVerbosity::NoLogging || Level > ELogVerbosity::Warning) return;
            FScopeLock Lock(&Mutex);
            Entries.Add({FDateTime::UtcNow().ToIso8601(), Category.ToString().Left(100),
                Level == ELogVerbosity::Warning ? TEXT("warning") : TEXT("error"), FString(Message).Left(256)});
            if (Entries.Num() > 200) Entries.RemoveAt(0, Entries.Num() - 200, EAllowShrinking::No);
        }
    };
    FNexusOutputCapture OutputCapture;
}

void FNexusEditorContext::StartLogCapture()
{
    if (GLog && !OutputCapture.bRegistered)
    {
        GLog->AddOutputDevice(&OutputCapture); // UE 5.8 also sends the retained backlog here.
        OutputCapture.bRegistered = true;
    }
}

void FNexusEditorContext::StopLogCapture()
{
    if (GLog && OutputCapture.bRegistered) GLog->RemoveOutputDevice(&OutputCapture);
    OutputCapture.bRegistered = false;
}

TArray<TSharedPtr<FJsonValue>> FNexusEditorContext::CaptureOutputErrors()
{
    FScopeLock Lock(&OutputCapture.Mutex);
    TArray<TSharedPtr<FJsonValue>> Result;
    for (int32 Index = FMath::Max(0, OutputCapture.Entries.Num() - 20); Index < OutputCapture.Entries.Num(); ++Index)
    {
        const auto& Entry = OutputCapture.Entries[Index];
        auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(TEXT("time"), Entry.Time);
        Data->SetStringField(TEXT("category"), Entry.Category);
        Data->SetStringField(TEXT("level"), Entry.Level);
        Data->SetStringField(TEXT("message"), Entry.Message);
        Result.Add(MakeShared<FJsonValueObject>(Data));
    }
    return Result;
}

TSharedRef<FJsonObject> FNexusEditorContext::Capture()
{
    check(IsInGameThread());
    TSharedRef<FJsonObject> Context = MakeShared<FJsonObject>();
    Context->SetStringField(TEXT("engine_version"), FEngineVersion::Current().ToString());
    Context->SetStringField(TEXT("project"), FPaths::GetBaseFilename(FPaths::GetProjectFilePath()));
    TArray<TSharedPtr<FJsonValue>> Actors;
    if (GEditor)
    {
        if (const UWorld* World = GEditor->GetEditorWorldContext().World())
            Context->SetStringField(TEXT("world"), World->GetPathName());
        for (FSelectionIterator It = GEditor->GetSelectedActorIterator(); It && Actors.Num() < 100; ++It)
        {
            const AActor* Actor = Cast<AActor>(*It);
            if (!Actor) continue;
            TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
            Entry->SetStringField(TEXT("label"), Actor->GetActorLabel());
            Entry->SetStringField(TEXT("path"), Actor->GetPathName());
            Entry->SetStringField(TEXT("class"), Actor->GetClass()->GetPathName());
            Entry->SetStringField(TEXT("transform"), Actor->GetActorTransform().ToString());
            Actors.Add(MakeShared<FJsonValueObject>(Entry));
        }
    }
    Context->SetArrayField(TEXT("selected_actors"), Actors);
    return Context;
}
