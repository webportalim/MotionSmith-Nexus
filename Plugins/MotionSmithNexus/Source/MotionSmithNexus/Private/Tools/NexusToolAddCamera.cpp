#include "Tools/NexusToolAddCamera.h"
#include "Editor.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "MovieScene.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/SoftObjectPath.h"

TSharedPtr<FJsonObject> FNexusToolAddCamera::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> NameProp = MakeShared<FJsonObject>();
    NameProp->SetStringField(TEXT("type"), TEXT("string"));
    NameProp->SetStringField(TEXT("description"), TEXT("Optional camera label, default 'CineCameraActor'."));
    Properties->SetObjectField(TEXT("camera_name"), NameProp);

    TSharedPtr<FJsonObject> SeqProp = MakeShared<FJsonObject>();
    SeqProp->SetStringField(TEXT("type"), TEXT("string"));
    SeqProp->SetStringField(TEXT("description"), TEXT("Optional sequence path to bind to."));
    Properties->SetObjectField(TEXT("sequence_path"), SeqProp);

    TSharedPtr<FJsonObject> LocProp = MakeShared<FJsonObject>();
    LocProp->SetStringField(TEXT("type"), TEXT("object"));
    LocProp->SetStringField(TEXT("description"), TEXT("Optional camera location {x, y, z}."));
    Properties->SetObjectField(TEXT("location"), LocProp);

    TSharedPtr<FJsonObject> RotProp = MakeShared<FJsonObject>();
    RotProp->SetStringField(TEXT("type"), TEXT("object"));
    RotProp->SetStringField(TEXT("description"), TEXT("Optional camera rotation {pitch, yaw, roll} or {x, y, z}."));
    Properties->SetObjectField(TEXT("rotation"), RotProp);

    TSharedPtr<FJsonObject> FocalProp = MakeShared<FJsonObject>();
    FocalProp->SetStringField(TEXT("type"), TEXT("number"));
    FocalProp->SetStringField(TEXT("description"), TEXT("Camera focal length in mm (default: 35.0)."));
    Properties->SetObjectField(TEXT("focal_length"), FocalProp);

    TSharedPtr<FJsonObject> BindProp = MakeShared<FJsonObject>();
    BindProp->SetStringField(TEXT("type"), TEXT("boolean"));
    BindProp->SetStringField(TEXT("description"), TEXT("Whether to bind to the active or specified LevelSequence (default: true)."));
    Properties->SetObjectField(TEXT("bind_to_sequence"), BindProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    INexusEditorTool::AddArgumentAlias(Schema, TEXT("camera_name"), TEXT("actor"));
    return Schema;
}

static void ParseCameraTransformAndSettings(
    const TSharedPtr<FJsonObject>& Arguments,
    FString& OutName,
    FString& OutSeqPath,
    FTransform& OutTransform,
    float& OutFocalLength,
    bool& OutBindToSeq)
{
    OutName = TEXT("CineCameraActor");
    if (Arguments.IsValid())
    {
        INexusEditorTool::TryGetArgument(Arguments, TEXT("camera_name"), TEXT("actor"), OutName);
        Arguments->TryGetStringField(TEXT("sequence_path"), OutSeqPath);
    }
    OutName = OutName.TrimStartAndEnd();
    if (OutName.IsEmpty()) OutName = TEXT("CineCameraActor");

    FVector Location = FVector::ZeroVector;
    FRotator Rotation = FRotator::ZeroRotator;

    if (Arguments.IsValid())
    {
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

        double FocalNum = 35.0;
        if (Arguments->TryGetNumberField(TEXT("focal_length"), FocalNum) && FocalNum > 0.0)
        {
            OutFocalLength = static_cast<float>(FocalNum);
        }
        else
        {
            OutFocalLength = 35.0f;
        }

        OutBindToSeq = true;
        Arguments->TryGetBoolField(TEXT("bind_to_sequence"), OutBindToSeq);
    }
    else
    {
        OutFocalLength = 35.0f;
        OutBindToSeq = true;
    }

    OutTransform = FTransform(Rotation, Location, FVector::OneVector);
}

FNexusToolResult FNexusToolAddCamera::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!GEditor) return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));
    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World) return FNexusToolResult::Fail(TEXT("No active editor world found."));

    FString CameraName, SeqPath;
    FTransform Transform;
    float FocalLength = 35.0f;
    bool bBindToSeq = true;

    ParseCameraTransformAndSettings(Arguments, CameraName, SeqPath, Transform, FocalLength, bBindToSeq);

    ULevel* Level = World->GetCurrentLevel();
    if (Level) Level->Modify();

    FActorSpawnParameters SpawnParams;
    SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ACineCameraActor* CameraActor = World->SpawnActor<ACineCameraActor>(ACineCameraActor::StaticClass(), Transform, SpawnParams);
    if (!CameraActor)
    {
        return FNexusToolResult::Fail(TEXT("Failed to spawn ACineCameraActor."));
    }

    CameraActor->SetActorLabel(CameraName);
    if (CameraActor->GetCineCameraComponent())
    {
        CameraActor->GetCineCameraComponent()->Modify();
        CameraActor->GetCineCameraComponent()->CurrentFocalLength = FocalLength;
    }
    CameraActor->PostEditMove(true);

    FGuid BindingGuid;
    FString BoundSeqName;

    if (bBindToSeq)
    {
        ULevelSequence* TargetSequence = nullptr;
        if (!SeqPath.IsEmpty())
        {
            TargetSequence = Cast<ULevelSequence>(FSoftObjectPath(SeqPath).TryLoad());
            if (!TargetSequence) TargetSequence = LoadObject<ULevelSequence>(nullptr, *SeqPath);
        }
        else
        {
            if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
            {
                for (UObject* Asset : AssetEditorSubsystem->GetAllEditedAssets())
                {
                    if (ULevelSequence* Seq = Cast<ULevelSequence>(Asset))
                    {
                        TargetSequence = Seq;
                        break;
                    }
                }
            }
            if (!TargetSequence)
            {
                for (TActorIterator<ALevelSequenceActor> It(World); It; ++It)
                {
                    if (It->GetSequence())
                    {
                        TargetSequence = Cast<ULevelSequence>(It->GetSequence());
                        if (TargetSequence) break;
                    }
                }
            }
        }

        if (TargetSequence && TargetSequence->GetMovieScene())
        {
            TargetSequence->Modify();
            UMovieScene* MovieScene = TargetSequence->GetMovieScene();
            MovieScene->Modify();
            CameraActor->Modify();

            BindingGuid = MovieScene->AddPossessable(CameraActor->GetActorLabel(), CameraActor->GetClass());
            TargetSequence->BindPossessableObject(BindingGuid, *CameraActor, World);
            MovieScene->MarkAsChanged();
            TargetSequence->MarkPackageDirty();
            BoundSeqName = TargetSequence->GetName();
        }
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("camera_name"), CameraActor->GetActorLabel());
    Data->SetStringField(TEXT("camera_path"), CameraActor->GetPathName());
    Data->SetNumberField(TEXT("focal_length"), FocalLength);
    if (BindingGuid.IsValid())
    {
        Data->SetStringField(TEXT("binding_guid"), BindingGuid.ToString());
        Data->SetStringField(TEXT("sequence"), BoundSeqName);
    }

    const FString Summary = BindingGuid.IsValid() ?
        FString::Printf(TEXT("Added CineCameraActor '%s' (focal length: %.1fmm) and bound to sequence '%s'."), *CameraActor->GetActorLabel(), FocalLength, *BoundSeqName) :
        FString::Printf(TEXT("Added CineCameraActor '%s' (focal length: %.1fmm)."), *CameraActor->GetActorLabel(), FocalLength);

    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolAddCamera::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString CameraName, SeqPath;
    FTransform Transform;
    float FocalLength = 35.0f;
    bool bBindToSeq = true;

    ParseCameraTransformAndSettings(Arguments, CameraName, SeqPath, Transform, FocalLength, bBindToSeq);

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), CameraName);
    Change->SetStringField(TEXT("field"), TEXT("add_camera"));

    TSharedRef<FJsonObject> AfterObj = MakeShared<FJsonObject>();
    AfterObj->SetStringField(TEXT("location"), Transform.GetLocation().ToString());
    AfterObj->SetNumberField(TEXT("focal_length"), FocalLength);
    AfterObj->SetBoolField(TEXT("bind_to_sequence"), bBindToSeq);
    Change->SetObjectField(TEXT("after"), AfterObj);
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would add CineCameraActor '%s' (focal length: %.1fmm)."),
        *CameraName, FocalLength);
    return FNexusToolResult::Ok(RootData, Summary);
}
