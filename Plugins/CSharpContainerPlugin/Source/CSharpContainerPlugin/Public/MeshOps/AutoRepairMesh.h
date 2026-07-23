#pragma once

namespace UE::Geometry { class FDynamicMesh3; }


namespace GS
{

	struct CSHARPCONTAINERPLUGIN_API AutoRepairMeshOptions
	{
		double RepairTolerance = 1e-06;
		double MinEdgeLengthTol = 0.0001;
		int32_t ErosionIterations = 5;
		int32_t RemoveMode = 0;      // 0 = None, 1 = Interior, 2 = Occluded
	};


	CSHARPCONTAINERPLUGIN_API
	bool AutoRepairMesh(
		const UE::Geometry::FDynamicMesh3& InputMesh, 
		UE::Geometry::FDynamicMesh3& OutputMesh,
		const AutoRepairMeshOptions& Options);

}