#include "geometrybuffers/triangle_mesh.h"
#include <string.h>

void gb_initialize_triangle_mesh(gb_triangle_mesh* mesh, gb_triangle_mesh_version version)
{
	if (mesh == nullptr)
		return;

	memset(mesh, 0, sizeof(gb_triangle_mesh));

	gb_packed_triangle_mesh_info mesh_info;
	mesh_info.value = 0;
	mesh_info.version = (uint16_t)version;
	mesh->mesh_info = mesh_info.value;
}

void gb_unpack_triangle_mesh_info(uint64_t packed_mesh_info, gb_triangle_mesh_info* result)
{
	gb_packed_triangle_mesh_info mesh_info;
	mesh_info.value = packed_mesh_info;
	result->version = (gb_triangle_mesh_version)mesh_info.version;
}


void gb_initialize_triangle_mesh_attribute(
	gb_triangle_mesh_base_attribute* attribute, gb_attribute_info attribute_info)
{
	memset(attribute, 0, sizeof(gb_triangle_mesh_base_attribute));

	gb_packed_attribute_info packed_info; packed_info.value = 0;
	packed_info.num_elements = (uint32_t)attribute_info.num_elements;
	packed_info.num_channels = (uint8_t)attribute_info.num_channels;
	packed_info.storage_mode = (uint8_t)attribute_info.storage_mode;
	packed_info.attribute_type = (uint8_t)attribute_info.attribute_type;
	packed_info.element_type = (uint8_t)attribute_info.element_type;

	attribute->attribute_info = packed_info.value;
}


void gb_unpack_triangle_mesh_attribute_info(uint64_t packed_attribute_info, gb_attribute_info* result)
{
	gb_packed_attribute_info packed_info;
	packed_info.value = packed_attribute_info;

	result->num_elements = packed_info.num_elements;
	result->num_channels = packed_info.num_channels;
	result->storage_mode = (gb_attribute_storage_mode)packed_info.storage_mode;
	result->element_type = (gb_element_type)packed_info.element_type;
	result->attribute_type = (gb_attribute_type)packed_info.attribute_type;
}

#ifdef _DEBUG
#ifdef _WIN32
#define VALIDATE_RETURN_TEST(val) { __debugbreak(); return (val); }
#else
#define VALIDATE_RETURN_TEST(val) { abort(); return (val); }
#endif
#else
#define VALIDATE_RETURN_TEST(val) { return (val); }
#endif


uint32_t gb_validate_triangle_mesh(
	gb_triangle_mesh* mesh,
	int validate_indices)
{
	gb_triangle_mesh_info info;
	gb_unpack_triangle_mesh_info(mesh->mesh_info, &info);
	if ((uint32_t)info.version > (uint32_t)gb_triangle_mesh_version::Version0)
		VALIDATE_RETURN_TEST(1);

	if ((mesh->num_face_group_sets > 0 && mesh->face_groups == nullptr)
		|| (mesh->face_groups != nullptr && mesh->num_face_group_sets == 0))
		VALIDATE_RETURN_TEST(3);

	if ( mesh->num_normal_attributes >= 3 )
		VALIDATE_RETURN_TEST(3);
	if (mesh->num_uv_attributes >= 4)
		VALIDATE_RETURN_TEST(3);


	if (validate_indices) {
		for (uint64_t ti = 0; ti < mesh->num_triangles; ++ti) {
			for (uint64_t j = 0; j < 3; ++j) {
				int32_t index = mesh->triangles[3 * ti + j];
				if (index >= mesh->num_vertices)
					VALIDATE_RETURN_TEST(10);
			}
		}
	}

	gb_packed_attribute_info color_info; color_info.value = mesh->color_attribute.attribute_info;
	if (color_info.num_elements > 0)
	{
		uint32_t result = gb_validate_triangle_mesh_attribute(mesh, (gb_triangle_mesh_base_attribute*)&mesh->color_attribute, validate_indices);
		if (result != 0)
			VALIDATE_RETURN_TEST((result << 16) | 20);
	}

	for (int i = 0; i < mesh->num_normal_attributes; ++i) {
		uint32_t result = gb_validate_triangle_mesh_attribute(mesh, (gb_triangle_mesh_base_attribute*)&mesh->normal_attributes[i], validate_indices);
		if (result != 0)
			VALIDATE_RETURN_TEST((result << 16) | 21);
	}
	for (int i = 0; i < mesh->num_uv_attributes; ++i) {
		uint32_t result = gb_validate_triangle_mesh_attribute(mesh, (gb_triangle_mesh_base_attribute*)&mesh->uv_attributes[i], validate_indices);
		if (result != 0)
			VALIDATE_RETURN_TEST((result << 16) | 22);
	}

	return 0;
}


uint32_t gb_validate_triangle_mesh_attribute(
	gb_triangle_mesh* mesh,
	gb_triangle_mesh_base_attribute* attribute,
	int validate_indices)
{
	gb_attribute_info info;
	gb_unpack_triangle_mesh_attribute_info(attribute->attribute_info, &info);

	if ((uint32_t)info.attribute_type == 0 || (uint32_t)info.attribute_type > (uint32_t)gb_attribute_type::UV)
		VALIDATE_RETURN_TEST(1);

	if ((uint32_t)info.storage_mode > (uint32_t)gb_attribute_storage_mode::PerTriangleVertexIndex)
		VALIDATE_RETURN_TEST(2);

	// sanity-check element list
	if (attribute->element_list == nullptr)
		VALIDATE_RETURN_TEST(3);
	if (info.num_channels == 0 || info.num_elements == 0)
		VALIDATE_RETURN_TEST(3);

	// sanity-check index list
	if ((uint32_t)info.storage_mode <= (uint32_t)gb_attribute_storage_mode::PerTriangleVertex) {
		if (attribute->index_list != nullptr) 
			VALIDATE_RETURN_TEST(4);
	} else {
		if (attribute->index_list == nullptr) 
			VALIDATE_RETURN_TEST(4);
	}

	switch (info.storage_mode)
	{
	case gb_attribute_storage_mode::PerVertex:
		if (info.num_elements != mesh->num_vertices) 
			VALIDATE_RETURN_TEST(5);
		break;
	case gb_attribute_storage_mode::PerTriangle:
		if (info.num_elements != mesh->num_triangles) 
			VALIDATE_RETURN_TEST(5);
		break;
	case gb_attribute_storage_mode::PerTriangleVertex:
		if (info.num_elements != (mesh->num_triangles*3) ) 
			VALIDATE_RETURN_TEST(5);
		break;
	// for these types, num_elements can be anything...
	case gb_attribute_storage_mode::PerVertexIndex:
	case gb_attribute_storage_mode::PerTriangleIndex:
	case gb_attribute_storage_mode::PerTriangleVertexIndex:
		break;
	}

	if (validate_indices > 0)
	{
		int64_t nv = (int64_t)mesh->num_vertices, nt = (int64_t)mesh->num_triangles;
		int64_t ne = (int64_t)info.num_elements;
		switch (info.storage_mode)
		{
		case gb_attribute_storage_mode::PerVertexIndex:
			for (int64_t vi = 0; vi < nv; ++vi) {
				int32_t index = attribute->index_list[vi];
				if (index < -1 || index >= ne)
					VALIDATE_RETURN_TEST(6);
			}
			break;

		case gb_attribute_storage_mode::PerTriangleIndex:
			for (int64_t ti = 0; ti < nt; ++ti) {
				int32_t index = attribute->index_list[ti];
				if (index < -1 || index >= ne)
					VALIDATE_RETURN_TEST(6);
			}
			break;

		case gb_attribute_storage_mode::PerTriangleVertexIndex:
			for (int64_t ti = 0; ti < nt; ++ti) {
				for (int64_t j = 0; j < 3; ++j) {
					int32_t index = attribute->index_list[3*ti+j];
					if (index < -1 || index >= ne)
						VALIDATE_RETURN_TEST(6);
				}
			}
			break;
		}
	}

	return 0;
}