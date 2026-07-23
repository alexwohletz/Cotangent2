#include "GeometryBuffers/ToDynamicMesh.h"

#include "DynamicMesh/DynamicMeshAttributeSet.h"

using namespace UE::Geometry;

template<typename RealType, int NumChannels>
static void extract_attribute(
	const FDynamicMesh3& Mesh,
	TDynamicMeshOverlay<RealType, NumChannels>& Overlay,
	const gb_triangle_mesh_base_attribute& attrib)
{
	gb_attribute_info info;
	gb_unpack_triangle_mesh_attribute_info(attrib.attribute_info, &info);

	check(info.num_channels == NumChannels);

	check(info.element_type == gb_element_type::Float);
	const float* elements = (const float*)attrib.element_list;
	const int* indices = (const int*)attrib.index_list;

	float Element[NumChannels];
	TArray<int> IndexMap;

	Overlay.ClearElements();
	if (info.storage_mode == gb_attribute_storage_mode::PerVertex)
	{
		for (int vid = 0; vid < Mesh.MaxVertexID(); ++vid)
		{
			for (int j = 0; j < NumChannels; ++j)
				Element[j] = elements[vid * NumChannels + j];
			int eid = Overlay.AppendElement(Element);
			check(eid == vid);
		}
		for (int tid = 0; tid < Mesh.MaxTriangleID(); ++tid)
			Overlay.SetTriangle(tid, Mesh.GetTriangle(tid));
	}
	else if (info.storage_mode == gb_attribute_storage_mode::PerTriangleVertexIndex)
	{
		for (int eid = 0; eid < (int)info.num_elements; ++eid) 
		{
			for (int j = 0; j < NumChannels; ++j)
				Element[j] = elements[eid * NumChannels + j];
			int new_eid = Overlay.AppendElement(Element);
			check(eid == new_eid);
		}
		for (int tid = 0; tid < Mesh.MaxTriangleID(); ++tid) {
			FIndex3i ElemTri( indices[3*tid], indices[3*tid+1], indices[3*tid+2] );
			Overlay.SetTriangle(tid, ElemTri);
		}
	}
	else
	{
		ensure(false);		// not supported yet
	}
}





bool GeometryBuffers::ToDynamicMesh(const void* buffer, FDynamicMesh3& MeshOut)
{
	gb_triangle_mesh mesh;
	// todo this should probably return something...
	gb_map_triangle_mesh( const_cast<void*>(buffer), &mesh );

	MeshOut.Clear();
	for (int i = 0; i < mesh.num_vertices; ++i)
	{
		FVector3d Position(mesh.vertices[3 * i], mesh.vertices[3 * i + 1], mesh.vertices[3 * i + 2]);
		int vid = MeshOut.AppendVertex(Position);
		check(vid == i);
	}
	for (int i = 0; i < mesh.num_triangles; ++i)
	{
		FIndex3i Triangle(mesh.triangles[3*i], mesh.triangles[3*i+1], mesh.triangles[3*i+2]);
		int tid = MeshOut.AppendTriangle(Triangle);
		check(tid == i);
	}

	if (mesh.num_face_group_sets >= 1)
	{
		MeshOut.EnableTriangleGroups();
		for (int i = 0; i < mesh.num_triangles; ++i)
			MeshOut.SetTriangleGroup(i, mesh.face_groups[i]);

		ensure(mesh.num_face_group_sets == 1);		// todo support additional layers
	}

	if (mesh.material_ids != nullptr)
	{
		MeshOut.EnableAttributes();
		MeshOut.Attributes()->EnableMaterialID();
		FDynamicMeshMaterialAttribute* MaterialAttrib = MeshOut.Attributes()->GetMaterialID();
		for (int i = 0; i < mesh.num_triangles; ++i)
			MaterialAttrib->SetValue(i, mesh.material_ids[i]);
	}

	int num_color_elements = (int)(mesh.color_attribute.attribute_info & 0xFFFF);
	if (num_color_elements > 0)
	{
		MeshOut.EnableAttributes();
		MeshOut.Attributes()->EnablePrimaryColors();
		FDynamicMeshColorOverlay* Colors = MeshOut.Attributes()->PrimaryColors();
		extract_attribute<float, 4>(MeshOut, *Colors, *(gb_triangle_mesh_base_attribute*)&mesh.color_attribute);
	}

	if (mesh.num_normal_attributes > 0)
	{
		MeshOut.EnableAttributes();
		MeshOut.Attributes()->SetNumNormalLayers(mesh.num_normal_attributes);
		for (int j = 0; j < mesh.num_normal_attributes; ++j) {
			FDynamicMeshNormalOverlay* Normals = MeshOut.Attributes()->GetNormalLayer(j);
			extract_attribute<float, 3>(MeshOut, *Normals, *(gb_triangle_mesh_base_attribute*)&mesh.normal_attributes[j]);
		}
	}

	if (mesh.num_uv_attributes > 0)
	{
		MeshOut.EnableAttributes();
		MeshOut.Attributes()->SetNumUVLayers(mesh.num_uv_attributes);
		for (int j = 0; j < mesh.num_uv_attributes; ++j) {
			FDynamicMeshUVOverlay* UVs = MeshOut.Attributes()->GetUVLayer(j);
			extract_attribute<float, 2>(MeshOut, *UVs, *(gb_triangle_mesh_base_attribute*)&mesh.uv_attributes[j]);
		}
	}

	return MeshOut.VertexCount() > 0;
}




static gb_attribute_info make_overlay_gb_attrib_info(int NumElements, int NumChannelsPerElement, gb_attribute_type type)
{
	gb_attribute_info attrib_info;
	attrib_info.num_elements = NumElements;
	attrib_info.num_channels = NumChannelsPerElement;
	attrib_info.storage_mode = gb_attribute_storage_mode::PerTriangleVertexIndex;
	attrib_info.element_type = gb_element_type::Float;
	attrib_info.attribute_type = type;
	return attrib_info;
}

struct FAttribMemory
{
	TArray<int> Indices;
	TArray<float> Elements;

	bool IsValidAttribute() const {
		return Elements.Num() > 0;
	}
};

template<int NumElements, typename FVectorType>
static TSharedPtr<FAttribMemory> FlattenOverlayToAttribMemory(const UE::Geometry::FDynamicMesh3& Mesh, const TDynamicMeshVectorOverlay<float, NumElements, FVectorType>& Overlay)
{
	TSharedPtr<FAttribMemory> Storage = MakeShared<FAttribMemory>();

	int MaxElementID = Overlay.MaxElementID();
	Storage->Elements.Reserve(MaxElementID * NumElements);
	for (int eid = 0; eid < MaxElementID; ++eid) {
		FVectorType Element;
		Overlay.GetElement(eid, Element);
		Storage->Elements.Append(&Element[0], NumElements);
	}
	int NumTriangles = Mesh.TriangleCount();
	Storage->Indices.Reserve(NumTriangles * 3);
	for (int tid : Mesh.TriangleIndicesItr()) {
		FIndex3i ElemTri = Overlay.GetTriangle(tid);
		Storage->Indices.Append(&ElemTri[0], 3);
	}
	return Storage;
}


bool GeometryBuffers::DynamicMeshToBuffer(const UE::Geometry::FDynamicMesh3& MeshIn, TArray<uint8_t>& BufferOut, bool& bWasCompacted)
{
	constexpr bool bValidate = true;

	const FDynamicMesh3* UseMesh = &MeshIn;
	FDynamicMesh3 Compacted; bWasCompacted = false;
	if (!MeshIn.IsCompact()) {
		Compacted.CompactCopy(MeshIn);
		bWasCompacted = true;
		UseMesh = &Compacted;
	}

	gb_triangle_mesh mesh;
	gb_initialize_triangle_mesh(&mesh, gb_triangle_mesh_version::CurrentVersion);

	mesh.num_vertices = UseMesh->VertexCount();
	TArray<double> VertexBuffer;
	VertexBuffer.Reserve(mesh.num_vertices * 3);
	for (FVector3d V : UseMesh->VerticesItr()) {
		VertexBuffer.Add(V.X); VertexBuffer.Add(V.Y); VertexBuffer.Add(V.Z);
	}
	mesh.vertices = &VertexBuffer[0];

	mesh.num_triangles = UseMesh->TriangleCount();
	TArray<int> TriangleBuffer;
	TriangleBuffer.Reserve(mesh.num_triangles * 3);
	for (FIndex3i T : UseMesh->TrianglesItr()) {
		TriangleBuffer.Add(T.A); TriangleBuffer.Add(T.B); TriangleBuffer.Add(T.C);
	}
	mesh.triangles = &TriangleBuffer[0];

	TArray<int> FaceGroups;
	if (UseMesh->HasTriangleGroups()) {
		mesh.num_face_group_sets = 1;
		FaceGroups.Reserve(mesh.num_triangles);
		for (int tid : UseMesh->TriangleIndicesItr())
			FaceGroups.Add(UseMesh->GetTriangleGroup(tid));
		mesh.face_groups = &FaceGroups[0];
	}

	// todo support per-vertex attributes?

	TArray<TSharedPtr<FAttribMemory>> AttribMemory;
	
	if (MeshIn.HasAttributes()) 
	{
		const FDynamicMeshAttributeSet* Attribs = UseMesh->Attributes();

		if (const FDynamicMeshNormalOverlay* Normals = Attribs->PrimaryNormals()) 
		{
			TSharedPtr<FAttribMemory> AttribBuffers = FlattenOverlayToAttribMemory<3, FVector3f>(*UseMesh, *Normals);
			if (AttribBuffers->IsValidAttribute()) {
				AttribMemory.Add(AttribBuffers);
				mesh.num_normal_attributes = 1;
				gb_triangle_mesh_normal_attribute& NormalAttrib = mesh.normal_attributes[0];
				gb_attribute_info attrib_info = make_overlay_gb_attrib_info(AttribBuffers->Elements.Num() / 3, 3, gb_attribute_type::Normal);
				gb_initialize_triangle_mesh_attribute((gb_triangle_mesh_base_attribute*)&NormalAttrib, attrib_info);
				NormalAttrib.normal_list = &AttribBuffers->Elements[0];
				NormalAttrib.normal_indices = &AttribBuffers->Indices[0];

				if (bValidate) {
					int retcode = gb_validate_triangle_mesh_attribute(&mesh, (gb_triangle_mesh_base_attribute*)&NormalAttrib, 1);
					ensure(retcode == 0);
				}
			}
		}

		if (const FDynamicMeshColorOverlay* Colors = Attribs->PrimaryColors())
		{
			TSharedPtr<FAttribMemory> AttribBuffers = FlattenOverlayToAttribMemory<4, FVector4f>(*UseMesh, *Colors);
			if (AttribBuffers->IsValidAttribute()) {
				AttribMemory.Add(AttribBuffers);
				gb_triangle_mesh_color_attribute& ColorAttrib = mesh.color_attribute;
				gb_attribute_info attrib_info = make_overlay_gb_attrib_info(AttribBuffers->Elements.Num() / 4, 4, gb_attribute_type::Color);
				gb_initialize_triangle_mesh_attribute((gb_triangle_mesh_base_attribute*)&ColorAttrib, attrib_info);
				ColorAttrib.color_list = &AttribBuffers->Elements[0];
				ColorAttrib.color_indices = &AttribBuffers->Indices[0];

				if (bValidate) {
					int retcode = gb_validate_triangle_mesh_attribute(&mesh, (gb_triangle_mesh_base_attribute*)&ColorAttrib, 1);
					ensure(retcode == 0);
				}
			}
		}

		int UseNumUVLayers = FGenericPlatformMath::Min(Attribs->NumUVLayers(), 4);
		mesh.num_uv_attributes = 0;
		for (int li = 0; li < UseNumUVLayers; ++li)
		{
			const FDynamicMeshUVOverlay* UVOverlay = Attribs->GetUVLayer(li);
			TSharedPtr<FAttribMemory> AttribBuffers = FlattenOverlayToAttribMemory<2, FVector2f>(*UseMesh, *UVOverlay);
			if (AttribBuffers->IsValidAttribute()) {
				AttribMemory.Add(AttribBuffers);
				gb_triangle_mesh_uv_attribute& UVAttrib = mesh.uv_attributes[mesh.num_uv_attributes];
				mesh.num_uv_attributes++;
				gb_attribute_info attrib_info = make_overlay_gb_attrib_info(AttribBuffers->Elements.Num() / 2, 2, gb_attribute_type::UV);
				gb_initialize_triangle_mesh_attribute((gb_triangle_mesh_base_attribute*)&UVAttrib, attrib_info);
				UVAttrib.uv_list = &AttribBuffers->Elements[0];
				UVAttrib.uv_indices = &AttribBuffers->Indices[0];

				if (bValidate) {
					int retcode = gb_validate_triangle_mesh_attribute(&mesh, (gb_triangle_mesh_base_attribute*)&UVAttrib, 1);
					ensure(retcode == 0);
				}
			}
		}
	}

	if (bValidate) {
		uint32_t retcode = gb_validate_triangle_mesh(&mesh, 1);
		check(retcode == 0);
	}

	size_t num_bytes = gb_get_triangle_mesh_num_bytes(&mesh);
	BufferOut.SetNum((int)num_bytes);
	gb_store_triangle_mesh(&mesh, &BufferOut[0]);

	return true;
}
