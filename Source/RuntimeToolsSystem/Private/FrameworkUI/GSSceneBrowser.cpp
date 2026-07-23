#include "FrameworkUI/GSSceneBrowser.h"
#include "WidgetModel/GSUIControlPanel.h"
#include "MeshScene/GSSceneSubsystem.h"

#include "imgui.h"

#include "MeshScene/GSSceneObject.h"
#include "MeshScene/DynamicMeshSO.h"

void UGSSceneBrowser::Initialize()
{
    ControlPanel = std::make_shared<GS::ControlPanel>("Scene");

    SceneTreeWidget = std::make_shared<GSSceneTreeWidget>();
    ControlPanel->AddWidget(SceneTreeWidget);

    ControlPanel->SetAllowCollapse(true);
    
    UGSSceneSubsystem::Get()->OnSceneModified.AddUObject(this, &UGSSceneBrowser::OnSceneModified);
}

std::shared_ptr<GS::Widget> UGSSceneBrowser::GetWidget() const
{
    return ControlPanel;
}


void UGSSceneBrowser::OnSceneModified(UGSSceneSubsystem* SceneSystem)
{
    // do we care?
}



void GSSceneTreeWidget::DrawImmediate(GS::EWidgetBackend backendType)
{
    check(backendType == GS::EWidgetBackend::ImGui);

    ImGuiTableFlags table_flags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoBordersInBody;
    ImGui::BeginTable("scene_objects", 2, table_flags);
    ImGui::TableSetupColumn("visibility", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight() );
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch);
    //ImGui::TableHeadersRow();

    const TArray<UGSSceneObject*>& Selection = UGSSceneSubsystem::Get()->GetSelectionRef();

    // todo may need to disable some selection features via flags
    // unless we can get a linearized index? 
    ImGuiMultiSelectFlags flags = ImGuiMultiSelectFlags_ClearOnEscape | ImGuiMultiSelectFlags_BoxSelect1d;
    ImGuiMultiSelectIO* ms_io = ImGui::BeginMultiSelect(flags, Selection.Num(), -1);

    // what are the circumstances where we have a request before building the list??
    //selection.ApplyRequests(ms_io);
    //for (ImGuiSelectionRequest& req : ms_io->Requests) {
    //    ;
    //}

    char rowlabel_buf[256];
    UGSSceneSubsystem::Get()->EnumerateObjectsOfType<UDynamicMeshSO>( [&](UDynamicMeshSO* MeshSO) 
        {
            int ObjectID = MeshSO->GetObjectID();
            sprintf_s(rowlabel_buf, 256, "sceneobject_%d", ObjectID);
            bool item_is_selected = Selection.Contains(MeshSO);
            std::string ObjectName = MeshSO->GetObjectName().ToStdString();

            ImGui::TableNextRow();
            ImGui::PushID(rowlabel_buf);
            ImGui::TableSetColumnIndex(0);
            bool bVisible = MeshSO->IsVisible();
            if (ImGui::Checkbox("##Visibility", &bVisible))
                MeshSO->SetVisible(bVisible);

            ImGui::TableSetColumnIndex(1);
            ImGui::SetNextItemWidth(-1);
            ImGui::SetNextItemSelectionUserData(ObjectID);
            ImGui::Selectable(ObjectName.c_str(), item_is_selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap);

            ImGui::PopID();
        });


    ms_io = ImGui::EndMultiSelect();
    if (ms_io->Requests.size() > 0) {
        PendingNewSelection = Selection;
        for (ImGuiSelectionRequest& req : ms_io->Requests) {
            if (req.Type == ImGuiSelectionRequestType_SetAll)
            {
                PendingNewSelection.Reset();
                if (req.Selected) {
                    UGSSceneSubsystem::Get()->EnumerateObjectsOfType<UDynamicMeshSO>([&](UDynamicMeshSO* MeshSO) {
                        PendingNewSelection.Add((UGSSceneObject*)MeshSO);
                    });
                }
            } 
            else if (req.Type == ImGuiSelectionRequestType_SetRange)
            {
                bool bSelected = req.Selected;
                ensure(req.RangeDirection == 1 || req.RangeFirstItem == req.RangeLastItem);
                // TODO: this doesn't seem like it can possibly be right if the integers are not sequential...
                for (int n = (int)req.RangeFirstItem; n <= (int)req.RangeLastItem; n += req.RangeDirection)
                {
                    UGSSceneObject* FoundObj = UGSSceneSubsystem::Get()->FindSceneObjectByID(n);
                    if (FoundObj != nullptr) {
                        if ( bSelected )
                            PendingNewSelection.Add(FoundObj);
                        else
                            PendingNewSelection.Remove(FoundObj);
                    }
                }
            }
        }
        // is there a UE way to do this? 
        UGSSceneSubsystem::Get()->RegisterEndOfFrameSceneAction(
            std::bind(&GSSceneTreeWidget::ApplyPendingNewSelection, this) );
    }


    ImGui::EndTable();

    // process new selection now? 
}

void GSSceneTreeWidget::ApplyPendingNewSelection()
{
    UGSSceneSubsystem::Get()->SetSelection(this->PendingNewSelection);
    this->PendingNewSelection.Reset();
}