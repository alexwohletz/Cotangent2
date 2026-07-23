// Copyright Gradientspace Corp. All Rights Reserved.
#include "WidgetModel/GSUIControlPanel.h"
#include "Core/gs_debug.h"

using namespace GS;

ControlPanel::ControlPanel(const std::string& label)
	: Widget(EWidgetType::ControlPanel)
{
	Label = std::make_shared<TextAccessor>();
	Label->InitializeLocal(label);
}

ControlPanel::ControlPanel(TextPtr LabelSource)
	: Widget(EWidgetType::ControlPanel)
{
	gs_debug_assert(!!LabelSource);
	Label = LabelSource;
}


void ControlPanel::ClearAll()
{
	Sections.clear();
}

int ControlPanel::BeginSection(const std::string& SectionName) 
{
	int Index = (int)Sections.size();
	WidgetSection NewSection;
	NewSection.SectionName = std::make_shared<GS::TextAccessor>();
	NewSection.SectionName->InitializeLocal(SectionName);
	Sections.push_back(NewSection);
	return Index;
}

//int BeginRowColumns(int ColumnsHint = 1)
//{
//	if (Sections.size() == 0)
//		BeginSection("");
//	WidgetSection& Section = Sections.back();
//	WidgetRow NewRow;
//	NewRow.Widgets.reserve(ColumnsHint);
//	Section.Rows.push_back(NewRow);
//}

GS::Index2i ControlPanel::AddWidget(WidgetPtr Widget)
{
	if (Sections.size() == 0)
		BeginSection("");
	int SectionIndex = (int)Sections.size() - 1;
	WidgetSection& Section = Sections[SectionIndex];

	// todo: won't always be adding new row in multi-column

	WidgetRow NewRow;
	NewRow.Widgets.push_back(Widget);
	int RowIndex = (int)Section.Rows.size();
	Section.Rows.push_back(NewRow);

	return Index2i(SectionIndex, RowIndex);
}


GS::Index2i ControlPanel::AddWidgetRow(WidgetPtr WidgetA, WidgetPtr WidgetB, WidgetPtr WidgetC)
{
	if (Sections.size() == 0)
		BeginSection("");
	int SectionIndex = (int)Sections.size() - 1;
	WidgetSection& Section = Sections[SectionIndex];

	WidgetRow NewRow;
	NewRow.Widgets.push_back(WidgetA);
	if ( WidgetB )
		NewRow.Widgets.push_back(WidgetB);
	if (WidgetC)
		NewRow.Widgets.push_back(WidgetC);
	int RowIndex = (int)Section.Rows.size();
	Section.Rows.push_back(NewRow);

	return Index2i(SectionIndex, RowIndex);
}