using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection.PortableExecutable;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;
using System.Xml.Linq;

namespace gb
{

    public interface itriangle_mesh
    {
        Span<double> vertices_ref();
        Span<int> triangles_ref();
    }

    public enum attribute_type
    {
	    Undefined = 0,
	    Color = 1,
	    Normal = 2,
	    UV = 3,

	    //! types >= ClientDefined are available for use by clients, eg to describe extended attributes
	    ClientDefined = 8
    }

    public enum element_type
    {
	    Float = 0,

	    //! types >= ClientDefined are available for use by clients, eg to describe extended attibutes
	    ClientDefined = 8
    }

    public enum attribute_storage_mode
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
    }




    [StructLayout(LayoutKind.Sequential, Pack = 4)]
    public struct attribute_info
    {
        public uint num_elements = 0;
        public uint num_channels = 0;
        public attribute_storage_mode storage_mode = attribute_storage_mode.PerVertex;
        public element_type element_type = element_type.Float;
	    public attribute_type attribute_type = attribute_type.Undefined;

        public attribute_info() { }
        public attribute_info(int elementcount, int channels, attribute_storage_mode storage, element_type datatype, attribute_type attribtype) {
            num_elements = (uint)elementcount;
            num_channels = (uint)channels;
            storage_mode = storage; element_type = datatype; attribute_type = attribtype;
        }
        public attribute_info(packed_attribute_info packed)
        {
            num_elements = packed.num_elements;
            num_channels = packed.num_channels;
            storage_mode = (attribute_storage_mode)packed.storage_mode;
            element_type = (element_type)packed.element_type;
            attribute_type = (attribute_type)packed.attribute_type;
        }
        public attribute_info(ulong packed) : this(new packed_attribute_info(packed)) { }
        public ulong packed() { return new packed_attribute_info(this).value; } 
    };

    [StructLayout(LayoutKind.Explicit)]
    public struct packed_attribute_info
    {
        [FieldOffset(0)] public uint num_elements;       // number of elements

        [FieldOffset(4)] public byte num_channels;       // number of channels per element
        [FieldOffset(5)] public byte storage_mode;       // attribute_storage_mode enum value
        [FieldOffset(6)] public byte element_type;       // element_type enum value, currently only float
        [FieldOffset(7)] public byte attribute_type;     // attribute_type enum value

        [FieldOffset(0)] public ulong value;        // all fields packed

        public packed_attribute_info(ulong packed_value)
        {
            this.value = packed_value;
        }
        public packed_attribute_info(attribute_info info)
        {
            this.value = 0;
            this.num_elements = info.num_elements;
            this.num_channels = (byte)info.num_channels;
            this.storage_mode = (byte)info.storage_mode;
            this.element_type = (byte)info.element_type;
            this.attribute_type = (byte)info.element_type;
        }
    }



    public struct triangle_mesh_base_attribute
    {
        //! gb_packed_attribute_info struct, stored as 64-bit integer
        //! unpack: gb_packed_attribute_info info; tmp.value = attribute_info;
        //! Note that num_elements can also be extracted via (attribute_info & 0xFFFF)
        public ulong attribute_info = 0;
        public attribute_info get_attribute_info() { return new attribute_info(this.attribute_info); }

        //! optional list of length num_elements * num_channels
        public Memory<byte> element_list_buffer = Memory<byte>.Empty;
        public Span<float> element_list_ref_float()
        {
            return MemoryMarshal.Cast<byte, float>(element_list_buffer.Span);
        }


        //! optional index list, length depends on attribute_info.storage_mode (may be null)
        //! -1 is allowed and indicates that the value is not defined for that element
        public Memory<byte> index_list_buffer = Memory<byte>.Empty;
        public Span<int> index_list_ref()
        {
            return MemoryMarshal.Cast<byte, int>(index_list_buffer.Span);
        }

        public triangle_mesh_base_attribute() { }
    }
    [System.Runtime.CompilerServices.InlineArray(3)]
    public struct normals_attribute_array
    {
        private triangle_mesh_base_attribute _element0;
    }
    [System.Runtime.CompilerServices.InlineArray(4)]
    public struct uvs_attribute_array
    {
        private triangle_mesh_base_attribute _element0;
    }



    public struct triangle_mesh : itriangle_mesh
    {
        public ulong mesh_info { get; set; } = 0;

        //todo: support this? obviously cannot be serialized...but could be used to pass custom data
        //void* extended_mesh_info;

        public ulong num_vertices { get; set; } = 0;
        public Memory<byte> vertices_buffer;
        public Span<double> vertices_ref()
        {
            return MemoryMarshal.Cast<byte, double>(vertices_buffer.Span);
        }

        public ulong num_triangles = 0;
        public Memory<byte> triangles_buffer;
        public Span<int> triangles_ref()
        {
            return MemoryMarshal.Cast<byte, int>(triangles_buffer.Span);
        }

        public triangle_mesh()
        {
        }

        public ulong num_face_group_sets = 0;
        //! optional list of length=(num_triangles*num_face_group_sets). group sets are stored sequentially.
        public Memory<byte> face_groups_buffer = Memory<byte>.Empty;
        public Span<int> face_groups_ref()
        {
            return MemoryMarshal.Cast<byte, int>(face_groups_buffer.Span);
        }

        //! optional list of length=(num_triangles)
        public Memory<byte> material_ids_buffer = Memory<byte>.Empty;
        public Span<int> material_ids_ref()
        {
            return MemoryMarshal.Cast<byte, int>(material_ids_buffer.Span);
        }
        public bool has_material_ids { get { return !material_ids_buffer.IsEmpty; } }

        //! optional color attribute (if num_elements=0, color is undefined)
        //! num_elements can be extracted as (color_attribute.attribute_info & 0xFFFF)
        public triangle_mesh_base_attribute color_attribute = new triangle_mesh_base_attribute();
        public bool has_color_attribute { get { return !color_attribute.element_list_buffer.IsEmpty; } }

        //! up to 3 normal attributes
        public ulong num_normal_attributes = 0;
        public normals_attribute_array normal_attributes = new normals_attribute_array();
        //triangle_mesh_base_attribute[] normal_attributes = new triangle_mesh_base_attribute[3];

        //! up to 4 UV sets
        public ulong num_uv_attributes = 0;
        public uvs_attribute_array uv_attributes = new uvs_attribute_array();

        //! arbitrary number of additional attributes can be appended, but
        //! this either requires storing in a separate array, or storing this
        //! mesh struct in a larger memory block of size (sizeof(gb_triangle_mesh) + num_extended_attributes*sizeof(gb_triangle_mesh_base_attribute))
        public ulong num_extended_attributes = 0;
        public triangle_mesh_base_attribute[]? extended_attributes = null;





    }






}
