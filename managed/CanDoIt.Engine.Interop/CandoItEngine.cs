using System;
using System.Runtime.InteropServices;

namespace CanDoIt.Engine.Interop
{
    /// <summary>
    /// Thrown when the native engine reports a failure, or when the ABI handshake fails.
    /// </summary>
    public sealed class EngineException : Exception
    {
        public EngineStatus Status { get; }

        internal EngineException(EngineStatus status, string message)
            : base(message)
        {
            Status = status;
        }
    }

    /// <summary>
    /// The safe, public face of the native engine.
    /// </summary>
    /// <remarks>
    /// <para>
    /// This is the ONLY type the rest of CAN Do It ever touches. No pointer, no status code,
    /// and no marshalling detail escapes this assembly.
    /// </para>
    /// <para>
    /// M0/M1 scope: version handshake, create, destroy. No parsing, no analysis, no
    /// business logic - we are validating the boundary before building on it.
    /// </para>
    /// </remarks>
    public sealed partial class CandoItEngine : IDisposable
    {
        private readonly EngineSafeHandle _handle;

        private CandoItEngine(EngineSafeHandle handle)
        {
            _handle = handle;
        }

        /// <summary>
        /// The ABI version implemented by the loaded Engine.dll.
        /// </summary>
        /// <remarks>
        /// Safe to call before <see cref="Create"/>. This is the first thing any consumer
        /// does, and it is where a wrong/stale/32-bit DLL is caught - loudly, at a known
        /// point, rather than as a mysterious crash later.
        /// </remarks>
        public static AbiVersion GetAbiVersion()
        {
            return new AbiVersion(NativeMethods.cdi_get_abi_version());
        }

        /// <summary>
        /// Creates an engine instance, refusing to proceed on an incompatible ABI.
        /// </summary>
        /// <exception cref="EngineException"/>
        public static CandoItEngine Create()
        {
            // 1. Handshake FIRST, and fail loudly on a mismatch.
            //
            //    Never "try anyway". A DLL built against a different MAJOR contract will
            //    misinterpret every struct we hand it, and the resulting corruption will
            //    look like anything except a version problem.
            AbiVersion version = GetAbiVersion();
            if (!version.IsCompatible)
            {
                throw new EngineException(
                    EngineStatus.AbiVersionMismatch,
                    "Engine.dll reports ABI " + version + ", but this build requires " +
                    AbiVersion.ExpectedMajor + "." + AbiVersion.ExpectedMinor +
                    " (same major, minor >= expected). Rebuild the native engine.");
            }

            // 2. Build the config. Zero-initialised, size-prefixed - exactly as the ABI
            //    requires, and as the native side validates.
            EngineConfig config = new EngineConfig
            {
                Size       = (uint)Marshal.SizeOf(typeof(EngineConfig)),
                AbiVersion = Interop.AbiVersion.Current,
                Reserved0  = 0,
                Reserved1  = 0,
            };

            // 3. Initialize, then adopt the raw pointer into a SafeHandle IMMEDIATELY.
            //
            //    The window between "native returned a pointer" and "a SafeHandle owns it"
            //    is the only place a leak can occur, so we keep it as short as possible and
            //    do nothing that could throw inside it.
            IntPtr raw;
            EngineStatus status = NativeMethods.cdi_engine_initialize(ref config, out raw);

            if (status != EngineStatus.Ok)
            {
                throw new EngineException(status, "Engine initialization failed: " + Describe(status));
            }

            if (raw == IntPtr.Zero)
            {
                // The ABI guarantees this cannot happen (OK implies a non-null handle).
                // We check anyway: trusting a contract you can cheaply verify is how
                // native interop bugs become unexplainable.
                throw new EngineException(
                    EngineStatus.InternalError,
                    "Engine reported success but returned a null handle.");
            }

            EngineSafeHandle handle = new EngineSafeHandle();
            handle.Adopt(raw);

            return new CandoItEngine(handle);
        }

        /// <summary>
        /// Human-readable text for a status code, from the native side.
        /// </summary>
        public static string Describe(EngineStatus status)
        {
            IntPtr p = NativeMethods.cdi_status_message(status);

            // Marshal by hand. We must NOT let the CLR marshaller treat this as a string
            // return value: it would try to free the buffer with CoTaskMemFree - memory it
            // does not own - and corrupt the heap in a way that surfaces somewhere else
            // entirely. The native side owns this static storage; we only read it.
            return p == IntPtr.Zero ? "unknown" : Marshal.PtrToStringAnsi(p);
        }

        /// <summary>
        /// Releases the native engine. Idempotent.
        /// </summary>
        public void Dispose()
        {
            _handle.Dispose();  // -> ReleaseHandle -> cdi_engine_shutdown
        }
    }
}
