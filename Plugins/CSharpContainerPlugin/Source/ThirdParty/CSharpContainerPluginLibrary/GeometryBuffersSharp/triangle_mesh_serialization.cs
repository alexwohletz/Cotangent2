using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace gb
{
    public class triangle_mesh_serialization
    {
        public static ulong GetNumBytes(ref triangle_mesh mesh)
        {
            return GetNumBytes_v0(ref mesh);
        }
        public static void StoreToBuffer(ref triangle_mesh mesh, byte[] buffer)
        {
            StoreToBuffer_v0(ref mesh, buffer);
        }

        //-------------------------------------
        //-------------------------------------
        //-------------------------------------


        internal static void StoreToBuffer_v0(ref triangle_mesh mesh, byte[] buffer)
        {
            if (buffer.Length == 0)
                throw new Exception("triangle_mesh_serialization.SerializeToBuffer: buffer must be initialized to size returned by GetNumBytes()");

            BinaryWriter writer = new BinaryWriter(new MemoryStream(buffer));

            writer.Write(mesh.mesh_info);
            writer.Write(mesh.num_vertices);
            writer.Write(mesh.vertices_buffer.Span);
            writer.Write(mesh.num_triangles);
            writer.Write(mesh.triangles_buffer.Span);

            writer.Write(mesh.num_face_group_sets);
            if (mesh.num_face_group_sets > 0)
                writer.Write(mesh.face_groups_buffer.Span);

            ulong has_materials = mesh.has_material_ids ? 1u : 0u;
            writer.Write(has_materials);
            if (has_materials != 0)
                writer.Write(mesh.material_ids_buffer.Span);

            ulong has_colors = mesh.has_color_attribute ? 1u : 0u;
            writer.Write(has_colors);
            if (has_colors != 0)
                StoreAttributeToBuffer_v0(ref mesh, ref mesh.color_attribute, writer);

            writer.Write(mesh.num_normal_attributes);
            for (int j = 0; j < (int)mesh.num_normal_attributes; ++j)
                StoreAttributeToBuffer_v0(ref mesh, ref mesh.normal_attributes[j], writer);

            writer.Write(mesh.num_uv_attributes);
            for (int j = 0; j < (int)mesh.num_uv_attributes; ++j)
                StoreAttributeToBuffer_v0(ref mesh, ref mesh.uv_attributes[j], writer);

            writer.Write(mesh.num_extended_attributes);
            for (int j = 0; j < (int)mesh.num_extended_attributes; ++j)
                StoreAttributeToBuffer_v0(ref mesh, ref mesh.extended_attributes![j], writer);
        }
        internal static void StoreAttributeToBuffer_v0(ref triangle_mesh mesh, ref triangle_mesh_base_attribute attrib, BinaryWriter writer)
        {
            attribute_info info = attrib.get_attribute_info();

            writer.Write(attrib.attribute_info);
            writer.Write(attrib.element_list_buffer.Span);

            if (info.storage_mode == attribute_storage_mode.PerVertexIndex)
                writer.Write(attrib.index_list_buffer.Span);
            else if (info.storage_mode == attribute_storage_mode.PerTriangleIndex)
                writer.Write(attrib.index_list_buffer.Span);
            else if (info.storage_mode == attribute_storage_mode.PerTriangleVertexIndex)
                writer.Write(attrib.index_list_buffer.Span);
        }


        public static ulong GetNumBytes_v0(ref triangle_mesh mesh)
        {
            ulong accum = 0;
            accum += sizeof(ulong); // mesh.mesh_info
            accum += sizeof(ulong); // mesh.num_vertices
            accum += 3 * mesh.num_vertices * sizeof(double);
            accum += sizeof(ulong); // mesh.num_triangles
            accum += 3 * mesh.num_triangles * sizeof(int);
            accum += sizeof(ulong); // mesh.num_face_group_sets
            if (mesh.num_face_group_sets > 0)
                accum += mesh.num_face_group_sets * mesh.num_triangles * sizeof(int);
            accum += sizeof(ulong);      // does mesh have material IDs
            if (mesh.has_material_ids)
                accum += mesh.num_triangles * sizeof(int);
            accum += sizeof(ulong);      // does mesh have colors
            if (mesh.has_color_attribute)
                accum += GetNumAttributeBytes_v0(ref mesh, ref mesh.color_attribute);
            accum += sizeof(ulong); // mesh.num_normal_attributes
            for (int j = 0; j < (int)mesh.num_normal_attributes; ++j)
                accum += GetNumAttributeBytes_v0(ref mesh, ref mesh.normal_attributes[j]);
            accum += sizeof(ulong); // mesh.num_uv_attributes
            for (int j = 0; j < (int)mesh.num_uv_attributes; ++j)
                accum += GetNumAttributeBytes_v0(ref mesh, ref mesh.uv_attributes[j]);
            accum += sizeof(ulong); // mesh.num_extended_attributes
            if (mesh.num_extended_attributes > 0 && mesh.extended_attributes != null)
            {
                for (int j = 0; j < (int)mesh.num_extended_attributes; ++j)
                    accum += GetNumAttributeBytes_v0(ref mesh, ref mesh.extended_attributes![j]);
            }

            return accum;
        }
        internal static ulong GetNumAttributeBytes_v0(ref triangle_mesh mesh, ref triangle_mesh_base_attribute attrib)
        {
            attribute_info info = attrib.get_attribute_info();

            ulong accum = 0;
            accum += sizeof(ulong); // attribute->attribute_info

            ulong element_size = sizeof(float);        // currently all attributes store floats
            accum += info.num_elements * info.num_channels * element_size;        // element_list memory

            if (info.storage_mode == attribute_storage_mode.PerVertexIndex)
                accum += mesh.num_vertices * sizeof(int);
            else if (info.storage_mode == attribute_storage_mode.PerTriangleIndex)
                accum += mesh.num_triangles * sizeof(int);
            else if (info.storage_mode == attribute_storage_mode.PerTriangleVertexIndex)
                accum += mesh.num_triangles * 3 * sizeof(int);

            return accum;
        }


    }

}
