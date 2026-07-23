#include "CotangentHotkeys.h"

#include "GSToolsSystem.h"
#include "RuntimeToolsFramework/GSHotkeySubsystem.h"
#include "RuntimeToolsFramework/RuntimeToolsFrameworkSubsystem.h"
#include "RuntimeToolsFramework/ToolsContextActor.h"
#include "MeshScene/GSSceneSubsystem.h"
#include "FrameworkUI/GSToolUISubsystem.h"
#include "MeshScene/GSSceneSettings.h"

#include "Tools/CTMeshSelectionTool.h"

#define LOCTEXT_NAMESPACE "CotangentHotkeys"

using namespace UE::Geometry;

UE_DISABLE_OPTIMIZATION
void CT::RegisterCotangentHotkeys()
{
	UGSHotkeySubsystem::Get()->PushScope("Scene");

	auto DefaultCanExecuteF = []() { return true; };


	UGSHotkeySubsystem::Get()->RegisterHotkey("Undo", EKeys::Z, EModifierKey::Control, []() {
		URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->Undo();
	}, DefaultCanExecuteF, LOCTEXT("Undo", "Undo"), LOCTEXT("UndoDesc", "Undo"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("Redo", EKeys::Y, EModifierKey::Control, []() {
		URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->Redo();
	}, DefaultCanExecuteF, LOCTEXT("Redo", "Redo"), LOCTEXT("RedoDesc", "Redo"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("DumpHistory", EKeys::Equals, EModifierKey::Control, []() {
		URuntimeToolsFrameworkSubsystem::Get()->GetSceneHistory()->DebugPrint();
	}, DefaultCanExecuteF, FText::GetEmpty(), FText::GetEmpty(), EGSHotkeyFlags::Hidden);

	UGSHotkeySubsystem::Get()->RegisterHotkey("Save", EKeys::S, EModifierKey::Control, []() {
		UGSSceneSubsystem::Get()->SaveCurrentScene();
	}, DefaultCanExecuteF, LOCTEXT("Save","Save"), LOCTEXT("SaveDesc", "Save the current Scene") );
	UGSHotkeySubsystem::Get()->RegisterHotkey("SaveAs", EKeys::S, EModifierKey::Control | EModifierKey::Shift, []() {
		UGSSceneSubsystem::Get()->SaveCurrentSceneAs();
	}, DefaultCanExecuteF, LOCTEXT("SaveAs","SaveAs"), LOCTEXT("SaveAsDesc", "Save the current Scene with a new filename") );
	UGSHotkeySubsystem::Get()->RegisterHotkey("OpenScene", EKeys::O, EModifierKey::Control, []() {
		UGSSceneSubsystem::Get()->LoadScene();
	}, DefaultCanExecuteF, LOCTEXT("OpenScene", "OpenScene"), LOCTEXT("OpenSceneDesc", "Open an existing .cot Scene file"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("NewScene", EKeys::N, EModifierKey::Control, []() {
		UGSSceneSubsystem::Get()->NewScene();
	}, DefaultCanExecuteF, LOCTEXT("NewScene", "NewScene"), LOCTEXT("NewSceneDesc", "Create a new empty Scene"));

	UGSHotkeySubsystem::Get()->SetActiveScopeGroup(LOCTEXT("VersionGroup", "Versioning"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("NextVersion", EKeys::PageDown, EModifierKey::Control, []() {
		UGSSceneSubsystem::Get()->SwitchToVersion(false, true);
	}, DefaultCanExecuteF, LOCTEXT("NextVersion", "NextVersion"), LOCTEXT("NextVersionDesc", "Open the Next version of the current scene file (saved by QuickVersion)"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("PreviousVersion", EKeys::PageUp, EModifierKey::Control, []() {
		UGSSceneSubsystem::Get()->SwitchToVersion(true, true);
	}, DefaultCanExecuteF, LOCTEXT("PreviousVersion", "PreviousVersion"), LOCTEXT("PreviousVersionDesc", "Open the Previous version of the current scene file (saved by QuickVersion)"));

	UGSHotkeySubsystem::Get()->SetActiveScopeGroup(LOCTEXT("ImportExportGroup", "Import / Export"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("Import", EKeys::I, EModifierKey::Control, []() {
		URuntimeToolsFrameworkSubsystem::Get()->BeginToolByName("Import Mesh");
	}, DefaultCanExecuteF, LOCTEXT("ImportMesh", "ImportMesh"), LOCTEXT("ImportMeshDesc", "Import a Mesh file into the current Scene"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("Export", EKeys::E, EModifierKey::Control, []() {
		URuntimeToolsFrameworkSubsystem::Get()->BeginToolByName("ExportMesh");
	}, DefaultCanExecuteF, LOCTEXT("Export","Export"), LOCTEXT("ExportDesc", "Export current selection/scene as new file") );





	UGSHotkeySubsystem::Get()->SetActiveScopeGroup(LOCTEXT("ObjectGroup", "Object-Related"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("SelectAll", EKeys::A, EModifierKey::Control, []() {
		UGSSceneSubsystem::Get()->SelectAll();
	}, DefaultCanExecuteF, LOCTEXT("SelectAll", "SelectAll"), LOCTEXT("SelectAllDesc", "Select all objects"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("DuplicateSelected", EKeys::D, EModifierKey::Control, []() {
		UGSSceneSubsystem::Get()->DuplicateSelectedSceneObjects();
	}, DefaultCanExecuteF, LOCTEXT("DuplicateSelected", "DuplicateSelected"), LOCTEXT("DuplicateSelectedDesc", "Duplicate the selected objects"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("DeleteSelected", EKeys::Delete, EModifierKey::None, []() {
		UGSSceneSubsystem::Get()->DeleteSelectedSceneObjects();
	}, DefaultCanExecuteF, LOCTEXT("DeleteSelected", "DeleteSelected"), LOCTEXT("DeleteSelectedDesc", "Delete the selected objects"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("HideSelected", EKeys::H, EModifierKey::None, []() {
		UGSSceneSubsystem::Get()->SetSelectedObjectsVisibility(false);
	}, DefaultCanExecuteF, LOCTEXT("HideSelected", "HideSelected"), LOCTEXT("HideSelectedDesc", "Hide the selected objects"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("ShowSelected", EKeys::H, EModifierKey::Shift, []() {
		UGSSceneSubsystem::Get()->SetSelectedObjectsVisibility(true);
	}, DefaultCanExecuteF, LOCTEXT("ShowSelected", "ShowSelected"), LOCTEXT("ShowSelectedDesc", "Show the selected objects"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("ShowAll", EKeys::H, EModifierKey::Shift | EModifierKey::Control, []() {
		UGSSceneSubsystem::Get()->ShowAllObjects();
	}, DefaultCanExecuteF, LOCTEXT("ShowAll", "ShowAll"), LOCTEXT("ShowAllDesc", "Show/Un-Hide all objects"));


	UGSHotkeySubsystem::Get()->SetActiveScopeGroup(LOCTEXT("ViewGroup", "View-Related"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("ToggleWireframe", EKeys::W, EModifierKey::None, []() {
		UGSSceneSettings::SetEnableWireframe(!UGSSceneSettings::GetEnableWireframe());
	}, DefaultCanExecuteF, LOCTEXT("ToggleWireframe", "ToggleWireframe"), LOCTEXT("ToggleWireframeDesc", "Toggle Mesh Wireframe display on/off"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("ToggleBoundaries", EKeys::B, EModifierKey::Control | EModifierKey::Shift, []() {
		UGSSceneSettings::SetShowBoundaries(!UGSSceneSettings::GetShowBoundaries());
	}, DefaultCanExecuteF, LOCTEXT("ToggleBoundaries", "ToggleBoundaries"), LOCTEXT("ToggleBoundariesDesc", "Toggle Mesh Boundaries display on/off"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("ToggleGizmo", EKeys::G, EModifierKey::None, []() {
		UGSSceneSettings::SetShowSelectedObjectsGizmo(!UGSSceneSettings::GetShowSelectedObjectsGizmo());
	}, DefaultCanExecuteF, LOCTEXT("ToggleGizmo", "ToggleGizmo"), LOCTEXT("ToggleGizmoDesc", "Show the scene/object transformation gizmo"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("ToggleGrid", EKeys::G, EModifierKey::Control | EModifierKey::Shift, []() {
		UGSSceneSettings::SetShowGrid(!UGSSceneSettings::GetShowGrid());
	}, DefaultCanExecuteF, LOCTEXT("ToggleGrid", "ToggleGrid"), LOCTEXT("ToggleGridDesc", "Show/hide the scene grid"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("FocusCamera", EKeys::F, EModifierKey::None, []() {
		URuntimeToolsFrameworkSubsystem::Get()->ContextActor->OnFocus();
	}, DefaultCanExecuteF, LOCTEXT("FocusCamera", "FocusCamera"), LOCTEXT("FocusCameraDesc", "Focus camera on current scene/selection"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("CenterCamera", EKeys::C, EModifierKey::None, []() {
		URuntimeToolsFrameworkSubsystem::Get()->ContextActor->OnCenter();
	}, DefaultCanExecuteF, LOCTEXT("CenterCamera", "CenterCamera"), LOCTEXT("CenterCameraDesc", "Center the camera at the point under the cursor"));




	UGSHotkeySubsystem::Get()->SetActiveScopeGroup(LOCTEXT("ToolsGroup", "Tool-Related"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("Escape", EKeys::Escape, EModifierKey::None,[]() {
		if (URuntimeToolsFrameworkSubsystem::Get()->HaveActiveTool()) {
			if ( UCTMeshSelectionTool* SelectionTool = Cast<UCTMeshSelectionTool>(URuntimeToolsFrameworkSubsystem::Get()->GetActiveTool()) )
			{
				// If we are in selection tool and it has a selection, clear it.
				// This is a hack to work around not being able to ignore a hotkey captured via Tool::RegisterActions()
				if ( SelectionTool->HasSelection() ) {
					SelectionTool->ClearSelection();
					return;
				}
			} 
			URuntimeToolsFrameworkSubsystem::Get()->CancelOrCompleteActiveTool();;
				
		}
		else if (UGSSceneSubsystem::Get()->HasSelection())
			UGSSceneSubsystem::Get()->ClearElementOrMeshSelection();
	}, DefaultCanExecuteF, LOCTEXT("Escape", "Escape"), LOCTEXT("EscapeDesc", "Cancel/Complete the current Tool, or clear the active Selection"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("AcceptTool", EKeys::A, EModifierKey::None, []() {
		if (URuntimeToolsFrameworkSubsystem::Get()->IsActiveToolAcceptCancelType())
			URuntimeToolsFrameworkSubsystem::Get()->AcceptActiveTool();
		else
			URuntimeToolsFrameworkSubsystem::Get()->CancelOrCompleteActiveTool();
	}, DefaultCanExecuteF, LOCTEXT("AcceptTool", "AcceptTool"), LOCTEXT("AcceptToolDesc", "Accept/Complete the active Tool"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("SelectTool", EKeys::S, EModifierKey::None, []() {
		URuntimeToolsFrameworkSubsystem::Get()->BeginToolByName("Select");
	}, DefaultCanExecuteF, LOCTEXT("SelectTool", "SelectTool"), LOCTEXT("SelectToolDesc", "Mesh Selection Tool"));
	UGSHotkeySubsystem::Get()->RegisterHotkey("RemeshTool", EKeys::R, EModifierKey::None, []() {
		URuntimeToolsFrameworkSubsystem::Get()->BeginToolByName("Remesh");
	}, DefaultCanExecuteF, LOCTEXT("RemeshTool", "RemeshTool"), LOCTEXT("RemeshToolDesc", "Remesh Tool"));


	UGSHotkeySubsystem::Get()->SetActiveScopeGroup(LOCTEXT("MiscGroup", "Miscellaneous"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("ToggleShortcuts", EKeys::Equals, EModifierKey::None, []() {
		UGSToolUISubsystem::Get()->ToggleShortcutsVisibility();
	}, DefaultCanExecuteF, LOCTEXT("ToggleShortcuts", "ToggleShortcuts"), LOCTEXT("ToggleShortcutsDesc", "Toggle the Shortcuts Viewer"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("BunnyKey", EKeys::B, EModifierKey::Control, []() {
		FString ContentDir = FPaths::ProjectContentDir();
		// Non-interactive import: the Import Mesh tool auto-Accepts itself once the background
		// load finishes. Previously an end-of-frame AcceptActiveTool() raced ahead of the async
		// import, which crashed in Shipping builds.
		UGSSceneSubsystem::Get()->ImportMeshFile(FPaths::Combine(ContentDir, "SampleOBJFiles", "bunny.obj"), false);
	}, DefaultCanExecuteF, LOCTEXT("BunnyKey", "BunnyKey"), LOCTEXT("BunnyKeyDesc", "Import a standard Bunny mesh"));

	UGSHotkeySubsystem::Get()->RegisterHotkey("CaptureScreenshot", EKeys::F10, EModifierKey::Shift, []() {
		URuntimeToolsFrameworkSubsystem::Get()->CaptureScreenshot();
	}, DefaultCanExecuteF, LOCTEXT("CaptureScreenshot", "CaptureScreenshot"), LOCTEXT("CaptureScreenshotDesc", "Capture a high-res screenshot"));
}
UE_ENABLE_OPTIMIZATION


#undef LOCTEXT_NAMESPACE