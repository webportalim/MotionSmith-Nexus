#include "Tools/NexusToolSearchAssets.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "UObject/Class.h"
#include "Dom/JsonObject.h"

TSharedPtr<FJsonObject> FNexusToolSearchAssets::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> PathProp = MakeShared<FJsonObject>();
    PathProp->SetStringField(TEXT("type"), TEXT("string"));
    PathProp->SetStringField(TEXT("description"), TEXT("Package path prefix to search under (e.g. '/Game', '/Game/Maps'). Default is '/Game'."));
    Properties->SetObjectField(TEXT("path"), PathProp);

    TSharedPtr<FJsonObject> ClassProp = MakeShared<FJsonObject>();
    ClassProp->SetStringField(TEXT("type"), TEXT("string"));
    ClassProp->SetStringField(TEXT("description"), TEXT("Optional asset class filter (e.g. 'StaticMesh', 'Blueprint', 'LevelSequence', 'Material')."));
    Properties->SetObjectField(TEXT("class_name"), ClassProp);

    TSharedPtr<FJsonObject> NameProp = MakeShared<FJsonObject>();
    NameProp->SetStringField(TEXT("type"), TEXT("string"));
    NameProp->SetStringField(TEXT("description"), TEXT("Optional asset name substring filter."));
    Properties->SetObjectField(TEXT("name_filter"), NameProp);

    TSharedPtr<FJsonObject> LimitProp = MakeShared<FJsonObject>();
    LimitProp->SetStringField(TEXT("type"), TEXT("integer"));
    LimitProp->SetStringField(TEXT("description"), TEXT("Maximum number of results to return (default 50, max 200)."));
    Properties->SetObjectField(TEXT("limit"), LimitProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    return Schema;
}

FNexusToolResult FNexusToolSearchAssets::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

    FString Path = TEXT("/Game");
    FString ClassName;
    FString NameFilter;
    int32 Limit = 50;

    if (Arguments.IsValid())
    {
        if (Arguments->HasField(TEXT("path")))
        {
            Path = Arguments->GetStringField(TEXT("path")).TrimStartAndEnd();
            if (Path.IsEmpty()) Path = TEXT("/Game");
        }
        Arguments->TryGetStringField(TEXT("class_name"), ClassName);
        Arguments->TryGetStringField(TEXT("name_filter"), NameFilter);
        double LimitNum = 50.0;
        if (Arguments->TryGetNumberField(TEXT("limit"), LimitNum))
        {
            Limit = FMath::Clamp(static_cast<int32>(LimitNum), 1, 200);
        }
    }

    FARFilter Filter;
    Filter.bRecursivePaths = true;
    Filter.PackagePaths.Add(FName(*Path));

    if (!ClassName.IsEmpty())
    {
        FTopLevelAssetPath ClassPath = UClass::TryConvertShortTypeNameToPathName<UClass>(ClassName);
        if (ClassPath.IsNull())
        {
            if (UClass* FoundClass = UClass::TryFindTypeSlow<UClass>(ClassName))
            {
                ClassPath = FoundClass->GetClassPathName();
            }
        }
        if (ClassPath.IsNull())
        {
            ClassPath = FTopLevelAssetPath(TEXT("/Script/Engine"), FName(*ClassName));
        }

        Filter.ClassPaths.Add(ClassPath);
        Filter.bRecursiveClasses = true;
    }

    TArray<FAssetData> AssetDataList;
    AssetRegistry.GetAssets(Filter, AssetDataList);

    TArray<TSharedPtr<FJsonValue>> MatchedAssets;
    int32 TotalMatched = 0;

    for (const FAssetData& Asset : AssetDataList)
    {
        const FString AssetName = Asset.AssetName.ToString();
        if (!NameFilter.IsEmpty() && !AssetName.Contains(NameFilter, ESearchCase::IgnoreCase))
        {
            continue;
        }

        // Double check class filter
        if (!ClassName.IsEmpty())
        {
            const FString ActualClass = Asset.AssetClassPath.GetAssetName().ToString();
            const FString FullClass = Asset.AssetClassPath.ToString();
            if (!ActualClass.Contains(ClassName, ESearchCase::IgnoreCase) && !FullClass.Contains(ClassName, ESearchCase::IgnoreCase))
            {
                continue;
            }
        }

        TotalMatched++;
        if (MatchedAssets.Num() < Limit)
        {
            TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
            Entry->SetStringField(TEXT("asset_name"), AssetName);
            Entry->SetStringField(TEXT("class"), Asset.AssetClassPath.ToString());
            Entry->SetStringField(TEXT("package_name"), Asset.PackageName.ToString());
            Entry->SetStringField(TEXT("object_path"), Asset.GetObjectPathString());

            MatchedAssets.Add(MakeShared<FJsonValueObject>(Entry));
        }
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetNumberField(TEXT("returned_count"), MatchedAssets.Num());
    Data->SetNumberField(TEXT("total_matched"), TotalMatched);
    Data->SetStringField(TEXT("search_path"), Path);
    Data->SetArrayField(TEXT("assets"), MatchedAssets);

    const FString Summary = FString::Printf(TEXT("Found %d asset(s) (total matched: %d) under '%s'."),
        MatchedAssets.Num(), TotalMatched, *Path);
    return FNexusToolResult::Ok(Data, Summary);
}
