#include "Tools/NexusToolGetRecentLogErrors.h"
#include "Editor/NexusEditorContext.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolGetRecentLogErrors::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> LimitProp = MakeShared<FJsonObject>();
    LimitProp->SetStringField(TEXT("type"), TEXT("integer"));
    LimitProp->SetStringField(TEXT("description"), TEXT("Maximum number of recent entries to return (default 20, max 200)."));
    Properties->SetObjectField(TEXT("limit"), LimitProp);

    TSharedPtr<FJsonObject> LevelProp = MakeShared<FJsonObject>();
    LevelProp->SetStringField(TEXT("type"), TEXT("string"));
    LevelProp->SetStringField(TEXT("description"), TEXT("Filter by log severity: 'all', 'error', or 'warning' (default: 'all')."));
    Properties->SetObjectField(TEXT("level"), LevelProp);

    TSharedPtr<FJsonObject> CategoryProp = MakeShared<FJsonObject>();
    CategoryProp->SetStringField(TEXT("type"), TEXT("string"));
    CategoryProp->SetStringField(TEXT("description"), TEXT("Optional log category filter (e.g. 'LogBlueprint', 'LogEditor')."));
    Properties->SetObjectField(TEXT("category"), CategoryProp);

    Schema->SetObjectField(TEXT("properties"), Properties);
    return Schema;
}

FNexusToolResult FNexusToolGetRecentLogErrors::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    int32 Limit = 20;
    FString LevelFilter = TEXT("all");
    FString CategoryFilter;

    if (Arguments.IsValid())
    {
        int32 ParsedLimit = 20;
        if (Arguments->TryGetNumberField(TEXT("limit"), ParsedLimit))
        {
            Limit = FMath::Clamp(ParsedLimit, 1, 200);
        }

        Arguments->TryGetStringField(TEXT("level"), LevelFilter);
        LevelFilter = LevelFilter.ToLower().TrimStartAndEnd();

        Arguments->TryGetStringField(TEXT("category"), CategoryFilter);
        CategoryFilter = CategoryFilter.TrimStartAndEnd();
    }

    const TArray<TSharedPtr<FJsonValue>> AllErrors = FNexusEditorContext::CaptureOutputErrors();

    TArray<TSharedPtr<FJsonValue>> FilteredEntries;
    for (int32 Index = AllErrors.Num() - 1; Index >= 0; --Index)
    {
        const TSharedPtr<FJsonValue>& Value = AllErrors[Index];
        if (!Value.IsValid()) continue;
        const TSharedPtr<FJsonObject> Obj = Value->AsObject();
        if (!Obj.IsValid()) continue;

        const FString EntryLevel = Obj->GetStringField(TEXT("level")).ToLower();
        const FString EntryCategory = Obj->GetStringField(TEXT("category"));

        if (LevelFilter == TEXT("error") && EntryLevel != TEXT("error"))
        {
            continue;
        }
        else if (LevelFilter == TEXT("warning") && EntryLevel != TEXT("warning"))
        {
            continue;
        }

        if (!CategoryFilter.IsEmpty() && !EntryCategory.Contains(CategoryFilter))
        {
            continue;
        }

        FilteredEntries.Insert(Value, 0); // Keep chronological order
        if (FilteredEntries.Num() >= Limit)
        {
            break;
        }
    }

    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetArrayField(TEXT("entries"), FilteredEntries);
    Data->SetNumberField(TEXT("count"), FilteredEntries.Num());

    return FNexusToolResult::Ok(
        Data,
        FString::Printf(TEXT("Retrieved %d recent log entries (filtered from %d captured entries)"), FilteredEntries.Num(), AllErrors.Num())
    );
}
