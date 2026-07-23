using System;
using System.Runtime.InteropServices;

namespace CanDoIt.Engine.Interop
{
    /// <summary>
    /// Owns the native <c>cdi_engine</c> handle.
    /// </summary>
    /// <remarks>
    /// <para>
    /// <b>SafeHandle, never a raw IntPtr. This is not a style preference.</b>
    /// </para>
    /// <para>
    /// A raw IntPtr leaks native memory the moment an exception unwinds past it - and in a
    /// WinForms app, it eventually will, from some event handler nobody was thinking about.
    /// SafeHandle has a critical finalizer and is honoured by the CLR during unwind, thread
    /// abort, and AppDomain shutdown. It is the difference between a native memory leak that
    /// takes a year to diagnose and one that cannot happen.
    /// </para>
    /// <para>
    /// It also closes the use-after-free window: the CLR guarantees the handle is not
    /// released while a P/Invoke using it is still on the stack.
    /// </para>
    /// </remarks>
    internal sealed class EngineSafeHandle : SafeHandle
    {
        /// <summary>
        /// ownsHandle: true - we allocated it natively, so we free it natively.
        /// Native allocates, native frees. The CRT boundary is never crossed, which is
        /// exactly why the engine can be built with a static CRT (/MT).
        /// </summary>
        public EngineSafeHandle() : base(IntPtr.Zero, ownsHandle: true)
        {
        }

        public override bool IsInvalid => handle == IntPtr.Zero;

        /// <summary>
        /// Called by the CLR exactly once, even on finalization or abrupt shutdown.
        /// </summary>
        protected override bool ReleaseHandle()
        {
            // cdi_engine_shutdown(NULL) is a documented no-op, so this needs no null check -
            // that guarantee exists in the ABI precisely so SafeHandle can release
            // unconditionally without special-casing.
            //
            // Must not throw: an exception escaping ReleaseHandle during finalization would
            // terminate the process.
            EngineStatus status = NativeMethods.cdi_engine_shutdown(handle);
            return status == EngineStatus.Ok;
        }

        /// <summary>
        /// Adopts a raw pointer returned by the native initialize call.
        /// </summary>
        internal void Adopt(IntPtr nativeHandle) => SetHandle(nativeHandle);
    }
}
