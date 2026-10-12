#include "Tools/NexusToolGetAssetReferences.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Misc/PackageName.h"
#include "Dom/JsonObject.h"

TSharedPtr<FJsonObject> FNexusToolGetAssetReferences::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> AssetPathProp = MakeShared<FJsonObject>();
    AssetPathProp->SetStringField(TEXT("type"), TEXT("string"));
    AssetPathProp->SetStringField(TEXT("description"), TEXT("Package path or object path of the asset (e.g. '/Game/Maps/NexusTest', '/Game/Meshes/SM_Chair')."));
    Properties->SetObjectField(TEXT("asset_path"), AssetPathProp);

    TSharedPtr<FJsonObject> LimitProp = MakeShared<FJsonObject>();
    LimitProp->SetStringField(TEXT("type"), TEXT("integer"));
    LimitProp->SetStringField(TEXT("description"), TEXT("Maximum count for dependencies and referencers each (default 100)."));
    Properties->SetObjectField(TEXT("limit"), LimitProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> RequiredArray;
    RequiredArray.Add(MakeShared<FJsonValueString>(TEXT("asset_path")));
    Schema->SetArrayField(TEXT("required"), RequiredArray);

    return Schema;
}

FNexusToolResult FNexusToolGetAssetReferences::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    if (!Arguments.IsValid() || !Arguments->HasField(TEXT("asset_path")))
    {
        return FNexusToolResult::Fail(TEXT("Missing required parameter 'asset_path'."));
    }

    FString AssetPath = Arguments->GetStringField(TEXT("asset_path")).TrimStartAndEnd();
    if (AssetPath.IsEmpty())
    {
        return FNexusToolResult::Fail(TEXT("'asset_path' cannot be empty."));
    }

    // Convert object path to package name if needed
    FString PackageName = FPackageName::ObjectPathToPackageName(AssetPath);
    const FName PackageFName(*PackageName);

    int32 Limit = 100;
    double LimitNum = 100.0;
    if (Arguments->TryGetNumberField(TEXT("limit"), LimitNum))
    {
        Limit = FMath::Clamp(static_cast<int32>(LimitNum), 1, 500);
    }

    IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

    // 1. Dependencies (outgoing references)
    TArray<FName> DependencyNames;
    AssetRegistry.GetDependencies(PackageFName, DependencyNames, UE::AssetRegistry::EDependencyCategory::Package);

    TArray<TSharedPtr<FJsonValue>> DependenciesArray;
    for (int32 i = 0; i < DependencyNames.Num() && i < Limit; ++i)
    {
        DependenciesArray.Add(MakeShared<FJsonValueString>(DependencyNames[i].ToString()));
    }

    // 2. Referencers (incoming references)
    TArray<FName> ReferencerNames;
    AssetRegistry.GetReferencers(PackageFName, ReferencerNames, UE::AssetRegistry::EDependencyCategory::Package);

    TArray<TSharedPtr<FJsonValue>> ReferencersArray;
    for (int32 i = 0; i < ReferencerNames.Num() && i < Limit; ++i)
    {
        ReferencersArray.Add(MakeShared<FJsonValueString>(ReferencerNames[i].ToString()));
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("package_name"), PackageName);
    Data->SetNumberField(TEXT("dependencies_count"), DependencyNames.Num());
    Data->SetArrayField(TEXT("dependencies"), DependenciesArray);
    Data->SetNumberField(TEXT("referencers_count"), ReferencerNames.Num());
    Data->SetArrayField(TEXT("referencers"), ReferencersArray);

    const FString Summary = FString::Printf(TEXT("Asset '%s' has %d dependencies and %d referencers."),
        *PackageName, DependencyNames.Num(), ReferencerNames.Num());
    return FNexusToolResult::Ok(Data, Summary);
}
