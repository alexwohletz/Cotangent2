#pragma once

#include "CoreTypes.h"   // required for _API macros
#include "geometrybuffers/geometrybuffers.h"
#include "DynamicMesh/DynamicMesh3.h"


namespace GeometryBuffers
{
	GEOMETRYBUFFERSUE_API
	bool ToDynamicMesh(const void* buffer, UE::Geometry::FDynamicMesh3& MeshOut);

	GEOMETRYBUFFERSUE_API
	bool DynamicMeshToBuffer(const UE::Geometry::FDynamicMesh3& MeshIn, TArray<uint8_t>& BufferOut, bool& bWasCompacted );


}

