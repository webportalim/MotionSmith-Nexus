#include "Tools/NexusToolBindActorToSequence.h"
#include "Editor.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "MovieScene.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/SoftObjectPath.h"

TSharedPtr<FJsonObject> FNexusToolBindActorToSequence::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> SeqProp = MakeShared<FJsonObject>();
    SeqProp->SetStringField(TEXT("type"), TEXT("string"));
    SeqProp->SetStringField(TEXT("description"), TEXT("Optional asset path of LevelSequence. If omitted, uses active or open sequence."));
    Properties->SetObjectField(TEXT("sequence_path"), SeqProp);

    TSharedPtr<FJsonObject> ActorProp = MakeShared<FJsonObject>();
    ActorProp->SetStringField(TEXT("type"), TEXT("string"));
    ActorProp->SetStringField(TEXT("description"), TEXT("Actor path name or label to bind."));
    Properties->SetObjectField(TEXT("actor"), ActorProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("actor")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("actor"), TEXT("actor_path"));
    return Schema;
}

static bool ResolveSequenceAndActor(
    const TSharedPtr<FJsonObject>& Arguments,
    ULevelSequence*& OutSequence,
    AActor*& OutActor,
    FString& OutError)
{
    OutSequence = nullptr;
    OutActor = nullptr;

    if (!Arguments.IsValid())
    {
        OutError = TEXT("Missing arguments.");
        return false;
    }

    FString ActorStr;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("actor"), TEXT("actor_path"), ActorStr);
    ActorStr = ActorStr.TrimStartAndEnd();

    if (ActorStr.IsEmpty())
    {
        OutError = TEXT("'actor' parameter is required.");
        return false;
    }

    UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
    if (!World)
    {
        OutError = TEXT("No active editor world found.");
        return false;
    }

    OutActor = FindObject<AActor>(nullptr, *ActorStr);
    if (!OutActor)
    {
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (It->GetPathName() == ActorStr ||
                It->GetActorLabel().Equals(ActorStr, ESearchCase::IgnoreCase) ||
                It->GetName().Equals(ActorStr, ESearchCase::IgnoreCase))
            {
                OutActor = *It;
                break;
            }
        }
    }

    if (!OutActor)
    {
        OutError = FString::Printf(TEXT("Actor '%s' could not be found in active world."), *ActorStr);
        return false;
    }

    FString SeqPath;
    Arguments->TryGetStringField(TEXT("sequence_path"), SeqPath);
    SeqPath = SeqPath.TrimStartAndEnd();

    if (!SeqPath.IsEmpty())
    {
        OutSequence = Cast<ULevelSequence>(FSoftObjectPath(SeqPath).TryLoad());
        if (!OutSequence)
        {
            OutSequence = LoadObject<ULevelSequence>(nullptr, *SeqPath);
        }
        if (!OutSequence)
        {
            OutError = FString::Printf(TEXT("Could not find LevelSequence at '%s'."), *SeqPath);
            return false;
        }
    }
    else
    {
        if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
        {
            for (UObject* Asset : AssetEditorSubsystem->GetAllEditedAssets())
            {
                if (ULevelSequence* Seq = Cast<ULevelSequence>(Asset))
                {
                    OutSequence = Seq;
                    break;
                }
            }
        }
        if (!OutSequence)
        {
            for (TActorIterator<ALevelSequenceActor> It(World); It; ++It)
            {
                if (It->GetSequence())
                {
                    OutSequence = Cast<ULevelSequence>(It->GetSequence());
                    if (OutSequence) break;
                }
            }
        }
        if (!OutSequence)
        {
            OutError = TEXT("No active or open LevelSequence found.");
            return false;
        }
    }

    return true;
}

FNexusToolResult FNexusToolBindActorToSequence::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    ULevelSequence* Sequence = nullptr;
    AActor* Actor = nullptr;
    FString Error;

    if (!ResolveSequenceAndActor(Arguments, Sequence, Actor, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    UMovieScene* MovieScene = Sequence->GetMovieScene();
    if (!MovieScene)
    {
        return FNexusToolResult::Fail(TEXT("LevelSequence has no MovieScene."));
    }

    UWorld* World = GEditor->GetEditorWorldContext().World();

    Sequence->Modify();
    MovieScene->Modify();
    Actor->Modify();

    const FGuid BindingGuid = MovieScene->AddPossessable(Actor->GetActorLabel(), Actor->GetClass());
    Sequence->BindPossessableObject(BindingGuid, *Actor, World ? World : Actor->GetWorld());

    MovieScene->MarkAsChanged();
    Sequence->MarkPackageDirty();

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("sequence_path"), Sequence->GetPathName());
    Data->SetStringField(TEXT("actor_label"), Actor->GetActorLabel());
    Data->SetStringField(TEXT("binding_guid"), BindingGuid.ToString());

    const FString Summary = FString::Printf(TEXT("Bound actor '%s' to LevelSequence '%s' (GUID: %s)."),
        *Actor->GetActorLabel(), *Sequence->GetName(), *BindingGuid.ToString());
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolBindActorToSequence::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    ULevelSequence* Sequence = nullptr;
    AActor* Actor = nullptr;
    FString Error;

    if (!ResolveSequenceAndActor(Arguments, Sequence, Actor, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), Sequence->GetName());
    Change->SetStringField(TEXT("field"), TEXT("bindings"));
    Change->SetStringField(TEXT("after"), Actor->GetActorLabel());
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would bind actor '%s' to LevelSequence '%s'."),
        *Actor->GetActorLabel(), *Sequence->GetName());
    return FNexusToolResult::Ok(RootData, Summary);
}
