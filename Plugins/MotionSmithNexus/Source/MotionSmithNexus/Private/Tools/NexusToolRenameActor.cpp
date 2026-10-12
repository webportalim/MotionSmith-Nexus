#include "Tools/NexusToolRenameActor.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolRenameActor::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> ActorProp = MakeShared<FJsonObject>();
    ActorProp->SetStringField(TEXT("type"), TEXT("string"));
    ActorProp->SetStringField(TEXT("description"), TEXT("Actor path name, current label, or name."));
    Properties->SetObjectField(TEXT("actor"), ActorProp);

    TSharedPtr<FJsonObject> NewLabelProp = MakeShared<FJsonObject>();
    NewLabelProp->SetStringField(TEXT("type"), TEXT("string"));
    NewLabelProp->SetStringField(TEXT("description"), TEXT("New label to assign to the actor."));
    Properties->SetObjectField(TEXT("new_label"), NewLabelProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("actor")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("new_label")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("actor"), TEXT("actor_path"));
    return Schema;
}

static AActor* FindActorByString(UWorld* World, const FString& InIdentifier)
{
    if (!World || InIdentifier.IsEmpty()) return nullptr;

    AActor* Target = FindObject<AActor>(nullptr, *InIdentifier);
    if (Target) return Target;

    for (TActorIterator<AActor> It(World); It; ++It)
    {
        AActor* Actor = *It;
        if (Actor && (Actor->GetPathName() == InIdentifier ||
                      Actor->GetActorLabel().Equals(InIdentifier, ESearchCase::IgnoreCase) ||
                      Actor->GetName().Equals(InIdentifier, ESearchCase::IgnoreCase)))
        {
            return Actor;
        }
    }
    return nullptr;
}

FNexusToolResult FNexusToolRenameActor::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor) return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World) return FNexusToolResult::Fail(TEXT("No active editor world found."));

    if (!Arguments.IsValid()) return FNexusToolResult::Fail(TEXT("Missing arguments."));

    FString ActorStr, NewLabel;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("actor"), TEXT("actor_path"), ActorStr);
    Arguments->TryGetStringField(TEXT("new_label"), NewLabel);
    ActorStr = ActorStr.TrimStartAndEnd();
    NewLabel = NewLabel.TrimStartAndEnd();

    if (ActorStr.IsEmpty() || NewLabel.IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'actor' and 'new_label' parameters are required and must not be empty."));
    }

    AActor* TargetActor = FindActorByString(World, ActorStr);
    if (!TargetActor)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Actor '%s' could not be found in active level."), *ActorStr));
    }

    const FString OldLabel = TargetActor->GetActorLabel();

    TargetActor->Modify();
    TargetActor->SetActorLabel(NewLabel);

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("actor_path"), TargetActor->GetPathName());
    Data->SetStringField(TEXT("old_label"), OldLabel);
    Data->SetStringField(TEXT("new_label"), NewLabel);

    const FString Summary = FString::Printf(TEXT("Renamed actor '%s' to '%s'."), *OldLabel, *NewLabel);
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolRenameActor::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor) return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World) return FNexusToolResult::Fail(TEXT("No active editor world found."));

    if (!Arguments.IsValid()) return FNexusToolResult::Fail(TEXT("Missing arguments."));

    FString ActorStr, NewLabel;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("actor"), TEXT("actor_path"), ActorStr);
    Arguments->TryGetStringField(TEXT("new_label"), NewLabel);
    ActorStr = ActorStr.TrimStartAndEnd();
    NewLabel = NewLabel.TrimStartAndEnd();

    if (ActorStr.IsEmpty() || NewLabel.IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'actor' and 'new_label' parameters are required and must not be empty."));
    }

    AActor* TargetActor = FindActorByString(World, ActorStr);
    if (!TargetActor)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Actor '%s' could not be found in active level."), *ActorStr));
    }

    const FString OldLabel = TargetActor->GetActorLabel();

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), OldLabel);
    Change->SetStringField(TEXT("field"), TEXT("label"));
    Change->SetStringField(TEXT("before"), OldLabel);
    Change->SetStringField(TEXT("after"), NewLabel);
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would rename actor '%s' to '%s'."), *OldLabel, *NewLabel);
    return FNexusToolResult::Ok(RootData, Summary);
}
