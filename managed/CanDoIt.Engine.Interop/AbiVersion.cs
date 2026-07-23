namespace CanDoIt.Engine.Interop
{
    /// <summary>
    /// The ABI version handshake. Mirrors CDI_ABI_VERSION_* in candoit_abi.h.
    /// </summary>
    public readonly struct AbiVersion
    {
        /// <summary>The version this managed assembly was built against.</summary>
        public const int ExpectedMajor = 1;
        public const int ExpectedMinor = 14;  // + execution: run_tests / record_golden / load_golden

        public int Major { get; }
        public int Minor { get; }

        internal AbiVersion(uint packed)
        {
            Major = (int)(packed >> 16);
            Minor = (int)(packed & 0xFFFF);
        }

        internal static uint Pack(int major, int minor) =>
            ((uint)major << 16) | (uint)minor;

        /// <summary>The version this assembly requires, packed for the native handshake.</summary>
        internal static uint Current => Pack(ExpectedMajor, ExpectedMinor);

        /// <summary>
        /// THE compatibility rule, and the only one that matters:
        /// <para>
        ///     a consumer built against major.minor may load an engine reporting M.m
        ///     IFF   M == major   AND   m &gt;= minor
        /// </para>
        /// Same major + newer minor is safe - the engine has only ADDED things we do not
        /// know about. A different major is refused outright: a DLL built against a
        /// different contract will misinterpret every struct it hands us.
        /// </summary>
        public bool IsCompatible =>
            Major == ExpectedMajor && Minor >= ExpectedMinor;

        public override string ToString() => Major + "." + Minor;
    }
}
