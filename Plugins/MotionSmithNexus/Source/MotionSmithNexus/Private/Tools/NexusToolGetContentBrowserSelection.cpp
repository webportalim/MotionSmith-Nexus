#include "Tools/NexusToolGetContentBrowserSelection.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "AssetRegistry/AssetData.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Modules/ModuleManager.h"

TSharedPtr<FJsonObject> FNexusToolGetContentBrowserSelection::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));
    Schema->SetObjectField(TEXT("properties"), MakeShared<FJsonObject>());
    return Schema;
}

FNexusToolResult FNexusToolGetContentBrowserSelection::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!FModuleManager::Get().IsModuleLoaded("ContentBrowser"))
    {
        FModuleManager::Get().LoadModule("ContentBrowser");
    }

    FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
    IContentBrowserSingleton& ContentBrowser = ContentBrowserModule.Get();

    TArray<FAssetData> SelectedAssets;
    ContentBrowser.GetSelectedAssets(SelectedAssets);

    TArray<FString> SelectedFolders;
    ContentBrowser.GetSelectedFolders(SelectedFolders);

    const FContentBrowserItemPath CurrentItemPath = ContentBrowser.GetCurrentPath();
    // GetInternalPathString() asserts when the path has no internal part (e.g. no Content Browser focused yet).
    const FName CurrentPathName = CurrentItemPath.HasInternalPath() ? CurrentItemPath.GetInternalPathName() : CurrentItemPath.GetVirtualPathName();
    const FString CurrentPath = CurrentPathName.IsNone() ? FString() : CurrentPathName.ToString();

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("current_path"), CurrentPath);
    Data->SetNumberField(TEXT("selected_assets_count"), SelectedAssets.Num());
    Data->SetNumberField(TEXT("selected_folders_count"), SelectedFolders.Num());

    TArray<TSharedPtr<FJsonValue>> AssetsArray;
    for (const FAssetData& Asset : SelectedAssets)
    {
        TSharedRef<FJsonObject> AssetObj = MakeShared<FJsonObject>();
        AssetObj->SetStringField(TEXT("asset_name"), Asset.AssetName.ToString());
        AssetObj->SetStringField(TEXT("class"), Asset.AssetClassPath.ToString());
        AssetObj->SetStringField(TEXT("package_name"), Asset.PackageName.ToString());
        AssetObj->SetStringField(TEXT("object_path"), Asset.GetObjectPathString());
        AssetsArray.Add(MakeShared<FJsonValueObject>(AssetObj));
    }
    Data->SetArrayField(TEXT("selected_assets"), AssetsArray);

    TArray<TSharedPtr<FJsonValue>> FoldersArray;
    for (const FString& Folder : SelectedFolders)
    {
        FoldersArray.Add(MakeShared<FJsonValueString>(Folder));
    }
    Data->SetArrayField(TEXT("selected_folders"), FoldersArray);

    const FString Summary = FString::Printf(TEXT("Content Browser selection: %d asset(s), %d folder(s) (current path: '%s')."),
        SelectedAssets.Num(), SelectedFolders.Num(), *CurrentPath);

    return FNexusToolResult::Ok(Data, Summary);
}
