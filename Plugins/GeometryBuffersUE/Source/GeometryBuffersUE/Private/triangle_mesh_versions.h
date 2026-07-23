#pragma once

#include <stdint.h>

// these are only for serialization, and so they are not exported

#pragma pack(push,8)
struct gb_triangle_mesh_base_attribute_v0
{
	uint64_t attribute_info;
	void* element_list;
	int32_t* index_list;
};
struct gb_triangle_mesh_V0
{
	uint64_t mesh_info;
	uint64_t num_vertices;
	double* vertices;
	uint64_t num_triangles;
	int32_t* triangles;
	uint64_t num_face_group_sets;
	int32_t* face_groups;
	int32_t* material_ids;
	gb_triangle_mesh_base_attribute_v0 color_attribute;
	uint64_t num_normal_attributes;
	gb_triangle_mesh_base_attribute_v0 normal_attributes[3];
	uint64_t num_uv_attributes;
	gb_triangle_mesh_base_attribute_v0 uv_attributes[4];
	uint64_t num_extended_attributes;
	gb_triangle_mesh_base_attribute_v0* extended_attributes;
};
#pragma pack(pop)

