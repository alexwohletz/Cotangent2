using System.Runtime.InteropServices;

namespace GSToolCore
{
    partial class InternalUtils
    {
        [LibraryImport(
            "kernel32.dll",
            EntryPoint = "OutputDebugStringW",
            StringMarshalling = StringMarshalling.Utf16)]
        internal static partial string OutputDebugString(string message);
    }


    public static class GSDebug
    {
        public static void PrintDebugString(string message)
        {
            InternalUtils.OutputDebugString(message);
        }
    }
}


