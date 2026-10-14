#include "Tools/NexusToolSetActorTransform.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Dom/JsonObject.h"

TSharedPtr<FJsonObject> FNexusToolSetActorTransform::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> ActorProp = MakeShared<FJsonObject>();
    ActorProp->SetStringField(TEXT("type"), TEXT("string"));
    ActorProp->SetStringField(TEXT("description"), TEXT("Path name, label, or name of the actor to modify in the level (for single actor update)."));
    Properties->SetObjectField(TEXT("actor"), ActorProp);

    TSharedPtr<FJsonObject> LocationProp = MakeShared<FJsonObject>();
    LocationProp->SetStringField(TEXT("type"), TEXT("object"));
    LocationProp->SetStringField(TEXT("description"), TEXT("Optional new location {x, y, z}."));
    Properties->SetObjectField(TEXT("location"), LocationProp);

    TSharedPtr<FJsonObject> RotationProp = MakeShared<FJsonObject>();
    RotationProp->SetStringField(TEXT("type"), TEXT("object"));
    RotationProp->SetStringField(TEXT("description"), TEXT("Optional new rotation {pitch, yaw, roll}."));
    Properties->SetObjectField(TEXT("rotation"), RotationProp);

    TSharedPtr<FJsonObject> ScaleProp = MakeShared<FJsonObject>();
    ScaleProp->SetStringField(TEXT("type"), TEXT("object"));
    ScaleProp->SetStringField(TEXT("description"), TEXT("Optional new scale {x, y, z}."));
    Properties->SetObjectField(TEXT("scale"), ScaleProp);

    TSharedPtr<FJsonObject> TransformsProp = MakeShared<FJsonObject>();
    TransformsProp->SetStringField(TEXT("type"), TEXT("array"));
    TransformsProp->SetStringField(TEXT("description"), TEXT("Batch mode: array of {actor, location, rotation, scale} to apply multiple transform updates in a single call with a single user approval card."));
    Properties->SetObjectField(TEXT("transforms"), TransformsProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("actor"), TEXT("actor_path"));
    return Schema;
}

static AActor* FindTargetActor(UWorld* World, const FString& InPath)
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

static bool ApplyTransformToObject(AActor* TargetActor, const TSharedPtr<FJsonObject>& ItemArgs, FTransform& OutNewTransform)
{
    if (!TargetActor || !ItemArgs.IsValid()) return false;
    TargetActor->Modify();
    const FTransform CurrentTransform = TargetActor->GetActorTransform();
    FVector Location = CurrentTransform.GetLocation();
    FRotator Rotation = CurrentTransform.Rotator();
    FVector Scale = CurrentTransform.GetScale3D();

    const TSharedPtr<FJsonObject>* LocObj = nullptr;
    if (ItemArgs->TryGetObjectField(TEXT("location"), LocObj) && LocObj && LocObj->IsValid())
    {
        double Val = 0.0;
        if ((*LocObj)->TryGetNumberField(TEXT("x"), Val)) Location.X = Val;
        if ((*LocObj)->TryGetNumberField(TEXT("y"), Val)) Location.Y = Val;
        if ((*LocObj)->TryGetNumberField(TEXT("z"), Val)) Location.Z = Val;
    }

    const TSharedPtr<FJsonObject>* RotObj = nullptr;
    if (ItemArgs->TryGetObjectField(TEXT("rotation"), RotObj) && RotObj && RotObj->IsValid())
    {
        double Val = 0.0;
        if ((*RotObj)->TryGetNumberField(TEXT("pitch"), Val)) Rotation.Pitch = Val;
        if ((*RotObj)->TryGetNumberField(TEXT("yaw"), Val)) Rotation.Yaw = Val;
        if ((*RotObj)->TryGetNumberField(TEXT("roll"), Val)) Rotation.Roll = Val;
    }

    const TSharedPtr<FJsonObject>* ScaleObj = nullptr;
    if (ItemArgs->TryGetObjectField(TEXT("scale"), ScaleObj) && ScaleObj && ScaleObj->IsValid())
    {
        double Val = 0.0;
        if ((*ScaleObj)->TryGetNumberField(TEXT("x"), Val)) Scale.X = Val;
        if ((*ScaleObj)->TryGetNumberField(TEXT("y"), Val)) Scale.Y = Val;
        if ((*ScaleObj)->TryGetNumberField(TEXT("z"), Val)) Scale.Z = Val;
    }

    OutNewTransform = FTransform(Rotation, Location, Scale);
    TargetActor->SetActorTransform(OutNewTransform, false, nullptr, ETeleportType::TeleportPhysics);
    TargetActor->PostEditMove(true);
    return true;
}

static void CollectPreviewChanges(AActor* TargetActor, const TSharedPtr<FJsonObject>& ItemArgs, TArray<TSharedPtr<FJsonValue>>& ChangesArray)
{
    if (!TargetActor || !ItemArgs.IsValid()) return;
    const FTransform CurrentTransform = TargetActor->GetActorTransform();
    FVector NewLocation = CurrentTransform.GetLocation();
    FRotator NewRotation = CurrentTransform.Rotator();
    FVector NewScale = CurrentTransform.GetScale3D();
    bool bHasLoc = false, bHasRot = false, bHasScale = false;

    const TSharedPtr<FJsonObject>* LocObj = nullptr;
    if (ItemArgs->TryGetObjectField(TEXT("location"), LocObj) && LocObj && LocObj->IsValid())
    {
        double Val = 0.0;
        if ((*LocObj)->TryGetNumberField(TEXT("x"), Val)) { NewLocation.X = Val; bHasLoc = true; }
        if ((*LocObj)->TryGetNumberField(TEXT("y"), Val)) { NewLocation.Y = Val; bHasLoc = true; }
        if ((*LocObj)->TryGetNumberField(TEXT("z"), Val)) { NewLocation.Z = Val; bHasLoc = true; }
    }

    const TSharedPtr<FJsonObject>* RotObj = nullptr;
    if (ItemArgs->TryGetObjectField(TEXT("rotation"), RotObj) && RotObj && RotObj->IsValid())
    {
        double Val = 0.0;
        if ((*RotObj)->TryGetNumberField(TEXT("pitch"), Val)) { NewRotation.Pitch = Val; bHasRot = true; }
        if ((*RotObj)->TryGetNumberField(TEXT("yaw"), Val)) { NewRotation.Yaw = Val; bHasRot = true; }
        if ((*RotObj)->TryGetNumberField(TEXT("roll"), Val)) { NewRotation.Roll = Val; bHasRot = true; }
    }

    const TSharedPtr<FJsonObject>* ScaleObj = nullptr;
    if (ItemArgs->TryGetObjectField(TEXT("scale"), ScaleObj) && ScaleObj && ScaleObj->IsValid())
    {
        double Val = 0.0;
        if ((*ScaleObj)->TryGetNumberField(TEXT("x"), Val)) { NewScale.X = Val; bHasScale = true; }
        if ((*ScaleObj)->TryGetNumberField(TEXT("y"), Val)) { NewScale.Y = Val; bHasScale = true; }
        if ((*ScaleObj)->TryGetNumberField(TEXT("z"), Val)) { NewScale.Z = Val; bHasScale = true; }
    }

    const FString TargetLabel = TargetActor->GetActorLabel();

    auto MakeVecObj = [](const FVector& V) {
        TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
        Obj->SetNumberField(TEXT("x"), V.X);
        Obj->SetNumberField(TEXT("y"), V.Y);
        Obj->SetNumberField(TEXT("z"), V.Z);
        return Obj;
    };
    auto MakeRotObj = [](const FRotator& R) {
        TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
        Obj->SetNumberField(TEXT("pitch"), R.Pitch);
        Obj->SetNumberField(TEXT("yaw"), R.Yaw);
        Obj->SetNumberField(TEXT("roll"), R.Roll);
        return Obj;
    };

    if (bHasLoc)
    {
        TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
        Change->SetStringField(TEXT("target"), TargetLabel);
        Change->SetStringField(TEXT("field"), TEXT("location"));
        Change->SetObjectField(TEXT("before"), MakeVecObj(CurrentTransform.GetLocation()));
        Change->SetObjectField(TEXT("after"), MakeVecObj(NewLocation));
        ChangesArray.Add(MakeShared<FJsonValueObject>(Change));
    }
    if (bHasRot)
    {
        TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
        Change->SetStringField(TEXT("target"), TargetLabel);
        Change->SetStringField(TEXT("field"), TEXT("rotation"));
        Change->SetObjectField(TEXT("before"), MakeRotObj(CurrentTransform.Rotator()));
        Change->SetObjectField(TEXT("after"), MakeRotObj(NewRotation));
        ChangesArray.Add(MakeShared<FJsonValueObject>(Change));
    }
    if (bHasScale)
    {
        TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
        Change->SetStringField(TEXT("target"), TargetLabel);
        Change->SetStringField(TEXT("field"), TEXT("scale"));
        Change->SetObjectField(TEXT("before"), MakeVecObj(CurrentTransform.GetScale3D()));
        Change->SetObjectField(TEXT("after"), MakeVecObj(NewScale));
        ChangesArray.Add(MakeShared<FJsonValueObject>(Change));
    }
}

FNexusToolResult FNexusToolSetActorTransform::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    }

    if (!Arguments.IsValid())
    {
        return FNexusToolResult::Fail(TEXT("Missing arguments. 'actor' or 'transforms' is required."));
    }

    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World)
    {
        return FNexusToolResult::Fail(TEXT("No active editor world found."));
    }

    // Check for batch mode first
    const TArray<TSharedPtr<FJsonValue>>* TransformsArray = nullptr;
    if (Arguments->TryGetArrayField(TEXT("transforms"), TransformsArray) && TransformsArray && TransformsArray->Num() > 0)
    {
        TArray<TSharedPtr<FJsonValue>> Results;
        int32 SucceededCount = 0;
        for (const TSharedPtr<FJsonValue>& Val : *TransformsArray)
        {
            if (!Val.IsValid()) continue;
            TSharedPtr<FJsonObject> Item = Val->AsObject();
            if (!Item.IsValid()) continue;

            FString ItemPath;
            if (!INexusEditorTool::TryGetArgument(Item, TEXT("actor"), TEXT("actor_path"), ItemPath) || ItemPath.TrimStartAndEnd().IsEmpty())
            {
                continue;
            }
            AActor* TargetActor = FindTargetActor(World, ItemPath.TrimStartAndEnd());
            if (!TargetActor) continue;

            FTransform NewTransform;
            if (ApplyTransformToObject(TargetActor, Item, NewTransform))
            {
                SucceededCount++;
                TSharedRef<FJsonObject> ResObj = MakeShared<FJsonObject>();
                ResObj->SetStringField(TEXT("actor_label"), TargetActor->GetActorLabel());
                Results.Add(MakeShared<FJsonValueObject>(ResObj));
            }
        }

        TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
        Data->SetNumberField(TEXT("updated_count"), SucceededCount);
        Data->SetArrayField(TEXT("results"), Results);
        const FString Summary = FString::Printf(TEXT("Successfully updated transforms for %d actor(s)."), SucceededCount);
        return FNexusToolResult::Ok(Data, Summary);
    }

    // Single actor mode
    FString ActorPath;
    if (!INexusEditorTool::TryGetArgument(Arguments, TEXT("actor"), TEXT("actor_path"), ActorPath) || ActorPath.TrimStartAndEnd().IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'actor' or 'transforms' is required and must not be empty."));
    }
    ActorPath = ActorPath.TrimStartAndEnd();

    AActor* TargetActor = FindTargetActor(World, ActorPath);
    if (!TargetActor)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Actor '%s' could not be found in the current level."), *ActorPath));
    }

    FTransform NewTransform;
    ApplyTransformToObject(TargetActor, Arguments, NewTransform);

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("actor_label"), TargetActor->GetActorLabel());
    Data->SetStringField(TEXT("actor_path"), TargetActor->GetPathName());

    const FVector Location = NewTransform.GetLocation();
    const FRotator Rotation = NewTransform.Rotator();
    const FVector Scale = NewTransform.GetScale3D();

    TSharedRef<FJsonObject> OutTransform = MakeShared<FJsonObject>();
    TSharedRef<FJsonObject> OutLoc = MakeShared<FJsonObject>();
    OutLoc->SetNumberField(TEXT("x"), Location.X);
    OutLoc->SetNumberField(TEXT("y"), Location.Y);
    OutLoc->SetNumberField(TEXT("z"), Location.Z);
    OutTransform->SetObjectField(TEXT("location"), OutLoc);

    TSharedRef<FJsonObject> OutRot = MakeShared<FJsonObject>();
    OutRot->SetNumberField(TEXT("pitch"), Rotation.Pitch);
    OutRot->SetNumberField(TEXT("yaw"), Rotation.Yaw);
    OutRot->SetNumberField(TEXT("roll"), Rotation.Roll);
    OutTransform->SetObjectField(TEXT("rotation"), OutRot);

    TSharedRef<FJsonObject> OutScale = MakeShared<FJsonObject>();
    OutScale->SetNumberField(TEXT("x"), Scale.X);
    OutScale->SetNumberField(TEXT("y"), Scale.Y);
    OutScale->SetNumberField(TEXT("z"), Scale.Z);
    OutTransform->SetObjectField(TEXT("scale"), OutScale);

    Data->SetObjectField(TEXT("new_transform"), OutTransform);

    const FString Summary = FString::Printf(TEXT("Successfully updated transform for actor '%s'."), *TargetActor->GetActorLabel());
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolSetActorTransform::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    }

    if (!Arguments.IsValid())
    {
        return FNexusToolResult::Fail(TEXT("Missing arguments. 'actor' or 'transforms' is required."));
    }

    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World)
    {
        return FNexusToolResult::Fail(TEXT("No active editor world found."));
    }

    // Check for batch mode preview
    const TArray<TSharedPtr<FJsonValue>>* TransformsArray = nullptr;
    if (Arguments->TryGetArrayField(TEXT("transforms"), TransformsArray) && TransformsArray && TransformsArray->Num() > 0)
    {
        TArray<TSharedPtr<FJsonValue>> ChangesArray;
        for (const TSharedPtr<FJsonValue>& Val : *TransformsArray)
        {
            if (!Val.IsValid()) continue;
            TSharedPtr<FJsonObject> Item = Val->AsObject();
            if (!Item.IsValid()) continue;

            FString ItemPath;
            if (!INexusEditorTool::TryGetArgument(Item, TEXT("actor"), TEXT("actor_path"), ItemPath) || ItemPath.TrimStartAndEnd().IsEmpty())
            {
                continue;
            }
            AActor* TargetActor = FindTargetActor(World, ItemPath.TrimStartAndEnd());
            if (TargetActor)
            {
                CollectPreviewChanges(TargetActor, Item, ChangesArray);
            }
        }

        TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
        RootData->SetArrayField(TEXT("changes"), ChangesArray);
        const FString PreviewSummary = FString::Printf(TEXT("Preview: would update transforms for %d actor(s)."), TransformsArray->Num());
        return FNexusToolResult::Ok(RootData, PreviewSummary);
    }

    // Single actor mode preview
    FString ActorPath;
    if (!INexusEditorTool::TryGetArgument(Arguments, TEXT("actor"), TEXT("actor_path"), ActorPath) || ActorPath.TrimStartAndEnd().IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'actor' or 'transforms' is required and must not be empty."));
    }
    ActorPath = ActorPath.TrimStartAndEnd();

    AActor* TargetActor = FindTargetActor(World, ActorPath);
    if (!TargetActor)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Actor '%s' could not be found in the current level."), *ActorPath));
    }

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    CollectPreviewChanges(TargetActor, Arguments, ChangesArray);

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString PreviewSummary = FString::Printf(TEXT("Preview: would update transform for actor '%s'."), *TargetActor->GetActorLabel());
    return FNexusToolResult::Ok(RootData, PreviewSummary);
}

