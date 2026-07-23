#include "WidgetModel/GSUICustomWidget.h"

using namespace GS;

CustomWidget::CustomWidget(int CustomType)
	: Widget( WidgetTypeInfo(EWidgetType::CustomWidget, CustomType) )
{

}
