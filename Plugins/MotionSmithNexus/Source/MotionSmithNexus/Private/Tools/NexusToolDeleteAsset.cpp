#include "Tools/NexusToolDeleteAsset.h"
#include "Bridge/NexusSettings.h"
#include "Editor.h"
#include "ObjectTools.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolDeleteAsset::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> PathProp = MakeShared<FJsonObject>();
    PathProp->SetStringField(TEXT("type"), TEXT("string"));
    PathProp->SetStringField(TEXT("description"), TEXT("Asset path to delete, e.g. '/Game/NexusTests/MyAsset'."));
    Properties->SetObjectField(TEXT("asset_path"), PathProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("asset_path")));
    Schema->SetArrayField(TEXT("required"), Required);

    return Schema;
}

static bool IsPathAllowedForDelete(const FString& PackageName)
{
    if (!FPackageName::IsValidLongPackageName(PackageName) ||
        PackageName.StartsWith(TEXT("/Engine/")) || PackageName.StartsWith(TEXT("/Script/")) ||
        PackageName.StartsWith(TEXT("/Temp/")) || PackageName.StartsWith(TEXT("/Memory/")))
    {
        return false;
    }

    for (FString Allowed : GetDefault<UNexusSettings>()->AllowedContentPaths)
    {
        Allowed = Allowed.TrimStartAndEnd();
        while (Allowed.EndsWith(TEXT("/"))) Allowed.LeftChopInline(1);
        if (!Allowed.IsEmpty() && Allowed.StartsWith(TEXT("/")) &&
            (PackageName == Allowed || PackageName.StartsWith(Allowed + TEXT("/"))))
        {
            return true;
        }
    }
    return false;
}

FNexusToolResult FNexusToolDeleteAsset::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString AssetPath;
    if (!Arguments.IsValid() || !Arguments->TryGetStringField(TEXT("asset_path"), AssetPath))
    {
        return FNexusToolResult::Fail(TEXT("'asset_path' is required."));
    }
    AssetPath = AssetPath.TrimStartAndEnd();

    const FString PackageName = FPackageName::ObjectPathToPackageName(AssetPath);
    if (!IsPathAllowedForDelete(PackageName))
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Asset '%s' is outside AllowedContentPaths."), *AssetPath));
    }

    FString PackageFilename;
    const bool bFileExists = FPackageName::DoesPackageExist(PackageName, &PackageFilename);
    UPackage* Package = FindPackage(nullptr, *PackageName);

    if (!Package && !bFileExists)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Asset '%s' could not be loaded or found."), *AssetPath));
    }

    TArray<UObject*> ObjectsToDelete;
    if (Package)
    {
        TArray<UObject*> SubObjects;
        GetObjectsWithPackage(Package, SubObjects);
        for (UObject* Obj : SubObjects)
        {
            if (Obj && Obj->IsAsset())
            {
                ObjectsToDelete.Add(Obj);
            }
        }
    }

    if (ObjectsToDelete.Num() > 0)
    {
        ObjectTools::DeleteObjectsUnchecked(ObjectsToDelete);
    }
    else if (bFileExists && !PackageFilename.IsEmpty())
    {
        IFileManager::Get().Delete(*PackageFilename);
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("asset_path"), AssetPath);
    Data->SetBoolField(TEXT("deleted"), true);

    const FString Summary = FString::Printf(TEXT("Deleted asset '%s'."), *AssetPath);
    return FNexusToolResult::Ok(Data, Summary);
}

FNexusToolResult FNexusToolDeleteAsset::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString AssetPath;
    if (!Arguments.IsValid() || !Arguments->TryGetStringField(TEXT("asset_path"), AssetPath))
    {
        return FNexusToolResult::Fail(TEXT("'asset_path' is required."));
    }
    AssetPath = AssetPath.TrimStartAndEnd();

    const FString PackageName = FPackageName::ObjectPathToPackageName(AssetPath);
    if (!IsPathAllowedForDelete(PackageName))
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Asset '%s' is outside AllowedContentPaths."), *AssetPath));
    }

    const bool bFileExists = FPackageName::DoesPackageExist(PackageName);
    UPackage* Package = FindPackage(nullptr, *PackageName);
    if (!Package && !bFileExists)
    {
        return FNexusToolResult::Fail(FString::Printf(TEXT("Asset '%s' could not be loaded or found."), *AssetPath));
    }

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), AssetPath);
    Change->SetStringField(TEXT("field"), TEXT("asset_existence"));
    Change->SetStringField(TEXT("before"), TEXT("Existing"));
    Change->SetStringField(TEXT("after"), TEXT("Deleted"));
    ChangesArray.Add(MakeShared<FJsonValueObject>(Change));

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);

    return FNexusToolResult::Ok(RootData, FString::Printf(TEXT("Preview: would delete asset '%s'."), *AssetPath));
}
