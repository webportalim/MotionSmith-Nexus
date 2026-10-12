#include "Tools/NexusToolRenameAsset.h"
#include "Editor.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "IAssetTools.h"
#include "Misc/PackageName.h"
#include "UObject/SoftObjectPath.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolRenameAsset::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> SrcProp = MakeShared<FJsonObject>();
    SrcProp->SetStringField(TEXT("type"), TEXT("string"));
    SrcProp->SetStringField(TEXT("description"), TEXT("Source asset path, e.g. '/Game/NexusTests/OldName'."));
    Properties->SetObjectField(TEXT("source_path"), SrcProp);

    TSharedPtr<FJsonObject> DestProp = MakeShared<FJsonObject>();
    DestProp->SetStringField(TEXT("type"), TEXT("string"));
    DestProp->SetStringField(TEXT("description"), TEXT("Destination asset path, e.g. '/Game/NexusTests/NewName'."));
    Properties->SetObjectField(TEXT("destination_path"), DestProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("source_path")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("destination_path")));
    Schema->SetArrayField(TEXT("required"), Required);

    return Schema;
}

static bool ValidateRenamePaths(
    const TSharedPtr<FJsonObject>& Arguments,
    FString& OutSourcePath,
    FString& OutDestPath,
    FString& OutDestPackagePath,
    FString& OutDestName,
    UObject*& OutSourceAsset,
    FString& OutError)
{
    if (!Arguments.IsValid())
    {
        OutError = TEXT("Missing arguments.");
        return false;
    }

    Arguments->TryGetStringField(TEXT("source_path"), OutSourcePath);
    Arguments->TryGetStringField(TEXT("destination_path"), OutDestPath);
    OutSourcePath = OutSourcePath.TrimStartAndEnd();
    OutDestPath = OutDestPath.TrimStartAndEnd();

    if (OutSourcePath.IsEmpty() || OutDestPath.IsEmpty())
    {
        OutError = TEXT("'source_path' and 'destination_path' are required and cannot be empty.");
        return false;
    }

    OutSourceAsset = FSoftObjectPath(OutSourcePath).TryLoad();
    if (!OutSourceAsset)
    {
        OutSourceAsset = LoadObject<UObject>(nullptr, *OutSourcePath);
    }

    if (!OutSourceAsset)
    {
        OutError = FString::Printf(TEXT("Source asset '%s' could not be loaded."), *OutSourcePath);
        return false;
    }

    OutDestPackagePath = FPackageName::GetLongPackagePath(OutDestPath);
    OutDestName = FPackageName::GetShortName(OutDestPath);

    if (OutDestPackagePath.IsEmpty() || OutDestName.IsEmpty())
    {
        OutError = FString::Printf(TEXT("Destination path '%s' is not a valid asset path."), *OutDestPath);
        return false;
    }

    if (FPackageName::DoesPackageExist(OutDestPath))
    {
        OutError = FString::Printf(TEXT("Destination asset '%s' already exists."), *OutDestPath);
        return false;
    }

    return true;
}

FNexusToolResult FNexusToolRenameAsset::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString SourcePath, DestPath, DestPackagePath, DestName, Error;
    UObject* SourceAsset = nullptr;

    if (!ValidateRenamePaths(Arguments, SourcePath, DestPath, DestPackagePath, DestName, SourceAsset, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
    TArray<FAssetRenameData> AssetsToRename;
    AssetsToRename.Add(FAssetRenameData(SourceAsset, DestPackagePath, DestName));

    const bool bSuccess = AssetToolsModule.Get().RenameAssets(AssetsToRename);
    if (!bSuccess)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("AssetTools failed to rename asset '%s' to '%s'."), *SourcePath, *DestPath));
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("source_path"), SourcePath);
    Data->SetStringField(TEXT("destination_path"), DestPath);
    Data->SetStringField(TEXT("new_name"), DestName);

    const FString Summary = FString::Printf(TEXT("Renamed asset '%s' to '%s'."), *SourcePath, *DestPath);
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolRenameAsset::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString SourcePath, DestPath, DestPackagePath, DestName, Error;
    UObject* SourceAsset = nullptr;

    if (!ValidateRenamePaths(Arguments, SourcePath, DestPath, DestPackagePath, DestName, SourceAsset, Error))
    {
        return FNexusToolResult::Fail(Error);
    }

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), SourcePath);
    Change->SetStringField(TEXT("field"), TEXT("path"));
    Change->SetStringField(TEXT("before"), SourcePath);
    Change->SetStringField(TEXT("after"), DestPath);
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    const FString Summary = FString::Printf(TEXT("Preview: would rename asset '%s' to '%s'."), *SourcePath, *DestPath);
    return FNexusToolResult::Ok(RootData, Summary);
}
