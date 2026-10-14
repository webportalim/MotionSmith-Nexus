#include "Tools/NexusToolDeleteActor.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolDeleteActor::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> ActorProp = MakeShared<FJsonObject>();
    ActorProp->SetStringField(TEXT("type"), TEXT("string"));
    ActorProp->SetStringField(TEXT("description"), TEXT("Actor label, name, or path to delete."));
    Properties->SetObjectField(TEXT("actor"), ActorProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("actor")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("actor"), TEXT("actor_path"));
    return Schema;
}

static AActor* FindTargetActorForDelete(UWorld* World, const FString& InPath)
{
    if (InPath.IsEmpty()) return nullptr;
    AActor* TargetActor = FindObject<AActor>(nullptr, *InPath);
    if (!TargetActor && World)
    {
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            AActor* Actor = *It;
            if (Actor && (Actor->GetPathName() == InPath || Actor->GetActorLabel() == InPath || Actor->GetName() == InPath))
            {
                TargetActor = Actor;
                break;
            }
        }
    }
    return TargetActor;
}

FNexusToolResult FNexusToolDeleteActor::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());
    if (!GEditor) return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));

    FString ActorTarget;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("actor"), TEXT("actor_path"), ActorTarget);
    ActorTarget = ActorTarget.TrimStartAndEnd();

    if (ActorTarget.IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'actor' is required."));
    }

    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World)
    {
        return FNexusToolResult::Fail(TEXT("No active editor world."));
    }

    AActor* TargetActor = FindTargetActorForDelete(World, ActorTarget);
    if (!TargetActor)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Actor '%s' could not be found."), *ActorTarget));
    }

    const FString ActorLabel = TargetActor->GetActorLabel();
    const FString ActorName = TargetActor->GetName();

    TArray<AActor*> AttachedChildren;
    TargetActor->GetAttachedActors(AttachedChildren, true, true);

    TArray<TSharedPtr<FJsonValue>> AttachedArray;
    int32 DestroyedChildrenCount = 0;
    for (AActor* Child : AttachedChildren)
    {
        if (Child)
        {
            AttachedArray.Add(MakeShared<FJsonValueString>(Child->GetActorLabel()));
            if (World->EditorDestroyActor(Child, false))
            {
                DestroyedChildrenCount++;
            }
        }
    }

    const bool bSuccess = World->EditorDestroyActor(TargetActor, false);
    if (!bSuccess)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Failed to destroy actor '%s'."), *ActorLabel));
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("actor"), ActorLabel);
    Data->SetStringField(TEXT("name"), ActorName);
    Data->SetBoolField(TEXT("destroyed"), true);
    Data->SetArrayField(TEXT("attached_children"), AttachedArray);
    Data->SetNumberField(TEXT("destroyed_children_count"), DestroyedChildrenCount);

    const FString Summary = DestroyedChildrenCount > 0
        ? FString::Printf(TEXT("Deleted actor '%s' and %d attached child actor(s)."), *ActorLabel, DestroyedChildrenCount)
        : FString::Printf(TEXT("Deleted actor '%s'."), *ActorLabel);
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolDeleteActor::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());
    if (!GEditor) return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));

    FString ActorTarget;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("actor"), TEXT("actor_path"), ActorTarget);
    ActorTarget = ActorTarget.TrimStartAndEnd();

    if (ActorTarget.IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'actor' is required."));
    }

    UWorld* World = GEditor->GetEditorWorldContext().World();
    AActor* TargetActor = FindTargetActorForDelete(World, ActorTarget);
    if (!TargetActor)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Actor '%s' could not be found."), *ActorTarget));
    }

    TArray<AActor*> AttachedChildren;
    TargetActor->GetAttachedActors(AttachedChildren, true, true);

    TArray<TSharedPtr<FJsonValue>> ChangesArray;

    // 1. Target actor change
    TSharedRef<FJsonObject> TargetChange = MakeShared<FJsonObject>();
    TargetChange->SetStringField(TEXT("target"), TargetActor->GetActorLabel());
    TargetChange->SetStringField(TEXT("field"), TEXT("lifecycle"));
    TargetChange->SetStringField(TEXT("before"), TEXT("Active"));
    TargetChange->SetStringField(TEXT("after"), TEXT("Destroyed"));
    ChangesArray.Add(MakeShared<FJsonValueObject>(TargetChange));

    // 2. Attached children changes
    TArray<TSharedPtr<FJsonValue>> ChildrenNames;
    for (AActor* Child : AttachedChildren)
    {
        if (Child)
        {
            ChildrenNames.Add(MakeShared<FJsonValueString>(Child->GetActorLabel()));

            TSharedRef<FJsonObject> ChildChange = MakeShared<FJsonObject>();
            ChildChange->SetStringField(TEXT("target"), Child->GetActorLabel());
            ChildChange->SetStringField(TEXT("field"), TEXT("attached_child_lifecycle"));
            ChildChange->SetStringField(TEXT("before"), FString::Printf(TEXT("Attached to %s"), *TargetActor->GetActorLabel()));
            ChildChange->SetStringField(TEXT("after"), TEXT("Destroyed with parent"));
            ChangesArray.Add(MakeShared<FJsonValueObject>(ChildChange));
        }
    }

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetStringField(TEXT("actor"), TargetActor->GetActorLabel());
    RootData->SetArrayField(TEXT("attached_children"), ChildrenNames);
    RootData->SetNumberField(TEXT("attached_children_count"), AttachedChildren.Num());
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = AttachedChildren.Num() > 0
        ? FString::Printf(TEXT("Preview: would delete actor '%s' and %d attached child actor(s)."), *TargetActor->GetActorLabel(), AttachedChildren.Num())
        : FString::Printf(TEXT("Preview: would delete actor '%s'."), *TargetActor->GetActorLabel());

    return FNexusToolResult::Ok(RootData, Summary);
}
