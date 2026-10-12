#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * Tool risk classification for permissions and user approval workflows.
 */
enum class ENexusToolClass : uint8
{
    /** Read-only tool, captures context without changing state. Can run automatically. */
    Read,

    /** Modifies assets, actors or editor state. Requires FScopedTransaction and approval if policy mandates. */
    Write,

    /** Destructive modifications (delete actor/asset, overwrite). Strict approval required. */
    Destructive
};

/**
 * Structured execution result of an Editor tool.
 */
struct FNexusToolResult
{
    /** Whether the tool ran successfully */
    bool bSuccess = false;

    /** Machine-readable output data (payload) */
    TSharedPtr<FJsonObject> Data;

    /** Human-readable explanation or summary */
    FString Summary;

    /** Error message on failure */
    FString Error;

    static FNexusToolResult Ok(TSharedPtr<FJsonObject> InData, const FString& InSummary = FString())
    {
        FNexusToolResult Result;
        Result.bSuccess = true;
        Result.Data = InData.IsValid() ? InData : MakeShared<FJsonObject>();
        Result.Summary = InSummary;
        return Result;
    }

    static FNexusToolResult Fail(const FString& InError)
    {
        FNexusToolResult Result;
        Result.bSuccess = false;
        Result.Data = MakeShared<FJsonObject>();
        Result.Error = InError;
        Result.Summary = InError;
        return Result;
    }

    TSharedRef<FJsonObject> ToJsonObject() const
    {
        TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
        Object->SetBoolField(TEXT("success"), bSuccess);
        if (Data.IsValid())
        {
            Object->SetObjectField(TEXT("data"), Data);
        }
        Object->SetStringField(TEXT("summary"), Summary);
        if (!bSuccess && !Error.IsEmpty())
        {
            Object->SetStringField(TEXT("error"), Error);
        }
        return Object;
    }
};

/**
 * Base interface for an executable Editor Tool in MotionSmith Nexus.
 */
class INexusEditorTool : public TSharedFromThis<INexusEditorTool>
{
public:
    virtual ~INexusEditorTool() = default;

    /** Unique tool name (e.g. "get_selection") */
    virtual FString GetName() const = 0;

    /** Description of purpose, behavior and usage hints */
    virtual FString GetDescription() const = 0;

    /** Risk classification (Read, Write, Destructive) */
    virtual ENexusToolClass GetClass() const = 0;

    /** JSON Schema for tool input arguments */
    virtual TSharedPtr<FJsonObject> GetInputSchema() const = 0;

    /** One-release input compatibility; an explicitly supplied canonical field takes precedence. */
    static bool TryGetArgument(const TSharedPtr<FJsonObject>& Arguments, const TCHAR* Canonical, const TCHAR* Legacy, FString& Value)
    {
        if (!Arguments) return false;
        return Arguments->TryGetStringField(Arguments->HasField(Canonical) ? Canonical : Legacy, Value);
    }

    /** Advertise the canonical field and a deprecated alias, retaining either-name required semantics. */
    static void AddArgumentAlias(const TSharedPtr<FJsonObject>& Schema, const TCHAR* Canonical, const TCHAR* Legacy)
    {
        const auto Properties = Schema->GetObjectField(TEXT("properties"));
        const TSharedPtr<FJsonObject>* Property;
        if (!Properties->TryGetObjectField(Canonical, Property) && !Properties->TryGetObjectField(Legacy, Property)) return;
        const auto CanonicalProperty = *Property;
        Properties->SetObjectField(Canonical, CanonicalProperty);
        auto Alias = MakeShared<FJsonObject>();
        Alias->SetStringField(TEXT("type"), TEXT("string"));
        Alias->SetBoolField(TEXT("deprecated"), true);
        Alias->SetStringField(TEXT("description"), FString::Printf(TEXT("Deprecated alias for '%s'; retained for one release."), Canonical));
        Properties->SetObjectField(Legacy, Alias);
        const TArray<TSharedPtr<FJsonValue>>* Required;
        if (!Schema->TryGetArrayField(TEXT("required"), Required)) return;
        TArray<TSharedPtr<FJsonValue>> Remaining;
        bool bRequired = false;
        for (const auto& Field : *Required)
        {
            if (Field->AsString() == Canonical || Field->AsString() == Legacy) bRequired = true;
            else Remaining.Add(Field);
        }
        if (!bRequired) return;
        Schema->SetArrayField(TEXT("required"), Remaining);
        TArray<TSharedPtr<FJsonValue>> Alternatives;
        for (const TCHAR* Name : {Canonical, Legacy})
        {
            auto Option = MakeShared<FJsonObject>();
            Option->SetArrayField(TEXT("required"), {MakeShared<FJsonValueString>(Name)});
            Alternatives.Add(MakeShared<FJsonValueObject>(Option));
        }
        auto Constraint = MakeShared<FJsonObject>();
        Constraint->SetArrayField(TEXT("anyOf"), Alternatives);
        const TArray<TSharedPtr<FJsonValue>>* Existing;
        TArray<TSharedPtr<FJsonValue>> Constraints;
        if (Schema->TryGetArrayField(TEXT("allOf"), Existing)) Constraints = *Existing;
        Constraints.Add(MakeShared<FJsonValueObject>(Constraint));
        Schema->SetArrayField(TEXT("allOf"), Constraints);
    }

    /** Top-level arguments that identify content modified by this tool, not read sources or Actor/class references.
     * Override for tools with different write targets. These defaults cover the existing content-write tools.
     */
    virtual TArray<FString> GetWritePathArguments() const
    {
        if (GetClass() == ENexusToolClass::Read) return {};
        TArray<FString> Targets = {TEXT("sequence_path"), TEXT("destination_path"), TEXT("blueprint_path"), TEXT("packages")};
        // Renaming moves the source itself; duplicating only reads its source.
        if (GetName() == TEXT("rename_asset")) Targets.Add(TEXT("source_path"));
        if (GetName() == TEXT("create_blueprint") || GetName() == TEXT("compile_blueprint") || GetName() == TEXT("add_blueprint_variable") || GetName() == TEXT("add_blueprint_function_call"))
            Targets.Add(TEXT("asset_path")); // blueprint_path remains a protected compatibility alias.
        return Targets;
    }

    /**
     * Executes the tool synchronously on the Game Thread.
     * @param Arguments Parsed JSON arguments passed to the tool.
     * @return Execution result with payload or error.
     */
    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) = 0;

    /** True when Preview() describes the change a Write/Destructive call would make. */
    virtual bool SupportsPreview() const { return false; }

    /**
     * Describes, without modifying anything, what Execute() would change. Shown on the approval card.
     * Contract: Data = { "changes": [ { "target": string, "field": string, "before": any, "after": any } ] }.
     * Runs on the Game Thread outside any transaction; must not call Modify() or change state.
     */
    virtual FNexusToolResult Preview(const TSharedPtr<FJsonObject>& Arguments)
    {
        return FNexusToolResult::Fail(TEXT("Preview is not supported by this tool."));
    }
};
