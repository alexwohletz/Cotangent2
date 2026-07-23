using g3;
using gb;

namespace gs
{
    public struct DMesh3ConversionOptions
    {
        //! these will be all false in default construction!
        public bool bGroups;
        public bool bColors;
        public bool bNormals;
        public bool bUVs;
        public DMesh3ConversionOptions() {
            bGroups = true;
            bColors = true;
            bNormals = true;
            bUVs = true;              
        }
    }

    public class DMesh3Conversion
    {
        public static gb.TriangleMesh DMesh3_to_TriangleMesh(DMesh3 MeshIn, DMesh3ConversionOptions options)
        {
            // currently require compacted mesh, could avoid by using mapping buffers
            DMesh3 Mesh = MeshIn;
            if (MeshIn.IsCompact == false)
            {
                Mesh = new DMesh3();
                Mesh.CompactCopy(MeshIn);
            }

            gb.TriangleMesh ConvertedMesh = new gb.TriangleMesh();

            int NumVertices = Mesh.VertexCount;
            int NumTriangles = Mesh.TriangleCount;

            Span<double> Vertices = ConvertedMesh.InitVertices(NumVertices);
            for (int vid = 0; vid < NumVertices; vid++)
            {
                Vector3d v = Mesh.GetVertex(vid);
                Vertices[3 * vid] = v.x;
                Vertices[3 * vid + 1] = v.y;
                Vertices[3 * vid + 2] = v.z;
            }

            Span<int> Triangles = ConvertedMesh.InitTriangles(NumTriangles);
            for (int tid = 0; tid < NumTriangles; tid++)
            {
                Index3i t = Mesh.GetTriangle(tid);
                Triangles[3 * tid] = t.a;
                Triangles[3 * tid + 1] = t.b;
                Triangles[3 * tid + 2] = t.c;
            }

            if (Mesh.HasTriangleGroups && options.bGroups)
            {
                Span<int> Groups = ConvertedMesh.face_groups.Initialize(NumTriangles);
                for (int j = 0; j < NumTriangles; ++j)
                    Groups[j] = Mesh.GetTriangleGroup(j);
            }

            if (Mesh.HasVertexColors && options.bColors)
            {
                Span<float> VertexColors = ConvertedMesh.color_attribute.Initialize_PerVertex(ConvertedMesh, 4, attribute_type.Color);
                for (int vid = 0; vid < NumVertices; vid++)
                {
                    Vector3f c = Mesh.GetVertexColor(vid);
                    VertexColors[4 * vid] = c.x;
                    VertexColors[4 * vid + 1] = c.x;
                    VertexColors[4 * vid + 2] = c.x;
                    VertexColors[4 * vid + 3] = 1.0f;
                }
            }

            if (options.bNormals)
            {
                MeshNormals? Normals = null;
                if (Mesh.HasVertexNormals == false)
                {
                    Normals = new MeshNormals(Mesh);
                    Normals.Compute();
                }
                Span<float> VertexNormals = ConvertedMesh.normal_attributes[0].Initialize_PerVertex(ConvertedMesh, 3, attribute_type.Normal);
                for (int vid = 0; vid < NumVertices; vid++)
                {
                    Vector3f n = (Normals == null) ? Mesh.GetVertexNormal(vid) : (Vector3f)Normals.Normals[vid];
                    VertexNormals[3 * vid] = n.x;
                    VertexNormals[3 * vid + 1] = n.y;
                    VertexNormals[3 * vid + 2] = n.z;
                }
                ConvertedMesh.num_normal_attributes = 1;
            }

            if (Mesh.HasVertexUVs && options.bUVs)
            {
                Span<float> VertexUVs = ConvertedMesh.uv_attributes[0].Initialize_PerVertex(ConvertedMesh, 2, attribute_type.UV);
                for (int vid = 0; vid < NumVertices; vid++)
                {
                    Vector2f uv = Mesh.GetVertexUV(vid);
                    VertexUVs[2 * vid] = uv.x;
                    VertexUVs[2 * vid + 1] = uv.y;
                }
                ConvertedMesh.num_uv_attributes = 1;
            }

            return ConvertedMesh;


        }


        public static byte[] DMesh3_To_GeometryBufferBytes(DMesh3 MeshIn, DMesh3ConversionOptions options)
        {
            TriangleMesh ConvertedMesh = DMesh3_to_TriangleMesh(MeshIn, options);

            gb.triangle_mesh write_mesh = new gb.triangle_mesh();
            ConvertedMesh.ToMeshInterface(ref write_mesh);

            ulong num_bytes = triangle_mesh_serialization.GetNumBytes(ref write_mesh);
            byte[] buffer = new byte[num_bytes];
            triangle_mesh_serialization.StoreToBuffer(ref write_mesh, buffer);
            return buffer;
        }


        public static DMesh3 triangle_mesh_To_DMesh3(ref triangle_mesh MeshIn)
        {
            DMesh3 ConvertedMesh = new DMesh3();

            Span<double> Vertices = MeshIn.vertices_ref();
            for ( int vi = 0; vi < (int)MeshIn.num_vertices; ++vi )
            {
                ConvertedMesh.AppendVertex( new Vector3d(Vertices[3*vi], Vertices[3*vi+1], Vertices[3*vi+2]));
            }

            bool bHaveGroups = MeshIn.num_face_group_sets > 0;
            Span<int> FaceGroups = MeshIn.face_groups_ref();

            Span<int> Triangles = MeshIn.triangles_ref();
            for ( int ti = 0; ti < (int)MeshIn.num_triangles; ++ti )
            {
                int group = (bHaveGroups) ? FaceGroups[ti] : -1;
                ConvertedMesh.AppendTriangle( new Index3i(Triangles[3*ti], Triangles[3*ti+1], Triangles[3*ti+2]), group );
            }

            return ConvertedMesh;
        }
    }
}
