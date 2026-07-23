using System.Runtime.InteropServices;

namespace CanDoIt.Engine.Interop
{
    /// <summary>
    /// Mirrors <c>cdi_engine_config</c> in candoit_abi.h. EXACTLY 16 bytes.
    /// </summary>
    /// <remarks>
    /// <para>
    /// LayoutKind.Sequential with fixed-width fields and NO Pack override: the native side
    /// uses natural alignment (never #pragma pack), because packed structs cause misaligned
    /// access - a perf penalty on x64 and a FAULT on some ARM configurations.
    /// </para>
    /// <para>
    /// The <see cref="Size"/> field must always be first, and must be set to
    /// sizeof(EngineConfig). That prefix is what lets the native struct grow for ten years:
    /// an OLD caller passes a SMALLER size, and the engine simply does not read the fields
    /// it does not have.
    /// </para>
    /// <para>
    /// The reserved fields are EXPLICIT, not compiler-inserted padding. What is invisible
    /// cannot be reasoned about and - critically - cannot be ZEROED. Uninitialised padding
    /// is the nastiest determinism bug in native interop: a hashed struct differs run to
    /// run and presents as an unreproducible flake.
    /// </para>
    /// </remarks>
    [StructLayout(LayoutKind.Sequential)]
    internal struct EngineConfig
    {
        public uint Size;        // MUST be sizeof(EngineConfig). Always first.
        public uint AbiVersion;  // MUST be AbiVersion.Current. The handshake.
        public uint Reserved0;
        public uint Reserved1;
    }
}
