#include "Tools/NexusToolAttachActor.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolAttachActor::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> ActorProp = MakeShared<FJsonObject>();
    ActorProp->SetStringField(TEXT("type"), TEXT("string"));
    ActorProp->SetStringField(TEXT("description"), TEXT("Actor path name or label of the actor to attach."));
    Properties->SetObjectField(TEXT("actor"), ActorProp);

    TSharedPtr<FJsonObject> ParentProp = MakeShared<FJsonObject>();
    ParentProp->SetStringField(TEXT("type"), TEXT("string"));
    ParentProp->SetStringField(TEXT("description"), TEXT("Actor path name or label of the parent actor."));
    Properties->SetObjectField(TEXT("parent_actor"), ParentProp);

    TSharedPtr<FJsonObject> SocketProp = MakeShared<FJsonObject>();
    SocketProp->SetStringField(TEXT("type"), TEXT("string"));
    SocketProp->SetStringField(TEXT("description"), TEXT("Optional socket or bone name to attach to."));
    Properties->SetObjectField(TEXT("socket_name"), SocketProp);

    TSharedPtr<FJsonObject> KeepTransformProp = MakeShared<FJsonObject>();
    KeepTransformProp->SetStringField(TEXT("type"), TEXT("boolean"));
    KeepTransformProp->SetStringField(TEXT("description"), TEXT("Whether to maintain world transform when attaching (default: true)."));
    Properties->SetObjectField(TEXT("keep_world_transform"), KeepTransformProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("actor")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("parent_actor")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("actor"), TEXT("child_actor"));
    return Schema;
}

static AActor* FindActor(UWorld* World, const FString& Ref)
{
    if (!World || Ref.IsEmpty()) return nullptr;
    AActor* Target = FindObject<AActor>(nullptr, *Ref);
    if (Target) return Target;

    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (It->GetPathName() == Ref ||
            It->GetActorLabel().Equals(Ref, ESearchCase::IgnoreCase) ||
            It->GetName().Equals(Ref, ESearchCase::IgnoreCase))
        {
            return *It;
        }
    }
    return nullptr;
}

FNexusToolResult FNexusToolAttachActor::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor) return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World) return FNexusToolResult::Fail(TEXT("No active editor world found."));

    if (!Arguments.IsValid()) return FNexusToolResult::Fail(TEXT("Missing arguments."));

    FString ChildStr, ParentStr, SocketName;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("actor"), TEXT("child_actor"), ChildStr);
    Arguments->TryGetStringField(TEXT("parent_actor"), ParentStr);
    Arguments->TryGetStringField(TEXT("socket_name"), SocketName);
    bool bKeepWorld = true;
    Arguments->TryGetBoolField(TEXT("keep_world_transform"), bKeepWorld);

    ChildStr = ChildStr.TrimStartAndEnd();
    ParentStr = ParentStr.TrimStartAndEnd();
    SocketName = SocketName.TrimStartAndEnd();

    if (ChildStr.IsEmpty() || ParentStr.IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'actor' and 'parent_actor' are required."));
    }

    AActor* Child = FindActor(World, ChildStr);
    AActor* Parent = FindActor(World, ParentStr);

    if (!Child) return FNexusToolResult::Fail(FString::Printf(TEXT("Child actor '%s' not found."), *ChildStr));
    if (!Parent) return FNexusToolResult::Fail(FString::Printf(TEXT("Parent actor '%s' not found."), *ParentStr));
    if (Child == Parent) return FNexusToolResult::Fail(TEXT("Cannot attach an actor to itself."));

    Child->Modify();

    const FAttachmentTransformRules Rules = bKeepWorld ?
        FAttachmentTransformRules::KeepWorldTransform :
        FAttachmentTransformRules::SnapToTargetNotIncludingScale;

    Child->AttachToActor(Parent, Rules, *SocketName);

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("child_actor"), Child->GetActorLabel());
    Data->SetStringField(TEXT("parent_actor"), Parent->GetActorLabel());
    Data->SetStringField(TEXT("socket_name"), SocketName);

    const FString Summary = FString::Printf(TEXT("Attached '%s' to '%s'."), *Child->GetActorLabel(), *Parent->GetActorLabel());
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolAttachActor::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor) return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World) return FNexusToolResult::Fail(TEXT("No active editor world found."));

    if (!Arguments.IsValid()) return FNexusToolResult::Fail(TEXT("Missing arguments."));

    FString ChildStr, ParentStr, SocketName;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("actor"), TEXT("child_actor"), ChildStr);
    Arguments->TryGetStringField(TEXT("parent_actor"), ParentStr);
    Arguments->TryGetStringField(TEXT("socket_name"), SocketName);

    ChildStr = ChildStr.TrimStartAndEnd();
    ParentStr = ParentStr.TrimStartAndEnd();

    if (ChildStr.IsEmpty() || ParentStr.IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'actor' and 'parent_actor' are required."));
    }

    AActor* Child = FindActor(World, ChildStr);
    AActor* Parent = FindActor(World, ParentStr);

    if (!Child) return FNexusToolResult::Fail(FString::Printf(TEXT("Child actor '%s' not found."), *ChildStr));
    if (!Parent) return FNexusToolResult::Fail(FString::Printf(TEXT("Parent actor '%s' not found."), *ParentStr));
    if (Child == Parent) return FNexusToolResult::Fail(TEXT("Cannot attach an actor to itself."));

    const FString CurrentParent = Child->GetAttachParentActor() ? Child->GetAttachParentActor()->GetActorLabel() : TEXT("None");

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), Child->GetActorLabel());
    Change->SetStringField(TEXT("field"), TEXT("attach_parent"));
    Change->SetStringField(TEXT("before"), CurrentParent);
    Change->SetStringField(TEXT("after"), Parent->GetActorLabel());
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would attach '%s' to '%s'."), *Child->GetActorLabel(), *Parent->GetActorLabel());
    return FNexusToolResult::Ok(RootData, Summary);
}
