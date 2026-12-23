@echo off
rem Builds and runs indra\llmath\tests\llvolumemgr_release_test.cpp. Argument: an existing output folder.
rem Needs the libraries of a finished viewer build.
if "%~1"=="" (echo Give an output folder & exit /b 2)
setlocal
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -version [17.0^,18.0^) -property installationPath`) do set VS=%%i
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set R=C:\phoenix-firestorm
set B=%R%\build-vc170-64
set P=%B%\packages
set L=%P%\lib\release
cd /d "%~1" || exit /b 1
cl /nologo /EHsc /std:c++20 /MD /O2 /DWIN32 /D_WINDOWS /DNDEBUG /DLL_RELEASE=1 /DLL_RELEASE_FOR_DOWNLOAD=1 /DLL_WINDOWS=1 /DUNICODE /D_UNICODE /DWINVER=0x0601 /D_WIN32_WINNT=0x0601 /DADDRESS_SIZE=64 /DBOOST_BIND_GLOBAL_PLACEHOLDERS /DGLM_FORCE_DEFAULT_ALIGNED_GENTYPES=1 /DGLM_ENABLE_EXPERIMENTAL=1 /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /DAPR_DECLARE_STATIC=1 /DAPU_DECLARE_STATIC=1 /DAPI_DECLARE_STATIC=1 /DXML_STATIC=1 ^
 /I%R%\indra\llcommon /I%R%\indra\llmath /I%R%\indra\llmeshoptimizer /I%P%\include /I%P%\include\apr-1 /I%P%\include\zlib-ng /I%P%\include\meshoptimizer ^
 %R%\indra\llmath\tests\llvolumemgr_release_test.cpp /Fe:llvolumemgr_release_test.exe /link /LTCG /LIBPATH:%L% ^
 %B%\llmath\Release\llmath.lib %B%\llmeshoptimizer\Release\llmeshoptimizer.lib %B%\llcommon\Release\llcommon.lib ^
 meshoptimizer.lib apr-1.lib aprutil-1.lib libexpat.lib zlib.lib libboost_fiber.lib libboost_context.lib libboost_filesystem.lib libboost_program_options.lib libboost_thread.lib libboost_url.lib libboost_process.lib ^
 ntdll.lib netapi32.lib advapi32.lib shell32.lib ws2_32.lib mswsock.lib psapi.lib winmm.lib user32.lib ole32.lib oleaut32.lib dbghelp.lib rpcrt4.lib wer.lib bcrypt.lib legacy_stdio_definitions.lib || exit /b 1
.\llvolumemgr_release_test.exe
