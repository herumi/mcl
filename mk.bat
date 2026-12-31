@echo off
call "%~dp0setvar.bat"
rem compile with clang-cl unless USE_CLANG is 0 or 1 (mklib leaves it); if clang-cl is not found, a warning is shown and cl is used
rem MCL_FP_BIT=256 and MCL_USE_GRUMPKIN=1 (mklib -256 -grumpkin leaves them) compile with the same flags and link lib\mcl256.lib (bin\mcl256.lib)
set MK_USE_CLANG=%USE_CLANG%
if not defined MK_USE_CLANG set MK_USE_CLANG=2
if not "%MK_USE_CLANG%"=="2" goto :end_check_clang
where clang-cl >nul 2>&1
if errorlevel 1 (
  echo WARNING: clang-cl is not found. Compile with cl.
  set MK_USE_CLANG=0
)
:end_check_clang
if "%MK_USE_CLANG%"=="2" (
  set CXX=clang-cl
  set LOCAL_CFLAGS=%CLANG_CFLAGS%
  set LOCAL_LDFLAGS=%LDFLAGS% %CLANG_RT_LIB%
) else (
  set CXX=cl
  set LOCAL_CFLAGS=%CFLAGS%
  rem CLANG_RT_LIB (empty if clang is not found) is for the library built with clang-cl
  set LOCAL_LDFLAGS=%LDFLAGS% %CLANG_RT_LIB%
)
if "%1"=="-s" (
  echo use static lib lib\mcl%MCL_SUF%.lib
  set LOCAL_CFLAGS=%LOCAL_CFLAGS% /DMCL_DONT_EXPORT lib/mcl%MCL_SUF%.lib
) else if "%1"=="-d" (
  echo use dynamic lib bin\mcl%MCL_SUF%.lib
  set LOCAL_CFLAGS=%LOCAL_CFLAGS% bin/mcl%MCL_SUF%.lib /DMCL_DLL
) else (
  echo "mk (-s|-d) <source file>"
  goto exit
)
set SRC=%2
set EXE=%SRC:.cpp=.exe%
set EXE=%EXE:.c=.exe%
set EXE=%EXE:test\=bin\%
set EXE=%EXE:sample\=bin\%
rem the same stack size as Linux (8 MB): the default 1 MB is too small for src\msm_avx.cpp /DMCL_MSM_TEST (msm_test, msm_ifma_test)
set LOCAL_LDFLAGS=%LOCAL_LDFLAGS% /STACK:8388608
echo %CXX% %LOCAL_CFLAGS% %2 %3 /Fe:%EXE% /link %LOCAL_LDFLAGS%
         %CXX% %LOCAL_CFLAGS% %2 %3 /Fe:%EXE% /link %LOCAL_LDFLAGS%

:exit
