using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace gb
{
    public class triangle_mesh_util
    {
        public static void MapFromBytes(byte[] buffer, ref triangle_mesh mesh)
        {
            MapFromBytes_v0(buffer, ref mesh);
        }

        public static int ValidateMesh(ref triangle_mesh mesh, bool validate_indices)
        {
			return ValidateMesh_v0(ref mesh, validate_indices);
        }


        //-------------------------------------
        //-------------------------------------
        //-------------------------------------


        public static int ValidateMesh_v0(ref triangle_mesh mesh, bool validate_indices)
        {
   //			triangle_mesh_info info;
			//unpack_triangle_mesh_info(mesh.mesh_info, &info);
			//if ((uint)info.version >= (uint)triangle_mesh_version.Version0)
			//	return 1;

			if ((mesh.num_face_group_sets > 0 && mesh.face_groups_buffer.IsEmpty)
				|| (mesh.face_groups_buffer.IsEmpty == false && mesh.num_face_group_sets == 0))
				return 3;

			if ( mesh.num_normal_attributes >= 3)
				return 3;
            if (mesh.num_uv_attributes >= 4)
				return 3;

            if (validate_indices) {
				Span<int> triangles = mesh.triangles_ref();
				for (int ti = 0; ti < (int)mesh.num_triangles; ++ti) {
					for (int j = 0; j < 3; ++j) {
						int index = triangles[3* ti + j];
						if (index >= (int)mesh.num_vertices)
							return 10;
					}
				}
			}

			if (mesh.has_color_attribute) {
                int result = ValidateMeshAttribute_v0(ref mesh, ref mesh.color_attribute, validate_indices);
				if (result != 0)
					return (result << 16) | 20;
			}

			for (int i = 0; i < (int)mesh.num_normal_attributes; ++i) {
				int result = ValidateMeshAttribute_v0(ref mesh, ref mesh.normal_attributes[i], validate_indices);
				if (result != 0)
					return (result << 16) | 21;
			}
			for (int i = 0; i < (int)mesh.num_uv_attributes; ++i) {
                int result = ValidateMeshAttribute_v0(ref mesh, ref mesh.uv_attributes[i], validate_indices);
				if (result != 0)
					return (result << 16) | 22;
			}

			return 0;         
        }
        public static int ValidateMeshAttribute_v0(ref triangle_mesh mesh, ref triangle_mesh_base_attribute attribute, bool validate_indices)
        {
			attribute_info info = attribute.get_attribute_info();

	        if ((uint)info.attribute_type == 0 || (uint)info.attribute_type > (uint)attribute_type.UV)
		        return 1;

	        if ((uint)info.storage_mode > (uint)attribute_storage_mode.PerTriangleVertexIndex)
		        return 2;

	        // sanity-check element list
	        if (attribute.element_list_buffer.IsEmpty)
		        return 3;
	        if (info.num_channels == 0 || info.num_elements == 0)
		        return 3;

	        // sanity-check index list
	        if ((uint)info.storage_mode <= (uint)attribute_storage_mode.PerTriangleVertex) {
		        if (attribute.index_list_buffer.IsEmpty == false) return 4;
	        } else {
		        if (attribute.index_list_buffer.IsEmpty) return 4;
	        }

	        switch (info.storage_mode)
	        {
				case attribute_storage_mode.PerVertex:
					if (info.num_elements != mesh.num_vertices) return 5;
					break;
				case attribute_storage_mode.PerTriangle:
					if (info.num_elements != mesh.num_triangles) return 5;
					break;
				case attribute_storage_mode.PerTriangleVertex:
					if (info.num_elements != (mesh.num_triangles*3) ) return 5;
					break;
				// for these types, num_elements can be anything...
				case attribute_storage_mode.PerVertexIndex:
				case attribute_storage_mode.PerTriangleIndex:
				case attribute_storage_mode.PerTriangleVertexIndex:
					break;
	        }

	        if (validate_indices)
	        {
		        int nv = (int)mesh.num_vertices, nt = (int)mesh.num_triangles;
                int ne = (int)info.num_elements;
				Span<int> index_list = attribute.index_list_ref();
		        switch (info.storage_mode)
		        {
					case attribute_storage_mode.PerVertexIndex:
						for (int vi = 0; vi < nv; ++vi) {
							int index = index_list[vi];
							if (index < -1 || index >= ne)
								return 6;
						}
						break;

					case attribute_storage_mode.PerTriangleIndex:
						for (int ti = 0; ti < nt; ++ti) {
							int index = index_list[ti];
							if (index < -1 || index >= ne)
								return 6;
						}
						break;

					case attribute_storage_mode.PerTriangleVertexIndex:
						for (int ti = 0; ti < nt; ++ti) {
							for (int j = 0; j < 3; ++j) {
								int index = index_list[3*ti+j];
								if (index < -1 || index >= ne)
									return 6;
							}
						}
						break;
		        }
	        }
			return 0;
        }


        internal static void MapFromBytes_v0(byte[] buffer, ref triangle_mesh mesh)
        {
            using (BinaryReader r = new BinaryReader(new MemoryStream(buffer)))
            {
                mesh.mesh_info = r.ReadUInt64();

                mesh.num_vertices = r.ReadUInt64();
                assign_buffer(r, buffer, ref mesh.vertices_buffer, (int)(3*mesh.num_vertices*sizeof(double)) );

                mesh.num_triangles = r.ReadUInt64();
                assign_buffer(r, buffer, ref mesh.triangles_buffer, (int)(3 * mesh.num_triangles * sizeof(int)));

                mesh.num_face_group_sets = r.ReadUInt64();
                if (mesh.num_face_group_sets > 0) 
                    assign_buffer(r, buffer, ref mesh.face_groups_buffer, (int)(mesh.num_face_group_sets * mesh.num_triangles * sizeof(int)));

                ulong has_materials = r.ReadUInt64();
                if (has_materials != 0) 
                    assign_buffer(r, buffer, ref mesh.material_ids_buffer, (int)(mesh.num_triangles * sizeof(int)));

                ulong has_colors = r.ReadUInt64();
                if (has_colors != 0)
                    MapAttributeFromBytes_v0(r, buffer, ref mesh, ref mesh.color_attribute);

                mesh.num_normal_attributes = Math.Clamp(r.ReadUInt64(), 0, 2);
                for (int j = 0; j < (int)mesh.num_normal_attributes; ++j)
                    MapAttributeFromBytes_v0(r, buffer, ref mesh, ref mesh.normal_attributes[j]);

                mesh.num_uv_attributes = Math.Clamp(r.ReadUInt64(), 0, 3);
                for (int j = 0; j < (int)mesh.num_uv_attributes; ++j)
                    MapAttributeFromBytes_v0(r, buffer, ref mesh, ref mesh.uv_attributes[j]);

                mesh.num_extended_attributes = r.ReadUInt64();
                if ( mesh.num_extended_attributes > 0 ) {
                    mesh.extended_attributes = new triangle_mesh_base_attribute[mesh.num_extended_attributes];
                    for ( int j = 0; j < (int)mesh.num_extended_attributes; ++j ) {
                        MapAttributeFromBytes_v0(r, buffer, ref mesh, ref mesh.extended_attributes![j]);
                    }
                }
            }
        }




        internal static void MapAttributeFromBytes_v0(BinaryReader r, byte[] buffer, ref triangle_mesh mesh, ref triangle_mesh_base_attribute attrib)
        {
            attrib.attribute_info = r.ReadUInt64();
            attribute_info info = new attribute_info(attrib.attribute_info);

            int element_size = sizeof(float);        // currently all attributes store floats
            assign_buffer(r, buffer, ref attrib.element_list_buffer, (int)(info.num_elements * info.num_channels * element_size));

            if (info.storage_mode == attribute_storage_mode.PerVertexIndex)
                assign_buffer(r, buffer, ref attrib.index_list_buffer, (int)(mesh.num_vertices * sizeof(int)));
            else if (info.storage_mode == attribute_storage_mode.PerTriangleIndex)
                assign_buffer(r, buffer, ref attrib.index_list_buffer, (int)(mesh.num_triangles * sizeof(int)));
            else if (info.storage_mode == attribute_storage_mode.PerTriangleVertexIndex)
                assign_buffer(r, buffer, ref attrib.index_list_buffer, (int)(mesh.num_triangles * 3 * sizeof(int)));
        }
  
        internal static void assign_buffer(BinaryReader r, byte[] source_buffer, ref Memory<byte> memory, int num_bytes)
        {
            memory = new Memory<byte>(source_buffer, (int)r.BaseStream.Position, num_bytes);
            r.BaseStream.Seek(num_bytes, SeekOrigin.Current);
        }

        private triangle_mesh_util() { }

    }
}
