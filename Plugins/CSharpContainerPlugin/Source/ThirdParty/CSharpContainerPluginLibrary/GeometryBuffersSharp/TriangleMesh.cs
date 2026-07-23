using System;
using System.Diagnostics;
using System.Runtime.InteropServices;

namespace gb
{
    public struct TypedByteBuffer<T> where T: struct
    {
        public byte[]? buffer = null;
        public int element_size;
        public Type element_type;

        public TypedByteBuffer(int sizeof_element) {
            element_size = sizeof_element;
            element_type = typeof(T);
        }

        public bool IsEmpty { get { return buffer == null || buffer.Length == 0; } }

        public Span<T> Initialize(int num_elements)
        {
            buffer = new byte[num_elements * element_size];
            return GetSpan();
        }
        public Span<T> GetSpan()
        {
            return MemoryMarshal.Cast<byte, T>(new Span<byte>(buffer));
        }

        public Memory<byte> GetMemory()
        {
            return new Memory<byte>(this.buffer);
        }

    }


    public struct TriangleMeshBaseAttribute
    {
        //! gb_packed_attribute_info struct, stored as 64-bit integer
        //! unpack: gb_packed_attribute_info info; tmp.value = attribute_info;
        //! Note that num_elements can also be extracted via (attribute_info & 0xFFFF)
        public attribute_info info;

        //! optional list of length num_elements * num_channels
        public TypedByteBuffer<float> element_list;

        //! optional index list, length depends on attribute_info.storage_mode (may be null)
        //! -1 is allowed and indicates that the value is not defined for that element
        public TypedByteBuffer<int> index_list;

        public bool IsEmpty { get { return element_list.IsEmpty; } }

        private void init_float()
        {
            info = new attribute_info();
            element_list = new(sizeof(float));
            index_list = new(sizeof(int));
        }

        public Span<float> Initialize_PerVertex(TriangleMesh mesh, int num_channels, attribute_type attribtype, element_type datatype = element_type.Float) {
            Debug.Assert(datatype == element_type.Float);
            init_float();
            info = new attribute_info((int)mesh.num_vertices, num_channels, attribute_storage_mode.PerVertex, datatype, attribtype);
            return element_list.Initialize((int)mesh.num_vertices * num_channels);
        }
        public Span<float> Initialize_PerTriangle(TriangleMesh mesh, int num_channels, attribute_type attribtype, element_type datatype = element_type.Float) {
            Debug.Assert(datatype == element_type.Float);
            init_float();
            info = new attribute_info((int)mesh.num_triangles, num_channels, attribute_storage_mode.PerTriangle, datatype, attribtype);
            return element_list.Initialize((int)mesh.num_triangles * num_channels);
        }
        public Span<float> Initialize_PerTriangleVertex(TriangleMesh mesh, int num_channels, attribute_type attribtype, element_type datatype = element_type.Float) {
            Debug.Assert(datatype == element_type.Float);
            init_float();
            info = new attribute_info((int)mesh.num_triangles*3, num_channels, attribute_storage_mode.PerTriangleVertex, datatype, attribtype);
            return element_list.Initialize((int)mesh.num_triangles * 3 * num_channels);
        }


        public void map_to(ref triangle_mesh_base_attribute attrib)
        {
            attrib.attribute_info = this.info.packed();
            attrib.element_list_buffer = this.element_list.GetMemory();
            if (this.index_list.buffer != null)
                attrib.index_list_buffer = this.index_list.GetMemory();
        }


    }

    [System.Runtime.CompilerServices.InlineArray(3)]
    public struct AttributeArray3
    {
        private TriangleMeshBaseAttribute _element0;
    }
    [System.Runtime.CompilerServices.InlineArray(4)]
    public struct AttributeArray4
    {
        private TriangleMeshBaseAttribute _element0;
    }



    public class TriangleMesh
    {
        public TriangleMesh()
        {
            vertices = new TypedByteBuffer<double>(sizeof(double));
            triangles = new TypedByteBuffer<int>(sizeof(int));
            face_groups = new TypedByteBuffer<int>(sizeof(int));
            material_ids = new TypedByteBuffer<int>(sizeof(int));
        }

        //! gb_packed_triangle_mesh_info struct
        public ulong mesh_info = (ulong)1;      // hardcoded version temporarily

        //todo: support this? obviously cannot be serialized...but could be used to pass custom data
        //void* extended_mesh_info;

        public ulong num_vertices = 0;
        TypedByteBuffer<double> vertices;
        public Span<double> InitVertices(int count)
        {
            num_vertices = (ulong)count;
            return vertices.Initialize(3 * count);
        }

        public ulong num_triangles = 0;
        TypedByteBuffer<int> triangles;
        public Span<int> InitTriangles(int count)
        {
            num_triangles = (ulong)count;
            return triangles.Initialize(3*count);
        }

        public ulong num_face_group_sets = 0;
        //! optional list of length=(num_triangles*num_face_group_sets). group sets are stored sequentially.
        public TypedByteBuffer<int> face_groups;

        //! optional list of length=(num_triangles)
        public TypedByteBuffer<int> material_ids;

        //! optional color attribute (if num_elements=0, color is undefined)
        //! num_elements can be extracted as (color_attribute.attribute_info & 0xFFFF)
        public TriangleMeshBaseAttribute color_attribute = new TriangleMeshBaseAttribute();

        //! up to 3 normal attributes
        public ulong num_normal_attributes = 0;
        public AttributeArray3 normal_attributes = new AttributeArray3();

        //! up to 4 UV sets
        public ulong num_uv_attributes = 0;
        public AttributeArray4 uv_attributes = new AttributeArray4();

        //! arbitrary number of additional attributes can be appended, but
        //! this either requires storing in a separate array, or storing this
        //! mesh struct in a larger memory block of size (sizeof(gb_triangle_mesh) + num_extended_attributes*sizeof(gb_triangle_mesh_base_attribute))
        public ulong num_extended_attributes = 0;
        public TriangleMeshBaseAttribute[]? extended_attributes = null;



        public void ToMeshInterface(ref triangle_mesh mesh)
        {
            mesh.mesh_info = this.mesh_info;

            mesh.num_vertices = this.num_vertices;
            mesh.vertices_buffer = this.vertices.GetMemory();

            mesh.num_triangles = this.num_triangles;
            mesh.triangles_buffer = this.triangles.GetMemory();

            if (this.num_face_group_sets > 0 && this.face_groups.IsEmpty == false)
            {
                mesh.num_face_group_sets = this.num_face_group_sets;
                mesh.face_groups_buffer = this.face_groups.GetMemory();
            }

            if (this.material_ids.IsEmpty == false)
                mesh.material_ids_buffer = this.material_ids.GetMemory();

            if (this.color_attribute.IsEmpty == false)
                this.color_attribute.map_to(ref mesh.color_attribute);

            mesh.num_normal_attributes = this.num_normal_attributes;
            for (int j = 0; j < (int)mesh.num_normal_attributes; ++j)
                this.normal_attributes[j].map_to(ref mesh.normal_attributes[j]);

            mesh.num_uv_attributes = this.num_uv_attributes;
            for (int j = 0; j < (int)mesh.num_uv_attributes; ++j)
                this.uv_attributes[j].map_to(ref mesh.uv_attributes[j]);

        }

    }
}
