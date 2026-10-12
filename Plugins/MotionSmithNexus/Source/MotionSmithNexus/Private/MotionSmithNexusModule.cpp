// Includes concepts adapted from the original MIT CodexForUnreal prototype.
#include "Modules/ModuleManager.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SNexusPanel.h"
#include "ToolMenus.h"
#include "Editor/NexusEditorContext.h"
#include "Bridge/NexusEditorToolChannel.h"
#include "Bridge/NexusBridgeProcess.h"

class FMotionSmithNexusModule final : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
        FNexusEditorContext::StartLogCapture();
        BridgeProcess = MakeShared<FNexusBridgeProcess>();
        BridgeProcess->Start();
        ToolChannel = MakeShared<FNexusEditorToolChannel>();
        ToolChannel->Start();
        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabName,
            FOnSpawnTab::CreateRaw(this, &FMotionSmithNexusModule::SpawnTab))
            .SetDisplayName(FText::FromString(TEXT("MotionSmith Nexus")))
            .SetMenuType(ETabSpawnerMenuType::Hidden);
        UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(
            this, &FMotionSmithNexusModule::RegisterMenus));
    }

    virtual void ShutdownModule() override
    {
        if (const TSharedPtr<SNexusPanel> Panel = ActivePanel.Pin()) Panel->Shutdown();
        if (const TSharedPtr<SDockTab> Tab = ActiveTab.Pin()) Tab->RequestCloseTab();
        if (ToolChannel) ToolChannel->Stop();
        ToolChannel.Reset();
        if (BridgeProcess) BridgeProcess->Stop();
        BridgeProcess.Reset();
        FNexusEditorContext::StopLogCapture();
        UToolMenus::UnRegisterStartupCallback(this);
        UToolMenus::UnregisterOwner(this);
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabName);
    }

private:
    TSharedPtr<FNexusEditorToolChannel> ToolChannel;
    TSharedPtr<FNexusBridgeProcess> BridgeProcess;
    const FName TabName = TEXT("MotionSmithNexus");
    TWeakPtr<SNexusPanel> ActivePanel;
    TWeakPtr<SDockTab> ActiveTab;

    void RegisterMenus()
    {
        FToolMenuOwnerScoped Owner(this);
        UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Window"));
        if (!Menu) return;
        Menu->FindOrAddSection(TEXT("WindowLayout")).AddMenuEntry(
            TEXT("MotionSmithNexus"), FText::FromString(TEXT("MotionSmith Nexus")),
            FText::FromString(TEXT("Open the multi-agent workspace")), FSlateIcon(),
            FUIAction(FExecuteAction::CreateRaw(this, &FMotionSmithNexusModule::OpenPanel)));
    }

    void OpenPanel() { FGlobalTabmanager::Get()->TryInvokeTab(TabName); }

    TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs&)
    {
        TSharedRef<SNexusPanel> Panel = SNew(SNexusPanel);
        TSharedRef<SDockTab> Tab = SNew(SDockTab).TabRole(ETabRole::NomadTab)[Panel];
        ActivePanel = Panel;
        ActiveTab = Tab;
        return Tab;
    }
};

IMPLEMENT_MODULE(FMotionSmithNexusModule, MotionSmithNexus)
