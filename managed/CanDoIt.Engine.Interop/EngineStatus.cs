namespace CanDoIt.Engine.Interop
{
    /// <summary>
    /// Mirrors <c>cdi_status</c> in candoit_abi.h. Underlying type is int (4 bytes) -
    /// pinned by a static_assert on the native side.
    /// </summary>
    /// <remarks>
    /// NOTE THE DISTINCTION - it matters more than it looks:
    /// <para>
    ///   <b>EngineStatus</b> = "THE CALL failed."          (bad handle, OOM, unsupported)
    /// </para>
    /// <para>
    ///   <b>Diagnostic</b>   = "THE USER'S CODE has a problem."  (parse error, MISRA violation)
    /// </para>
    /// A MISRA violation is NOT an ABI failure - the call SUCCEEDED, it successfully found
    /// problems. Findings will arrive as Diagnostic DATA inside a result buffer (ADR-008),
    /// never as a status code. Conflating these is how tools end up unable to report 500
    /// findings because they modelled findings as errors.
    /// </remarks>
    public enum EngineStatus
    {
        Ok                 = 0,
        InternalError      = 1,
        InvalidArgument    = 2,
        InvalidHandle      = 3,
        OutOfMemory        = 4,
        AbiVersionMismatch = 5,
        Unsupported        = 6,
        NotInitialized     = 7,
    }
}
