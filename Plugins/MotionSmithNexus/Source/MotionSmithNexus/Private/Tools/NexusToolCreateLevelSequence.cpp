#include "Tools/NexusToolCreateLevelSequence.h"
#include "Editor.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolCreateLevelSequence::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> PathProp = MakeShared<FJsonObject>();
    PathProp->SetStringField(TEXT("type"), TEXT("string"));
    PathProp->SetStringField(TEXT("description"), TEXT("Asset path for the new LevelSequence, e.g. '/Game/Cinematics/LS_MySequence'."));
    Properties->SetObjectField(TEXT("sequence_path"), PathProp);

    TSharedPtr<FJsonObject> FpsProp = MakeShared<FJsonObject>();
    FpsProp->SetStringField(TEXT("type"), TEXT("number"));
    FpsProp->SetStringField(TEXT("description"), TEXT("Display frame rate (e.g. 24, 30, 60; default 30)."));
    Properties->SetObjectField(TEXT("fps"), FpsProp);

    TSharedPtr<FJsonObject> StartProp = MakeShared<FJsonObject>();
    StartProp->SetStringField(TEXT("type"), TEXT("number"));
    StartProp->SetStringField(TEXT("description"), TEXT("Playback start frame (default: 0)."));
    Properties->SetObjectField(TEXT("start_frame"), StartProp);

    TSharedPtr<FJsonObject> EndProp = MakeShared<FJsonObject>();
    EndProp->SetStringField(TEXT("type"), TEXT("number"));
    EndProp->SetStringField(TEXT("description"), TEXT("Playback end frame (default: 120)."));
    Properties->SetObjectField(TEXT("end_frame"), EndProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("sequence_path")));
    Schema->SetArrayField(TEXT("required"), Required);

    return Schema;
}

static bool ParseSequenceParams(
    const TSharedPtr<FJsonObject>& Arguments,
    FString& OutPath,
    FString& OutPackagePath,
    FString& OutAssetName,
    double& OutFps,
    int32& OutStartFrame,
    int32& OutEndFrame,
    FString& OutError)
{
    if (!Arguments.IsValid())
    {
        OutError = TEXT("Missing arguments.");
        return false;
    }

    Arguments->TryGetStringField(TEXT("sequence_path"), OutPath);
    OutPath = OutPath.TrimStartAndEnd();

    if (OutPath.IsEmpty())
    {
        OutError = TEXT("'sequence_path' is required.");
        return false;
    }

    OutPackagePath = FPackageName::GetLongPackagePath(OutPath);
    OutAssetName = FPackageName::GetShortName(OutPath);

    if (OutPackagePath.IsEmpty() || OutAssetName.IsEmpty())
    {
        OutError = FString::Printf(TEXT("Invalid sequence path '%s'."), *OutPath);
        return false;
    }

    if (FPackageName::DoesPackageExist(OutPath))
    {
        OutError = FString::Printf(TEXT("Asset already exists at '%s'."), *OutPath);
        return false;
    }

    OutFps = 30.0;
    Arguments->TryGetNumberField(TEXT("fps"), OutFps);
    if (OutFps <= 0.0) OutFps = 30.0;

    double StartNum = 0.0;
    Arguments->TryGetNumberField(TEXT("start_frame"), StartNum);
    OutStartFrame = FMath::RoundToInt(StartNum);

    double EndNum = 120.0;
    Arguments->TryGetNumberField(TEXT("end_frame"), EndNum);
    OutEndFrame = FMath::RoundToInt(EndNum);

    if (OutEndFrame <= OutStartFrame)
    {
        OutEndFrame = OutStartFrame + 120;
    }

    return true;
}

FNexusToolResult FNexusToolCreateLevelSequence::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString SequencePath, PackagePath, AssetName, Error;
    double Fps = 30.0;
    int32 StartFrame = 0, EndFrame = 120;

    if (!ParseSequenceParams(Arguments, SequencePath, PackagePath, AssetName, Fps, StartFrame, EndFrame, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    UPackage* Package = CreatePackage(*SequencePath);
    if (!Package)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Failed to create package '%s'."), *SequencePath));
    }
    Package->Modify();

    ULevelSequence* NewSeq = NewObject<ULevelSequence>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
    if (!NewSeq)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Failed to instantiate ULevelSequence at '%s'."), *SequencePath));
    }

    NewSeq->Initialize();
    UMovieScene* MovieScene = NewSeq->GetMovieScene();
    if (MovieScene)
    {
        MovieScene->Modify();
        const FFrameRate DisplayRate(FMath::RoundToInt(Fps), 1);
        MovieScene->SetDisplayRate(DisplayRate);

        const FFrameRate TickResolution = MovieScene->GetTickResolution();
        const FFrameNumber StartTick = FFrameRate::TransformTime(FFrameTime(StartFrame), DisplayRate, TickResolution).FloorToFrame();
        const FFrameNumber EndTick = FFrameRate::TransformTime(FFrameTime(EndFrame), DisplayRate, TickResolution).FloorToFrame();
        MovieScene->SetPlaybackRange(StartTick, (EndTick - StartTick).Value);
    }

    FAssetRegistryModule::AssetCreated(NewSeq);
    NewSeq->MarkPackageDirty();

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("sequence_path"), SequencePath);
    Data->SetStringField(TEXT("asset_name"), AssetName);
    Data->SetNumberField(TEXT("fps"), Fps);
    Data->SetNumberField(TEXT("start_frame"), StartFrame);
    Data->SetNumberField(TEXT("end_frame"), EndFrame);

    const FString Summary = FString::Printf(TEXT("Created LevelSequence at '%s' (%.1f fps, frames %d..%d)."),
        *SequencePath, Fps, StartFrame, EndFrame);
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolCreateLevelSequence::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString SequencePath, PackagePath, AssetName, Error;
    double Fps = 30.0;
    int32 StartFrame = 0, EndFrame = 120;

    if (!ParseSequenceParams(Arguments, SequencePath, PackagePath, AssetName, Fps, StartFrame, EndFrame, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), SequencePath);
    Change->SetStringField(TEXT("field"), TEXT("create_level_sequence"));

    TSharedRef<FJsonObject> AfterObj = MakeShared<FJsonObject>();
    AfterObj->SetNumberField(TEXT("fps"), Fps);
    AfterObj->SetNumberField(TEXT("start_frame"), StartFrame);
    AfterObj->SetNumberField(TEXT("end_frame"), EndFrame);
    Change->SetObjectField(TEXT("after"), AfterObj);
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would create LevelSequence at '%s' (%.1f fps, frames %d..%d)."),
        *SequencePath, Fps, StartFrame, EndFrame);
    return FNexusToolResult::Ok(RootData, Summary);
}
