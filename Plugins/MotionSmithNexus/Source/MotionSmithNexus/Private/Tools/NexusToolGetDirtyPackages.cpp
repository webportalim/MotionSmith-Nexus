#include "Tools/NexusToolGetDirtyPackages.h"
#include "Editor.h"
#include "UObject/UObjectIterator.h"
#include "UObject/Package.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolGetDirtyPackages::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> PrefixProp = MakeShared<FJsonObject>();
    PrefixProp->SetStringField(TEXT("type"), TEXT("string"));
    PrefixProp->SetStringField(TEXT("description"), TEXT("Optional path prefix filter, e.g. '/Game'."));
    Properties->SetObjectField(TEXT("filter_prefix"), PrefixProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    return Schema;
}

FNexusToolResult FNexusToolGetDirtyPackages::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    FString FilterPrefix;
    if (Arguments.IsValid())
    {
        Arguments->TryGetStringField(TEXT("filter_prefix"), FilterPrefix);
        FilterPrefix = FilterPrefix.TrimStartAndEnd();
    }

    TArray<TSharedPtr<FJsonValue>> DirtyArray;

    for (TObjectIterator<UPackage> It; It; ++It)
    {
        UPackage* Pkg = *It;
        if (!Pkg || !Pkg->IsDirty()) continue;

        const FString PkgName = Pkg->GetName();
        if (PkgName.StartsWith(TEXT("/Engine/Transient")) || PkgName.StartsWith(TEXT("/Temp/")))
        {
            continue;
        }

        if (!FilterPrefix.IsEmpty() && !PkgName.StartsWith(FilterPrefix))
        {
            continue;
        }

        TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
        Item->SetStringField(TEXT("package_name"), PkgName);
        Item->SetBoolField(TEXT("is_dirty"), true);
        DirtyArray.Add(MakeShared<FJsonValueObject>(Item));
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetArrayField(TEXT("dirty_packages"), DirtyArray);
    Data->SetNumberField(TEXT("count"), DirtyArray.Num());

    const FString Summary = FString::Printf(TEXT("Found %d dirty package(s)."), DirtyArray.Num());
    return FNexusToolResult::Ok(Data, Summary);
}
