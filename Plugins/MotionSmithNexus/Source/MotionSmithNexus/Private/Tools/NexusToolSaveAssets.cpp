#include "Tools/NexusToolSaveAssets.h"
#include "Bridge/NexusSettings.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "UObject/Package.h"
#include "Misc/PackageName.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolSaveAssets::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> PkgProp = MakeShared<FJsonObject>();
    PkgProp->SetStringField(TEXT("type"), TEXT("array"));
    PkgProp->SetNumberField(TEXT("minItems"), 1);
    PkgProp->SetStringField(TEXT("description"), TEXT("Required non-empty list of explicit package names or asset paths. Only these packages may be saved; use get_dirty_packages first to discover candidates."));
    TSharedPtr<FJsonObject> PackageItem = MakeShared<FJsonObject>();
    PackageItem->SetStringField(TEXT("type"), TEXT("string"));
    PkgProp->SetObjectField(TEXT("items"), PackageItem);
    Properties->SetObjectField(TEXT("packages"), PkgProp);

    TSharedPtr<FJsonObject> DirtyProp = MakeShared<FJsonObject>();
    DirtyProp->SetStringField(TEXT("type"), TEXT("boolean"));
    DirtyProp->SetStringField(TEXT("description"), TEXT("Only save if package is dirty (default: true)."));
    Properties->SetObjectField(TEXT("only_if_dirty"), DirtyProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    Schema->SetArrayField(TEXT("required"), {MakeShared<FJsonValueString>(TEXT("packages"))});
    return Schema;
}

namespace
{
    // Match path boundaries, not raw prefixes: /Game/Allowed must not match /Game/AllowedOther.
    bool IsAllowedSavePackage(const FString& PackageName)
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

    // Shared by preview and execution. Never load packages or enumerate every dirty package.
    // Reject the whole request when any target is invalid or disallowed (no partial surprises).
    bool ResolveSavePackages(const TSharedPtr<FJsonObject>& Arguments,
                             TArray<UPackage*>& OutPackages, bool& bOnlyDirty, FString& OutError)
    {
        const TArray<TSharedPtr<FJsonValue>>* PackageValues = nullptr;
        bOnlyDirty = true;
        if (!Arguments.IsValid() || !Arguments->TryGetArrayField(TEXT("packages"), PackageValues) ||
            !PackageValues || PackageValues->Num() == 0)
        {
            OutError = TEXT("'packages' must contain explicit package or asset paths; bulk-save is not allowed.");
            return false;
        }
        if (Arguments->HasField(TEXT("only_if_dirty")) &&
            !Arguments->TryGetBoolField(TEXT("only_if_dirty"), bOnlyDirty))
        {
            OutError = TEXT("'only_if_dirty' must be a boolean.");
            return false;
        }

        for (const TSharedPtr<FJsonValue>& Value : *PackageValues)
        {
            if (!Value.IsValid() || Value->Type != EJson::String)
            {
                OutError = TEXT("Every entry in 'packages' must be a non-empty path string.");
                return false;
            }
            const FString RequestedPath = Value->AsString().TrimStartAndEnd();
            if (RequestedPath.IsEmpty())
            {
                OutError = TEXT("Empty package paths are not allowed.");
                return false;
            }
            const FString PackageName = FPackageName::ObjectPathToPackageName(RequestedPath);
            if (!IsAllowedSavePackage(PackageName))
            {
                OutError = FString::Printf(TEXT("Package '%s' is invalid or outside AllowedContentPaths."), *RequestedPath);
                return false;
            }

            UPackage* Package = FindPackage(nullptr, *PackageName);
            if (!Package)
            {
                OutError = FString::Printf(TEXT("Package '%s' is not loaded. Load it before saving."), *PackageName);
                return false;
            }
            if (!bOnlyDirty || Package->IsDirty()) OutPackages.AddUnique(Package);
        }
        return true;
    }
}

FNexusToolResult FNexusToolSaveAssets::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());
    if (!GEditor) return FNexusToolResult::Fail(TEXT("GEditor instance is not available."));

    TArray<UPackage*> PackagesToSave;
    bool bOnlyDirty = true;
    FString Error;
    if (!ResolveSavePackages(Arguments, PackagesToSave, bOnlyDirty, Error))
        return FNexusToolResult::Fail(Error);

    if (PackagesToSave.IsEmpty())
    {
        TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
        Data->SetArrayField(TEXT("saved_packages"), {});
        Data->SetNumberField(TEXT("count"), 0);
        Data->SetBoolField(TEXT("save_successful"), true);
        return FNexusToolResult::Ok(Data, TEXT("No selected packages needed saving."));
    }

    const bool bSuccess = UEditorLoadingAndSavingUtils::SavePackages(PackagesToSave, bOnlyDirty);
    TArray<TSharedPtr<FJsonValue>> SelectedNames;
    TArray<TSharedPtr<FJsonValue>> RemainingDirty;
    for (UPackage* Package : PackagesToSave)
    {
        SelectedNames.Add(MakeShared<FJsonValueString>(Package->GetName()));
        if (Package->IsDirty()) RemainingDirty.Add(MakeShared<FJsonValueString>(Package->GetName()));
    }

    const bool bFullySaved = bSuccess && RemainingDirty.IsEmpty();
    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetBoolField(TEXT("save_successful"), bFullySaved);
    Data->SetArrayField(TEXT("saved_packages"), bFullySaved ? SelectedNames : TArray<TSharedPtr<FJsonValue>>());
    Data->SetNumberField(TEXT("count"), bFullySaved ? SelectedNames.Num() : 0);
    if (!bFullySaved)
    {
        // A failed save may have written some packages. Never label clean packages as "saved" on failure.
        Data->SetArrayField(TEXT("attempted_packages"), SelectedNames);
        Data->SetArrayField(TEXT("remaining_dirty_packages"), RemainingDirty);
        FNexusToolResult Failed = FNexusToolResult::Fail(
            TEXT("SavePackages failed or some selected packages remain dirty. Partial writes may have occurred."));
        Failed.Data = Data;
        return Failed;
    }

    return FNexusToolResult::Ok(Data, FString::Printf(TEXT("Saved %d selected package(s)."), SelectedNames.Num()));
}

FNexusToolResult FNexusToolSaveAssets::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());
    TArray<UPackage*> PackagesToSave;
    bool bOnlyDirty = true;
    FString Error;
    if (!ResolveSavePackages(Arguments, PackagesToSave, bOnlyDirty, Error))
        return FNexusToolResult::Fail(Error);

    TArray<TSharedPtr<FJsonValue>> ChangesArray;
    for (UPackage* Package : PackagesToSave)
    {
        TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
        Change->SetStringField(TEXT("target"), Package->GetName());
        Change->SetStringField(TEXT("field"), TEXT("save"));
        Change->SetStringField(TEXT("before"), Package->IsDirty() ? TEXT("dirty") : TEXT("clean"));
        Change->SetStringField(TEXT("after"), TEXT("saved"));
        ChangesArray.Add(MakeShared<FJsonValueObject>(Change));
    }

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), ChangesArray);
    return FNexusToolResult::Ok(RootData,
        FString::Printf(TEXT("Preview: would save %d explicitly selected package(s)."), PackagesToSave.Num()));
}
