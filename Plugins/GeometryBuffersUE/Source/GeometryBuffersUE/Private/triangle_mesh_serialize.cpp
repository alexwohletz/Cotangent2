#include "geometrybuffers/triangle_mesh_serialize.h"

#include "triangle_mesh_versions.h"
#include "serialization_util.h"


gb_packed_attribute_info get_packed_info(const gb_triangle_mesh_base_attribute_v0& attribute)
{
	gb_packed_attribute_info packed_info; 
	packed_info.value = attribute.attribute_info;
	return packed_info;
}


size_t gb_get_triangle_mesh_attribute_bytes_v0(const gb_triangle_mesh_V0* mesh, const gb_triangle_mesh_base_attribute_v0* attribute)
{
	gb_packed_attribute_info packed_info = get_packed_info(*attribute);

	size_t accum = 0;
	accum += sizeof(attribute->attribute_info);
	size_t element_size = sizeof(float);		// currently all attributes store floats
	accum += packed_info.num_elements * packed_info.num_channels * element_size;		// element_list memory
	gb_attribute_info info;
	gb_unpack_triangle_mesh_attribute_info(attribute->attribute_info, &info);
	if (info.storage_mode == gb_attribute_storage_mode::PerVertexIndex)
		accum += mesh->num_vertices * sizeof(int32_t);
	else if (info.storage_mode == gb_attribute_storage_mode::PerTriangleIndex)
		accum += mesh->num_triangles* sizeof(int32_t);
	else if (info.storage_mode == gb_attribute_storage_mode::PerTriangleVertexIndex)
		accum += mesh->num_triangles * 3 * sizeof(int32_t);
	return accum;
}
size_t gb_get_triangle_mesh_num_bytes_v0(const gb_triangle_mesh_V0* mesh)
{
	size_t accum = 0;
	accum += sizeof(mesh->mesh_info);
	accum += sizeof(mesh->num_vertices);
	accum += 3 * mesh->num_vertices * sizeof(double);
	accum += sizeof(mesh->num_triangles);
	accum += 3 * mesh->num_triangles * sizeof(int32_t);
	accum += sizeof(mesh->num_face_group_sets);
	if (mesh->num_face_group_sets > 0)
		accum += mesh->num_face_group_sets * mesh->num_triangles * sizeof(int32_t);
	accum += sizeof(uint64_t);		// does mesh have material IDs
	if (mesh->material_ids != nullptr)
		accum += mesh->num_triangles * sizeof(int32_t);
	accum += sizeof(uint64_t);		// does mesh have colors
	if (get_packed_info(mesh->color_attribute).num_elements > 0 )
		accum += gb_get_triangle_mesh_attribute_bytes_v0(mesh, (gb_triangle_mesh_base_attribute_v0*)&mesh->color_attribute);
	accum += sizeof(mesh->num_normal_attributes);
	for (int j = 0; j < mesh->num_normal_attributes; ++j)
		accum += gb_get_triangle_mesh_attribute_bytes_v0(mesh, (gb_triangle_mesh_base_attribute_v0*)&mesh->normal_attributes[j]);
	accum += sizeof(mesh->num_uv_attributes);
	for (int j = 0; j < mesh->num_uv_attributes; ++j)
		accum += gb_get_triangle_mesh_attribute_bytes_v0(mesh, (gb_triangle_mesh_base_attribute_v0*)&mesh->uv_attributes[j]);
	accum += sizeof(mesh->num_extended_attributes);
	for (int j = 0; j < mesh->num_extended_attributes; ++j)
		accum += gb_get_triangle_mesh_attribute_bytes_v0(mesh, (gb_triangle_mesh_base_attribute_v0*)&mesh->extended_attributes[j]);
	return accum;
}
void gb_store_triangle_mesh_attribute_v0(const gb_triangle_mesh_V0* mesh, const gb_triangle_mesh_base_attribute_v0* attribute, simple_buffer& writer)
{
	gb_attribute_info info;
	gb_unpack_triangle_mesh_attribute_info(attribute->attribute_info, &info);

	writer.write_element(attribute->attribute_info);
	size_t element_size = sizeof(float);		// currently all attributes store floats
	writer.write_buffer(attribute->element_list, info.num_elements * info.num_channels * element_size);

	if (info.storage_mode == gb_attribute_storage_mode::PerVertexIndex)
		writer.write_buffer(attribute->index_list, mesh->num_vertices * sizeof(int32_t));
	else if (info.storage_mode == gb_attribute_storage_mode::PerTriangleIndex)
		writer.write_buffer(attribute->index_list, mesh->num_triangles * sizeof(int32_t));
	else if (info.storage_mode == gb_attribute_storage_mode::PerTriangleVertexIndex)
		writer.write_buffer(attribute->index_list, mesh->num_triangles * 3 * sizeof(int32_t));
}
void gb_store_triangle_mesh_v0(const gb_triangle_mesh_V0* mesh, void* buffer)
{
	simple_buffer writer;
	writer.initialize(buffer);
	writer.write_element(mesh->mesh_info);
	writer.write_element(mesh->num_vertices);
	writer.write_buffer(mesh->vertices, 3*mesh->num_vertices*sizeof(double));
	writer.write_element(mesh->num_triangles);
	writer.write_buffer(mesh->triangles, 3*mesh->num_triangles*sizeof(int32_t));

	writer.write_element(mesh->num_face_group_sets);
	if (mesh->num_face_group_sets > 0)
		writer.write_buffer(mesh->face_groups, mesh->num_face_group_sets * mesh->num_triangles * sizeof(int32_t));

	uint64_t has_materials = (mesh->material_ids != nullptr) ? 1 : 0;
	writer.write_element(has_materials);
	if (has_materials != 0)
		writer.write_buffer(mesh->material_ids, mesh->num_triangles * sizeof(int32_t));

	uint64_t has_colors = (get_packed_info(mesh->color_attribute).num_elements > 0) ? 1 : 0;
	writer.write_element(has_colors);
	if (has_colors)
		gb_store_triangle_mesh_attribute_v0(mesh, (gb_triangle_mesh_base_attribute_v0*)&mesh->color_attribute, writer);

	writer.write_element(mesh->num_normal_attributes);
	for (int j = 0; j < mesh->num_normal_attributes; ++j)
		gb_store_triangle_mesh_attribute_v0(mesh, (gb_triangle_mesh_base_attribute_v0*)&mesh->normal_attributes[j], writer);

	writer.write_element(mesh->num_uv_attributes);
	for (int j = 0; j < mesh->num_uv_attributes; ++j)
		gb_store_triangle_mesh_attribute_v0(mesh, (gb_triangle_mesh_base_attribute_v0*)&mesh->uv_attributes[j], writer);

	writer.write_element(mesh->num_extended_attributes);
	for (int j = 0; j < mesh->num_extended_attributes; ++j)
		gb_store_triangle_mesh_attribute_v0(mesh, (gb_triangle_mesh_base_attribute_v0*)&mesh->extended_attributes[j], writer);
}



void gb_map_triangle_mesh_attribute_v0(gb_triangle_mesh_V0* mesh, gb_triangle_mesh_base_attribute_v0* attribute, simple_buffer& reader)
{
	reader.read_element(attribute->attribute_info);
	gb_attribute_info info;
	gb_unpack_triangle_mesh_attribute_info(attribute->attribute_info, &info);

	size_t element_size = sizeof(float);		// currently all attributes store floats
	attribute->element_list = (float*)reader.skip_bytes(info.num_elements * info.num_channels * element_size);

	if (info.storage_mode == gb_attribute_storage_mode::PerVertexIndex)
		attribute->index_list = (int32_t*)reader.skip_bytes( mesh->num_vertices * sizeof(int32_t));
	else if (info.storage_mode == gb_attribute_storage_mode::PerTriangleIndex)
		attribute->index_list = (int32_t*)reader.skip_bytes(mesh->num_triangles * sizeof(int32_t));
	else if (info.storage_mode == gb_attribute_storage_mode::PerTriangleVertexIndex)
		attribute->index_list = (int32_t*)reader.skip_bytes(mesh->num_triangles * 3 * sizeof(int32_t));
}
void gb_map_triangle_mesh_v0(void* serialized_mesh_buffer, gb_triangle_mesh_V0* mesh)
{
	memset((void*)mesh, 0, sizeof(gb_triangle_mesh));

	simple_buffer reader;
	reader.initialize(serialized_mesh_buffer);
	reader.read_element(mesh->mesh_info);
	reader.read_element(mesh->num_vertices);
	mesh->vertices = (double*)reader.skip_bytes(3 * mesh->num_vertices * sizeof(double));
	reader.read_element(mesh->num_triangles);
	mesh->triangles = (int32_t*)reader.skip_bytes(3 * mesh->num_triangles * sizeof(int32_t));

	reader.read_element(mesh->num_face_group_sets);
	if (mesh->num_face_group_sets > 0)
		mesh->face_groups = (int32_t*)reader.skip_bytes(mesh->num_face_group_sets * mesh->num_triangles * sizeof(int32_t));

	uint64_t has_materials = 0;
	reader.read_element(has_materials);
	if (has_materials != 0)
		mesh->material_ids = (int32_t*)reader.skip_bytes(mesh->num_triangles * sizeof(int32_t));

	uint64_t has_colors = 0;
	reader.read_element(has_colors);
	if (has_colors != 0)
		gb_map_triangle_mesh_attribute_v0(mesh, (gb_triangle_mesh_base_attribute_v0*)&mesh->color_attribute, reader);

	reader.read_element(mesh->num_normal_attributes);
	for (int j = 0; j < mesh->num_normal_attributes; ++j)
		gb_map_triangle_mesh_attribute_v0(mesh, (gb_triangle_mesh_base_attribute_v0*)&mesh->normal_attributes[j], reader);

	reader.read_element(mesh->num_uv_attributes);
	for (int j = 0; j < mesh->num_uv_attributes; ++j)
		gb_map_triangle_mesh_attribute_v0(mesh, (gb_triangle_mesh_base_attribute_v0*)&mesh->uv_attributes[j], reader);

	reader.read_element(mesh->num_extended_attributes);
	// currently we cannot map extended attributes without caller providing a secondary buffer!
}



size_t gb_get_triangle_mesh_num_bytes(const gb_triangle_mesh* mesh)
{
	return gb_get_triangle_mesh_num_bytes_v0( (const gb_triangle_mesh_V0*)mesh );
}
void gb_store_triangle_mesh(const gb_triangle_mesh* mesh, void* buffer)
{
	return gb_store_triangle_mesh_v0((const gb_triangle_mesh_V0*)mesh, buffer);
}
void gb_map_triangle_mesh(void* serialized_mesh_buffer, gb_triangle_mesh* mesh)
{
	gb_map_triangle_mesh_v0(serialized_mesh_buffer, (gb_triangle_mesh_V0*)mesh);
}
