#include "Tools/NexusToolSetActorProperty.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Components/ActorComponent.h"
#include "UObject/UnrealType.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonObject> FNexusToolSetActorProperty::GetInputSchema() const
{
    TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
    Schema->SetStringField(TEXT("type"), TEXT("object"));

    TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

    TSharedPtr<FJsonObject> ActorProp = MakeShared<FJsonObject>();
    ActorProp->SetStringField(TEXT("type"), TEXT("string"));
    ActorProp->SetStringField(TEXT("description"), TEXT("Actor path name, label, or name."));
    Properties->SetObjectField(TEXT("actor"), ActorProp);

    TSharedPtr<FJsonObject> PropNameProp = MakeShared<FJsonObject>();
    PropNameProp->SetStringField(TEXT("type"), TEXT("string"));
    PropNameProp->SetStringField(TEXT("description"), TEXT("Name of the editable property to set."));
    Properties->SetObjectField(TEXT("property_name"), PropNameProp);

    TSharedPtr<FJsonObject> ValProp = MakeShared<FJsonObject>();
    ValProp->SetStringField(TEXT("description"), TEXT("New value for the property (string, number, boolean, or formatted struct/vector)."));
    Properties->SetObjectField(TEXT("value"), ValProp);

    Schema->SetObjectField(TEXT("properties"), Properties);

    TArray<TSharedPtr<FJsonValue>> Required;
    Required.Add(MakeShared<FJsonValueString>(TEXT("actor")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("property_name")));
    Required.Add(MakeShared<FJsonValueString>(TEXT("value")));
    Schema->SetArrayField(TEXT("required"), Required);

    INexusEditorTool::AddArgumentAlias(Schema, TEXT("actor"), TEXT("actor_path"));
    return Schema;
}

static bool ResolveTargetProperty(
    AActor* Actor,
    const FString& InPropertyName,
    UObject*& OutContainer,
    FProperty*& OutProperty)
{
    OutContainer = nullptr;
    OutProperty = nullptr;

    if (!Actor) return false;

    // Check Actor's own class
    OutProperty = Actor->GetClass()->FindPropertyByName(*InPropertyName);
    if (OutProperty)
    {
        OutContainer = Actor;
        return true;
    }

    // Check RootComponent if actor didn't have it
    if (Actor->GetRootComponent())
    {
        OutProperty = Actor->GetRootComponent()->GetClass()->FindPropertyByName(*InPropertyName);
        if (OutProperty)
        {
            OutContainer = Actor->GetRootComponent();
            return true;
        }
    }

    return false;
}

// Preview and execution use the same property restrictions, actor lookup and parsing.
static bool IsEditableInstanceProperty(const FProperty* Property)
{
    return Property && Property->ArrayDim == 1 &&
        Property->HasAnyPropertyFlags(CPF_Edit) &&
        !Property->HasAnyPropertyFlags(CPF_EditConst | CPF_DisableEditOnInstance |
                                       CPF_Deprecated | CPF_Transient | CPF_InstancedReference);
}

static bool ResolveActorAndProperty(const TSharedPtr<FJsonObject>& Arguments,
                                    AActor*& OutActor, UObject*& OutContainer,
                                    FProperty*& OutProperty, FString& OutPropertyName,
                                    FString& OutError)
{
    OutActor = nullptr;
    OutContainer = nullptr;
    OutProperty = nullptr;

    if (!GEditor || !GEditor->GetEditorWorldContext().World())
    {
        OutError = TEXT("No active editor world found.");
        return false;
    }
    if (!Arguments.IsValid())
    {
        OutError = TEXT("Missing arguments.");
        return false;
    }

    FString ActorStr;
    INexusEditorTool::TryGetArgument(Arguments, TEXT("actor"), TEXT("actor_path"), ActorStr);
    Arguments->TryGetStringField(TEXT("property_name"), OutPropertyName);
    ActorStr = ActorStr.TrimStartAndEnd();
    OutPropertyName = OutPropertyName.TrimStartAndEnd();
    if (ActorStr.IsEmpty() || OutPropertyName.IsEmpty())
    {
        OutError = TEXT("'actor' and 'property_name' are required.");
        return false;
    }

    UWorld* World = GEditor->GetEditorWorldContext().World();
    OutActor = FindObject<AActor>(nullptr, *ActorStr);
    if (OutActor && OutActor->GetWorld() != World) OutActor = nullptr;
    if (!OutActor)
    {
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (It->GetPathName() == ActorStr ||
                It->GetActorLabel().Equals(ActorStr, ESearchCase::IgnoreCase) ||
                It->GetName().Equals(ActorStr, ESearchCase::IgnoreCase))
            {
                OutActor = *It;
                break;
            }
        }
    }
    if (!OutActor || OutActor->IsTemplate())
    {
        OutError = FString::Printf(TEXT("Actor '%s' could not be found in the active world."), *ActorStr);
        return false;
    }
    if (!ResolveTargetProperty(OutActor, OutPropertyName, OutContainer, OutProperty))
    {
        OutError = FString::Printf(TEXT("Property '%s' not found on actor '%s' or its root component."),
            *OutPropertyName, *OutActor->GetActorLabel());
        return false;
    }
    if (!IsEditableInstanceProperty(OutProperty))
    {
        OutError = FString::Printf(TEXT("Property '%s' is not editable on an actor instance."), *OutPropertyName);
        return false;
    }
    return true;
}

static bool ConvertJsonValueToString(const TSharedPtr<FJsonValue>& InVal,
                                     FString& OutValue, FString& OutError)
{
    if (!InVal.IsValid())
    {
        OutError = TEXT("Parameter 'value' is required.");
        return false;
    }
    switch (InVal->Type)
    {
        case EJson::Boolean:
            OutValue = InVal->AsBool() ? TEXT("True") : TEXT("False");
            break;
        case EJson::Number:
            OutValue = FString::SanitizeFloat(InVal->AsNumber());
            break;
        case EJson::String:
            OutValue = InVal->AsString();
            break;
        case EJson::Object:
        {
            const TSharedPtr<FJsonObject> Obj = InVal->AsObject();
            double A = 0, B = 0, C = 0;
            if (Obj.IsValid() && Obj->TryGetNumberField(TEXT("x"), A) &&
                Obj->TryGetNumberField(TEXT("y"), B) && Obj->TryGetNumberField(TEXT("z"), C))
            {
                OutValue = FString::Printf(TEXT("(X=%f,Y=%f,Z=%f)"), A, B, C);
            }
            else if (Obj.IsValid() && Obj->TryGetNumberField(TEXT("pitch"), A) &&
                     Obj->TryGetNumberField(TEXT("yaw"), B) && Obj->TryGetNumberField(TEXT("roll"), C))
            {
                OutValue = FString::Printf(TEXT("(Pitch=%f,Yaw=%f,Roll=%f)"), A, B, C);
            }
            else
            {
                OutError = TEXT("Object 'value' must contain numeric x/y/z or pitch/yaw/roll; use an Unreal text string for other structs.");
                return false;
            }
            break;
        }
        default:
            OutError = TEXT("Unsupported 'value' type. Use a string, number, boolean, or vector/rotator object.");
            return false;
    }
    if (OutValue.Len() > 8192)
    {
        OutError = TEXT("Property value is too long.");
        return false;
    }
    return true;
}

// Parse into isolated property storage so bad input can never partially change the actor.
// Caller must release OutValue with Property->DestroyAndFreeValue().
static bool PreparePropertyValue(FProperty* Property, UObject* Container,
                                 const TSharedPtr<FJsonObject>& Arguments,
                                 void*& OutValue, FString& OutCanonical, FString& OutError)
{
    OutValue = nullptr;
    const TSharedPtr<FJsonValue> ValueJson = Arguments->TryGetField(TEXT("value"));
    FString RequestedValue;
    if (!ConvertJsonValueToString(ValueJson, RequestedValue, OutError)) return false;

    OutValue = Property->AllocateAndInitializeValue();
    Property->CopyCompleteValue(OutValue, Property->ContainerPtrToValuePtr<void>(Container));
    const TCHAR* ImportEnd = Property->ImportText_Direct(*RequestedValue, OutValue, Container, PPF_None);
    if (!ImportEnd || !FString(ImportEnd).TrimStartAndEnd().IsEmpty())
    {
        Property->DestroyAndFreeValue(OutValue);
        OutValue = nullptr;
        OutError = FString::Printf(TEXT("Value '%s' is invalid for property '%s'."),
            *RequestedValue.Left(128), *Property->GetName());
        return false;
    }
    Property->ExportTextItem_Direct(OutCanonical, OutValue, nullptr, Container, PPF_None);
    return true;
}

FNexusToolResult FNexusToolSetActorProperty::Execute(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    AActor* TargetActor = nullptr;
    UObject* Container = nullptr;
    FProperty* Property = nullptr;
    FString PropName, Error;
    if (!ResolveActorAndProperty(Arguments, TargetActor, Container, Property, PropName, Error))
        return FNexusToolResult::Fail(Error);

    void* ParsedValue = nullptr;
    FString CanonicalValue;
    if (!PreparePropertyValue(Property, Container, Arguments, ParsedValue, CanonicalValue, Error))
        return FNexusToolResult::Fail(Error);

    FString OldValue;
    void* LiveValue = Property->ContainerPtrToValuePtr<void>(Container);
    Property->ExportTextItem_Direct(OldValue, LiveValue, nullptr, Container, PPF_None);

    // No transaction state or editor notifications are touched until parsing succeeds.
    Container->Modify();
    if (Container != TargetActor) TargetActor->Modify();
    Container->PreEditChange(Property);
    Property->CopyCompleteValue(LiveValue, ParsedValue);
    Property->DestroyAndFreeValue(ParsedValue);
    FPropertyChangedEvent ChangeEvent(Property, EPropertyChangeType::ValueSet);
    Container->PostEditChangeProperty(ChangeEvent);

    FString AppliedValue;
    Property->ExportTextItem_Direct(AppliedValue, Property->ContainerPtrToValuePtr<void>(Container), nullptr, Container, PPF_None);
    TSharedRef<FJsonObject> Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("actor_label"), TargetActor->GetActorLabel());
    Data->SetStringField(TEXT("property_name"), PropName);
    Data->SetStringField(TEXT("before"), OldValue);
    Data->SetStringField(TEXT("after"), AppliedValue);
    return FNexusToolResult::Ok(Data, FString::Printf(TEXT("Set property '%s' on '%s' to '%s' (was '%s')."),
        *PropName, *TargetActor->GetActorLabel(), *AppliedValue, *OldValue));
}

FNexusToolResult FNexusToolSetActorProperty::Preview(const TSharedPtr<FJsonObject>& Arguments)
{
    check(IsInGameThread());

    AActor* TargetActor = nullptr;
    UObject* Container = nullptr;
    FProperty* Property = nullptr;
    FString PropName, Error;
    if (!ResolveActorAndProperty(Arguments, TargetActor, Container, Property, PropName, Error))
        return FNexusToolResult::Fail(Error);

    void* ParsedValue = nullptr;
    FString CanonicalValue;
    if (!PreparePropertyValue(Property, Container, Arguments, ParsedValue, CanonicalValue, Error))
        return FNexusToolResult::Fail(Error);
    Property->DestroyAndFreeValue(ParsedValue);

    FString OldValue;
    Property->ExportTextItem_Direct(OldValue, Property->ContainerPtrToValuePtr<void>(Container), nullptr, Container, PPF_None);

    TSharedRef<FJsonObject> Change = MakeShared<FJsonObject>();
    Change->SetStringField(TEXT("target"), TargetActor->GetActorLabel());
    Change->SetStringField(TEXT("field"), PropName);
    Change->SetStringField(TEXT("before"), OldValue);
    Change->SetStringField(TEXT("after"), CanonicalValue);

    TSharedRef<FJsonObject> RootData = MakeShared<FJsonObject>();
    RootData->SetArrayField(TEXT("changes"), {MakeShared<FJsonValueObject>(Change)});
    return FNexusToolResult::Ok(RootData, FString::Printf(
        TEXT("Preview: would set property '%s' on '%s' to '%s'."),
        *PropName, *TargetActor->GetActorLabel(), *CanonicalValue));
}
