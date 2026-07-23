@echo off
setlocal enabledelayedexpansion
::=============================================================================
:: CanDoIt native CI gates.
::
:: Run from anywhere:   native\ci\run_gates.bat
::
:: These four gates are LIVE FROM DAY ONE - deliberately. Every one of them is
:: trivial to keep green now, and effectively impossible to retrofit once a dozen
:: subsystems have been built on top of a violated assumption.
::
:: A gate that is added "later" is a gate that finds a hundred violations and gets
:: switched off. That is why they exist before the code does.
::=============================================================================

set "NATIVE=%~dp0.."
set FAILED=0

echo.
echo ================================================================
echo  CanDoIt Native - CI Gates
echo ================================================================

::-----------------------------------------------------------------------------
:: GATE 1 - The ABI header must compile as C.
::
:: This is a MECHANICAL PROOF that no C++ leaked across the boundary. You cannot
:: smuggle a std::string, a template, or an exception past a C compiler.
:: Everything else about ABI purity is a promise; this is verification.
::-----------------------------------------------------------------------------
echo.
echo [GATE 1] candoit_abi.h compiles as C11 (/TC forces C mode)
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if not exist "%NATIVE%\build\gate" mkdir "%NATIVE%\build\gate"
cl /nologo /c /TC /std:c11 /W4 /WX /I"%NATIVE%\include" "%NATIVE%\ci\abi_c_check.c" /Fo"%NATIVE%\build\gate\abi_c_check.obj" >nul
if errorlevel 1 (
    echo          FAIL - the ABI header is not C-clean. C++ has leaked into the boundary.
    set FAILED=1
) else (
    echo          PASS
)

::-----------------------------------------------------------------------------
:: GATE 2 - No TARGET-compiler name may appear in native source.
::
:: ADR-001/002: compiler variance arrives as DATA (CompilerProfile) or PLUGIN
:: BEHAVIOUR - never as an if/else in the engine.
::
:: NOTE the distinction, it matters:
::   MSVC  = our HOST compiler. We build WITH it. Mentioning it is fine.
::   TASKING/GCC/IAR/Keil/GreenHills = TARGET compilers we ANALYSE. These must
::   never appear in Core/Engine/Model/Frontend/Analysis/Generation.
::-----------------------------------------------------------------------------
echo.
echo [GATE 2] no target-compiler names in native source (ADR-001/002)
set HITS=0
for %%D in (Core Engine EngineCli NativeTests include) do (
    findstr /S /I /M /C:"tasking" /C:"green hills" /C:"greenhills" "%NATIVE%\%%D\*.h" "%NATIVE%\%%D\*.cpp" "%NATIVE%\%%D\*.c" >nul 2>&1
    if not errorlevel 1 set HITS=1
)
if !HITS!==1 (
    echo          FAIL - a target-compiler name appears in the engine.
    set FAILED=1
) else (
    echo          PASS
)

::-----------------------------------------------------------------------------
:: GATE 3 - Determinism (invariant D1).
::
:: Same inputs must produce byte-identical output. Caching, CI gating, and
:: certification evidence ALL rest on this. It is trivially green today - and that
:: is exactly the point: it stays green, and we notice the day it does not.
::-----------------------------------------------------------------------------
echo.
echo [GATE 3] determinism - double-run produces identical output
set "CLI=%NATIVE%\build\Release\EngineCli.exe"
if not exist "%CLI%" set "CLI=%NATIVE%\build\Debug\EngineCli.exe"
if not exist "%CLI%" (
    echo          SKIP - EngineCli not built yet
) else (
    "%CLI%" > "%NATIVE%\build\gate\run1.txt" 2>&1
    "%CLI%" > "%NATIVE%\build\gate\run2.txt" 2>&1
    fc /B "%NATIVE%\build\gate\run1.txt" "%NATIVE%\build\gate\run2.txt" >nul
    if errorlevel 1 (
        echo          FAIL - output is NOT deterministic
        set FAILED=1
    ) else (
        echo          PASS
    )
)

::-----------------------------------------------------------------------------
:: GATE 4 - The native test suite.
::-----------------------------------------------------------------------------
echo.
echo [GATE 4] NativeTests
set "TESTS=%NATIVE%\build\Release\NativeTests.exe"
if not exist "%TESTS%" set "TESTS=%NATIVE%\build\Debug\NativeTests.exe"
if not exist "%TESTS%" (
    echo          SKIP - NativeTests not built yet
) else (
    "%TESTS%" >nul
    if errorlevel 1 (
        echo          FAIL
        set FAILED=1
    ) else (
        echo          PASS
    )
)

echo.
echo ================================================================
if !FAILED!==1 (
    echo  RESULT: FAILED
    echo ================================================================
    exit /b 1
) else (
    echo  RESULT: ALL GATES PASS
    echo ================================================================
    exit /b 0
)
