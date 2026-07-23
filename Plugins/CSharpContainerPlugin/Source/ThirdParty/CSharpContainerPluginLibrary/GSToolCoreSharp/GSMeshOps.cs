using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;
using gb;
using g3;
using gs;

namespace GSToolCore
{
    public static class GSMeshOps
    {
        public static int AllocateNewMeshProcess(IntPtr arg, int argLength)
        {
            return -1;
        }


        public static int AppendNewInputMesh(IntPtr arg, int argLength) 
        {
            return -1;
        }


        public static int RunMeshProcess_AutoRepair(IntPtr arg, int argLength)
        {
            return -1;
        }


        public static int GetMeshProcessOutputInfo(IntPtr arg, int argLength)
        {
            return -1;
        }


        public static int GetMeshProcessOutputMesh(IntPtr arg, int argLength)
        {
            return -1;
        }


        public enum EMeshOpReturnCodes
        {
            Ok = 0,
            InvalidInputMesh = 1,

            InputMeshTooLarge = 100
        }


        [StructLayout(LayoutKind.Sequential, Pack=4)]
        public struct PackedMesh
        {
            public IntPtr Buffer;
            public long TotalBytes;
        }

        [StructLayout(LayoutKind.Sequential, Pack = 4)]
        public struct CallbackParams
        {
            public IntPtr PointerA;
            public IntPtr PointerB;
            public IntPtr PointerC;
            public long ValueA;
            public long ValueB;
            public long ValueC;
        }


        // todo: this will be limited to 2gb or 4gb buffers. to pass larger they need to be
        // stored in chunks...could pass void** buffer for example
        [UnmanagedFunctionPointer(CallingConvention.Cdecl, CharSet = CharSet.Auto, SetLastError = true)]
        public delegate void ReadMeshCallbackFunc(PackedMesh Mesh, CallbackParams CallerParams);


        [StructLayout(LayoutKind.Sequential, Pack=4)]
        public struct AutoRepairOptions
        {
            public int bValidateInputMesh = 1;
            public double RepairTolerance = MathUtil.ZeroTolerancef;
            public double MinEdgeLengthTol = 0.0001;
            public int ErosionIterations = 5;
            public int RemoveMode = 0;      // 0 = None, 1 = Interior, 2 = Occluded

            public AutoRepairOptions() {}
        }


        public unsafe delegate int AutoRepairMesh_defn(PackedMesh MeshIn, ReadMeshCallbackFunc ReturnMeshCallback, CallbackParams CallerParams, AutoRepairOptions* Options, int* CancelPointer);
        public unsafe static int AutoRepairMesh(PackedMesh MeshIn, ReadMeshCallbackFunc ReturnMeshCallback, CallbackParams CallerParams, AutoRepairOptions* Options, int* CancelPointer)
        {
            AutoRepairOptions UseOptions = (Options == null) ? new AutoRepairOptions() : *Options;
            // todo something w/ cancel...

            if (MeshIn.TotalBytes > System.Int32.MaxValue / 2)
                return (int)EMeshOpReturnCodes.InputMeshTooLarge;

            // unpack the mesh
            triangle_mesh input_mesh = new triangle_mesh();

            // todo can we change it to map from span?
            Span<byte> input_buffer_span = new Span<byte>((byte*)MeshIn.Buffer, (int)MeshIn.TotalBytes);
            byte[] input_buffer = input_buffer_span.ToArray();
            triangle_mesh_util.MapFromBytes(input_buffer, ref input_mesh);

            if (UseOptions.bValidateInputMesh != 0) {
                int errcode = triangle_mesh_util.ValidateMesh(ref input_mesh, true);
                if (errcode != 0)
                    return (int)EMeshOpReturnCodes.InvalidInputMesh;
            }

            GSDebug.PrintDebugString($"[AutoRepairMesh] input mesh has {input_mesh.num_triangles} triangles and {input_mesh.num_vertices} vertices");

            DMesh3 ProcessMesh = DMesh3Conversion.triangle_mesh_To_DMesh3(ref input_mesh);
            MeshAutoRepair autoRepair = new MeshAutoRepair(ProcessMesh);
            autoRepair.RepairTolerance = MathUtil.Clamp(UseOptions.RepairTolerance, MathUtil.Epsilon, 10000.0);
            autoRepair.MinEdgeLengthTol = MathUtil.Clamp(UseOptions.MinEdgeLengthTol, 0, 10000.0);
            autoRepair.ErosionIterations = MathUtil.Clamp(UseOptions.ErosionIterations, 0, 1000);
            autoRepair.RemoveMode = (MeshAutoRepair.RemoveModes)MathUtil.Clamp(UseOptions.RemoveMode, 0, 2);
            autoRepair.Apply();
            byte[] output_buffer = DMesh3Conversion.DMesh3_To_GeometryBufferBytes(ProcessMesh, new DMesh3ConversionOptions());

            //ulong num_output_bytes = triangle_mesh_serialization.GetNumBytes(ref input_mesh);
            //byte[] output_buffer = new byte[num_output_bytes];
            //triangle_mesh_serialization.StoreToBuffer(ref input_mesh, output_buffer);

            fixed (byte* pOutputBuffer = output_buffer)
            {
                PackedMesh returnMesh = new PackedMesh();
                returnMesh.Buffer = (IntPtr)pOutputBuffer;
                returnMesh.TotalBytes = output_buffer.Length;

                ReturnMeshCallback(returnMesh, CallerParams);
            }

            return (int)EMeshOpReturnCodes.Ok;
        }




    }
}
