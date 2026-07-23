#pragma once

#include <stdint.h>
#include "geometrybuffers/gbconfig.h"


#ifdef __cplusplus
extern "C"
{
#endif

enum class gb_attribute_type
{
	Undefined = 0,
	Color = 1,
	Normal = 2,
	UV = 3,

	//! types >= ClientDefined are available for use by clients, eg to describe extended attributes
	ClientDefined = 8
};

enum class gb_element_type
{
	Float = 0,

	//! types >= ClientDefined are available for use by clients, eg to describe extended attibutes
	ClientDefined = 8
};


enum class gb_attribute_storage_mode
{
	//! attribute array is one-value-per-vertex, index array is null
	PerVertex = 0,
	//! attribute array is one-value-per-triangle, index array is null
	PerTriangle = 1,
	//! attribute array is one-value-per-triangle-vertex (ie 3*num_triangles), index array is null
	PerTriangleVertex = 2,

	//! attribute array is list of colors, index array is one-value-per-vertex
	PerVertexIndex = 3,
	//! attribute array is list of colors, index array is one-value-per-triangle
	PerTriangleIndex = 4,
	//! attribute array is list of colors, index array is one-value-per-triangle-vertex (ie 3*num_triangles)
	PerTriangleVertexIndex = 5,

	//! types >= ClientDefined are available for use by clients, eg to describe extended attibutes
	ClientDefined = 8
};


#pragma pack(push, 4)
struct gb_attribute_info
{
	uint32_t num_elements;
	uint32_t num_channels;
	gb_attribute_storage_mode storage_mode;
	gb_element_type element_type;
	gb_attribute_type attribute_type;
};
#pragma pack(pop)


#pragma pack(push, 8)
struct gb_packed_attribute_info
{
	union {
		struct {
			uint32_t num_elements;		// number of elements

			uint8_t num_channels;		// number of channels per element
			uint8_t storage_mode;		// gb_attribute_storage_mode enum value
			uint8_t element_type;		// currently only float
			uint8_t attribute_type;		// gb_attribute_type enum value
		};
		uint64_t value;
	};
};
#pragma pack(pop)


//! "base class" for attribute types below - they all have the same layout
//! of members, and so can be processed generically using this base type.
//! attribute_info field can be used to determine the actual type
#pragma pack(push, 8)
struct GEOMETRYBUFFERS_API gb_triangle_mesh_base_attribute
{
	//! gb_packed_attribute_info struct, stored as 64-bit integer
	//! unpack: gb_packed_attribute_info info; tmp.value = attribute_info;
	//! Note that num_elements can also be extracted via (attribute_info & 0xFFFF)
	uint64_t attribute_info;
	//! optional list of length num_elements * num_channels
	void* element_list;
	//! optional index list, length depends on attribute_info.storage_mode (may be null)
	//! -1 is allowed and indicates that the value is not defined for that element
	int32_t* index_list;
};
#pragma pack(pop)


#pragma pack(push, 8)
struct GEOMETRYBUFFERS_API gb_triangle_mesh_color_attribute
{
	uint64_t attribute_info;		
	float* color_list;
	int32_t* color_indices;
};
#pragma pack(pop)

#pragma pack(push, 8)
struct GEOMETRYBUFFERS_API gb_triangle_mesh_normal_attribute
{
	uint64_t attribute_info;
	float* normal_list;
	int32_t* normal_indices;
};
#pragma pack(pop)

#pragma pack(push,8)
struct GEOMETRYBUFFERS_API gb_triangle_mesh_uv_attribute
{
	uint64_t attribute_info;
	float* uv_list;
	int32_t* uv_indices;
};
#pragma pack(pop)



enum class gb_triangle_mesh_version
{
	Version0 = 1,


	CurrentVersion = 1
};


#pragma pack(push, 8)
struct gb_packed_triangle_mesh_info
{
	union {
		struct {
			uint16_t version;		// gb_triangle_mesh_version enum value

			// things to store here: lhs/rhs, coord system, color order, color type (real/byte-encoded/hdr?)
			uint8_t reserved0;
			uint8_t reserved1;
			uint32_t reserved4;
		};
		uint64_t value;
	};
};
#pragma pack(pop)


#pragma pack(push, 4)
struct gb_triangle_mesh_info
{
	gb_triangle_mesh_version version;
};
#pragma pack(pop)




#pragma pack(push,8)
struct GEOMETRYBUFFERS_API gb_triangle_mesh
{
	//! gb_packed_triangle_mesh_info struct
	uint64_t mesh_info;

	//todo: support this? obviously cannot be serialized...but could be used to pass custom data
	//void* extended_mesh_info;

	uint64_t num_vertices;
	double* vertices;

	uint64_t num_triangles;
	int32_t* triangles;

	uint64_t num_face_group_sets;
	//! optional list of length=(num_triangles*num_face_group_sets). group sets are stored sequentially.
	int32_t* face_groups;

	//! optional list of length=(num_triangles)
	int32_t* material_ids;

	//! optional color attribute (if num_elements=0, color is undefined)
	//! num_elements can be extracted as (color_attribute.attribute_info & 0xFFFF)
	gb_triangle_mesh_color_attribute color_attribute;

	//! up to 3 normal attributes
	uint64_t num_normal_attributes;
	gb_triangle_mesh_normal_attribute normal_attributes[3];

	//! up to 4 UV sets
	uint64_t num_uv_attributes;
	gb_triangle_mesh_uv_attribute uv_attributes[4];

	//! arbitrary number of additional attributes can be appended, but
	//! this either requires storing in a separate array, or storing this
	//! mesh struct in a larger memory block of size (sizeof(gb_triangle_mesh) + num_extended_attributes*sizeof(gb_triangle_mesh_base_attribute))
	uint64_t num_extended_attributes;
	gb_triangle_mesh_base_attribute* extended_attributes;
};
#pragma pack(pop)




//! initialize all fields to 0/null
GEOMETRYBUFFERS_API
void gb_initialize_triangle_mesh(gb_triangle_mesh* mesh, gb_triangle_mesh_version version);

GEOMETRYBUFFERS_API
void gb_unpack_triangle_mesh_info(uint64_t packed_mesh_info, gb_triangle_mesh_info* result);

GEOMETRYBUFFERS_API
void gb_initialize_triangle_mesh_attribute(
	gb_triangle_mesh_base_attribute* attribute, gb_attribute_info attribute_info);

GEOMETRYBUFFERS_API
void gb_unpack_triangle_mesh_attribute_info(uint64_t packed_attribute_info, gb_attribute_info* result);


GEOMETRYBUFFERS_API
uint32_t gb_validate_triangle_mesh(
	gb_triangle_mesh* mesh,
	int validate_indices);


GEOMETRYBUFFERS_API
uint32_t gb_validate_triangle_mesh_attribute(
	gb_triangle_mesh* mesh,
	gb_triangle_mesh_base_attribute* attribute,
	int validate_indices);



#ifdef __cplusplus
}
#endif
