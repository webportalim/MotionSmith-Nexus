#include "Tools/NexusToolSpawnActor.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/SoftObjectPath.h"

TSharedPtr<FJsonObject> FNexusToolSpawnActor::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> ClassProp = MakeShared<FJsonObject>();
    ClassProp->SetStringField(TEXT("type"), TEXT("string"));
    ClassProp->SetStringField(TEXT("description"), TEXT("Optional class path to spawn, e.g. '/Script/Engine.PointLight' or 'PointLight'."));
    Properties->SetObjectField(TEXT("class_path"), ClassProp);

    TSharedPtr<FJsonObject> AssetProp = MakeShared<FJsonObject>();
    AssetProp->SetStringField(TEXT("type"), TEXT("string"));
    AssetProp->SetStringField(TEXT("description"), TEXT("Optional asset path, e.g. '/Engine/BasicShapes/Cube.Cube'. If a StaticMesh, spawns a StaticMeshActor."));
    Properties->SetObjectField(TEXT("asset_path"), AssetProp);

    TSharedPtr<FJsonObject> LabelProp = MakeShared<FJsonObject>();
    LabelProp->SetStringField(TEXT("type"), TEXT("string"));
    LabelProp->SetStringField(TEXT("description"), TEXT("Optional actor label to assign in the World Outliner."));
    Properties->SetObjectField(TEXT("label"), LabelProp);

    TSharedPtr<FJsonObject> LocProp = MakeShared<FJsonObject>();
    LocProp->SetStringField(TEXT("type"), TEXT("object"));
    LocProp->SetStringField(TEXT("description"), TEXT("Optional spawn location {x, y, z}."));
    Properties->SetObjectField(TEXT("location"), LocProp);

    TSharedPtr<FJsonObject> RotProp = MakeShared<FJsonObject>();
    RotProp->SetStringField(TEXT("type"), TEXT("object"));
    RotProp->SetStringField(TEXT("description"), TEXT("Optional spawn rotation {pitch, yaw, roll} or {x, y, z}."));
    Properties->SetObjectField(TEXT("rotation"), RotProp);

    TSharedPtr<FJsonObject> ScaleProp = MakeShared<FJsonObject>();
    ScaleProp->SetStringField(TEXT("type"), TEXT("object"));
    ScaleProp->SetStringField(TEXT("description"), TEXT("Optional spawn scale {x, y, z} or uniform number."));
    Properties->SetObjectField(TEXT("scale"), ScaleProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    return Schema;
}

static bool ParseSpawnParameters(
    const TSharedPtr<FJsonObject>& Arguments,
    FString& OutClassPath,
    FString& OutAssetPath,
    FString& OutLabel,
    FTransform& OutTransform,
    UClass*& OutResolvedClass,
    UStaticMesh*& OutResolvedMesh,
    FString& OutError)
{
    if (!Arguments.IsValid())
    {
        OutError = TEXT("Missing arguments.");
        return false;
    }

    Arguments->TryGetStringField(TEXT("class_path"), OutClassPath);
    Arguments->TryGetStringField(TEXT("asset_path"), OutAssetPath);
    Arguments->TryGetStringField(TEXT("label"), OutLabel);
    OutClassPath = OutClassPath.TrimStartAndEnd();
    OutAssetPath = OutAssetPath.TrimStartAndEnd();
    OutLabel = OutLabel.TrimStartAndEnd();

    if (OutClassPath.IsEmpty() && OutAssetPath.IsEmpty())
    {
        OutError = TEXT("At least one of 'class_path' or 'asset_path' must be provided.");
        return false;
    }

    FVector Location = FVector::ZeroVector;
    FRotator Rotation = FRotator::ZeroRotator;
    FVector Scale = FVector::OneVector;

    const TSharedPtr<FJsonObject>* LocObj = nullptr;
    if (Arguments->TryGetObjectField(TEXT("location"), LocObj) && LocObj && LocObj->IsValid())
    {
        double Val = 0.0;
        if ((*LocObj)->TryGetNumberField(TEXT("x"), Val)) Location.X = Val;
        if ((*LocObj)->TryGetNumberField(TEXT("y"), Val)) Location.Y = Val;
        if ((*LocObj)->TryGetNumberField(TEXT("z"), Val)) Location.Z = Val;
    }

    const TSharedPtr<FJsonObject>* RotObj = nullptr;
    if (Arguments->TryGetObjectField(TEXT("rotation"), RotObj) && RotObj && RotObj->IsValid())
    {
        double Val = 0.0;
        if ((*RotObj)->TryGetNumberField(TEXT("pitch"), Val)) Rotation.Pitch = Val;
        else if ((*RotObj)->TryGetNumberField(TEXT("y"), Val)) Rotation.Pitch = Val;
        if ((*RotObj)->TryGetNumberField(TEXT("yaw"), Val)) Rotation.Yaw = Val;
        else if ((*RotObj)->TryGetNumberField(TEXT("z"), Val)) Rotation.Yaw = Val;
        if ((*RotObj)->TryGetNumberField(TEXT("roll"), Val)) Rotation.Roll = Val;
        else if ((*RotObj)->TryGetNumberField(TEXT("x"), Val)) Rotation.Roll = Val;
    }

    const TSharedPtr<FJsonObject>* ScaleObj = nullptr;
    if (Arguments->TryGetObjectField(TEXT("scale"), ScaleObj) && ScaleObj && ScaleObj->IsValid())
    {
        double Val = 1.0;
        if ((*ScaleObj)->TryGetNumberField(TEXT("x"), Val)) Scale.X = Val;
        if ((*ScaleObj)->TryGetNumberField(TEXT("y"), Val)) Scale.Y = Val;
        if ((*ScaleObj)->TryGetNumberField(TEXT("z"), Val)) Scale.Z = Val;
    }
    else
    {
        double UniformScale = 1.0;
        if (Arguments->TryGetNumberField(TEXT("scale"), UniformScale))
        {
            Scale = FVector(UniformScale);
        }
    }

    OutTransform = FTransform(Rotation, Location, Scale);
    OutResolvedClass = nullptr;
    OutResolvedMesh = nullptr;

    // Resolve asset if provided
    if (!OutAssetPath.IsEmpty())
    {
        UObject* LoadedAsset = FSoftObjectPath(OutAssetPath).TryLoad();
        if (!LoadedAsset)
        {
            LoadedAsset = LoadObject<UObject>(nullptr, *OutAssetPath);
        }

        if (LoadedAsset)
        {
            if (UStaticMesh* Mesh = Cast<UStaticMesh>(LoadedAsset))
            {
                OutResolvedMesh = Mesh;
                OutResolvedClass = AStaticMeshActor::StaticClass();
            }
            else if (UBlueprint* BP = Cast<UBlueprint>(LoadedAsset))
            {
                if (BP->GeneratedClass && BP->GeneratedClass->IsChildOf(AActor::StaticClass()))
                {
                    OutResolvedClass = BP->GeneratedClass;
                }
            }
        }
    }

    // Resolve class if explicit class_path given or asset wasn't a mesh
    if (!OutClassPath.IsEmpty() && !OutResolvedClass)
    {
        UClass* FoundClass = UClass::TryFindTypeSlow<UClass>(OutClassPath);
        if (!FoundClass)
        {
            FoundClass = LoadClass<AActor>(nullptr, *OutClassPath);
        }
        if (!FoundClass)
        {
            // Try common prefix
            const FString Candidate = TEXT("/Script/Engine.") + OutClassPath;
            FoundClass = LoadClass<AActor>(nullptr, *Candidate);
        }

        if (FoundClass && FoundClass->IsChildOf(AActor::StaticClass()))
        {
            OutResolvedClass = FoundClass;
        }
    }

    if (!OutResolvedClass)
    {
        OutError = FString::Printf(TEXT("Could not resolve a valid Actor class from class_path='%s' or asset_path='%s'."),
            *OutClassPath, *OutAssetPath);
        return false;
    }

    return true;
}

FNexusToolResult FNexusToolSpawnActor::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor)
    {
        return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    }

    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World)
    {
        return FNexusToolResult::Fail(TEXT("No active editor world found."));
    }

    FString ClassPath, AssetPath, Label, Error;
    FTransform SpawnTransform;
    UClass* ActorClass = nullptr;
    UStaticMesh* StaticMesh = nullptr;

    if (!ParseSpawnParameters(Arguments, ClassPath, AssetPath, Label, SpawnTransform, ActorClass, StaticMesh, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    // Call Modify on the target level before spawning
    ULevel* CurrentLevel = World->GetCurrentLevel();
    if (CurrentLevel)
    {
        CurrentLevel->Modify();
    }

    FActorSpawnParameters SpawnParams;
    SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AActor* SpawnedActor = World->SpawnActor<AActor>(ActorClass, SpawnTransform, SpawnParams);
    if (!SpawnedActor)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Failed to spawn actor of class '%s'."), *ActorClass->GetName()));
    }

    if (StaticMesh)
    {
        if (AStaticMeshActor* SMA = Cast<AStaticMeshActor>(SpawnedActor))
        {
            if (SMA->GetStaticMeshComponent())
            {
                SMA->GetStaticMeshComponent()->Modify();
                SMA->GetStaticMeshComponent()->SetStaticMesh(StaticMesh);
            }
        }
    }

    if (!Label.IsEmpty())
    {
        SpawnedActor->SetActorLabel(Label);
    }

    SpawnedActor->PostEditMove(true);

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("actor_label"), SpawnedActor->GetActorLabel());
    Data->SetStringField(TEXT("actor_path"), SpawnedActor->GetPathName());
    Data->SetStringField(TEXT("class_name"), ActorClass->GetName());

    const FString Summary = FString::Printf(TEXT("Spawned actor '%s' of class '%s' at location %s."),
        *SpawnedActor->GetActorLabel(), *ActorClass->GetName(), *SpawnTransform.GetLocation().ToString());
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolSpawnActor::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString ClassPath, AssetPath, Label, Error;
    FTransform SpawnTransform;
    UClass* ActorClass = nullptr;
    UStaticMesh* StaticMesh = nullptr;

    if (!ParseSpawnParameters(Arguments, ClassPath, AssetPath, Label, SpawnTransform, ActorClass, StaticMesh, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    const FString FinalLabel = Label.IsEmpty() ? ActorClass->GetName() : Label;

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), FinalLabel);
    Change->SetStringField(TEXT("field"), TEXT("spawn"));

    TSharedRef<FJsonObject> AfterObj = MakeShared<FJsonObject>();
    AfterObj->SetStringField(TEXT("class"), ActorClass->GetName());
    AfterObj->SetStringField(TEXT("location"), SpawnTransform.GetLocation().ToString());
    Change->SetObjectField(TEXT("after"), AfterObj);
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would spawn actor '%s' of class '%s' at %s."),
        *FinalLabel, *ActorClass->GetName(), *SpawnTransform.GetLocation().ToString());
    return FNexusToolResult::Ok(RootData, Summary);
}
