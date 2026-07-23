#pragma once

#include "gbconfig.h"
#include "geometrybuffers/triangle_mesh.h"


#ifdef __cplusplus
extern "C"
{
#endif


GEOMETRYBUFFERS_API
size_t gb_get_triangle_mesh_num_bytes(const gb_triangle_mesh* mesh);

GEOMETRYBUFFERS_API
void gb_store_triangle_mesh(const gb_triangle_mesh* mesh, void* buffer);

GEOMETRYBUFFERS_API
void gb_map_triangle_mesh(void* serialized_mesh_buffer, gb_triangle_mesh* mesh);


#ifdef __cplusplus
}
#endif

