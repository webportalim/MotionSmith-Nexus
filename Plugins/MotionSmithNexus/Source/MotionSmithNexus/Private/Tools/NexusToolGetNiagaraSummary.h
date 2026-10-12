#pragma once

#include "Tools/NexusEditorTool.h"

/**
 * Read-only tool that inspects a Niagara System or Emitter asset and returns
 * a summary of its emitters, renderers, simulation targets, script stages,
 * exposed user parameters, and accessible module list.
 */
class FNexusToolGetNiagaraSummary : public INexusEditorTool
{
public:
    virtual FString GetName() const override
    {
        return TEXT("get_niagara_summary");
    }

    virtual FString GetDescription() const override
    {
        return TEXT("Analyzes a Niagara System or Emitter asset and produces a summary of its emitters, renderers, simulation targets, script stages, exposed user parameters, and accessible modules. Example arguments: {\"asset_path\":\"/Game/Effects/NS_Fire\"}");
    }

    virtual ENexusToolClass GetClass() const override
    {
        return ENexusToolClass::Read;
    }

    virtual TSharedPtr<FJsonObject> GetInputSchema() const override;

    virtual FNexusToolResult Execute(const TSharedPtr<FJsonObject>& Arguments) override;
};
