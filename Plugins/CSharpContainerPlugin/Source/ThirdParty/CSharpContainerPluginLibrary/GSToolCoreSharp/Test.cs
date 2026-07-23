using System;
using System.Runtime.InteropServices;

namespace GSToolCore
{
    public static class GSTest
    {
        // must take intptr arg and arglength! or it won't be found!
        public static int TestFunction(IntPtr arg, int argLength)
        {
            GSDebug.PrintDebugString("called GSToolCore.TestFunction() XZY\r\n");
            return 0;
        }




        [UnmanagedCallersOnly]
        public unsafe static void FloatBufferTestF(void* floatArrayPtr, int NumElements)
        {
            Span<float> FloatValues = new Span<float>(floatArrayPtr, NumElements);
            float Val0 = FloatValues[0];
            GSDebug.PrintDebugString($"FloatBufferTest V3 - got {NumElements}, FloatValues[0] is {Val0}\r\n");
        }



        // allow C++ to pass C++ callback function to C#, and C# calls it

        //
        // could be used to (eg) extract copy of mesh by passing callback that takes (byte*,int len),
        // which C# then calls with mesh buffer. 
        // (however on C++ side it seems like the passed function will need to be static, passing
        //   a lambda as a function pointer is apparently not possible)
        //

        [UnmanagedFunctionPointer(CallingConvention.Cdecl, CharSet = CharSet.Auto, SetLastError = true)]
        public delegate void MyCallbackFunc(int val);

        public delegate void CallbackTestF_Delegate(MyCallbackFunc callback);
        public unsafe static void CallbackTestF(MyCallbackFunc callback)
        {
            GSDebug.PrintDebugString("In CallbackTestF, calling callback");
            callback(32);
        }

    }
}
