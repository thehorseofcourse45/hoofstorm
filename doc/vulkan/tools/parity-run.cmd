@echo off
rem Runs one measured session and records where the pacing log lands. Usage:
rem   parity-run.cmd <label>   (label is e.g. "vulkan" or "opengl"; used in the output filename)
rem
rem The script starts the viewer and waits for YOU to log in, go to the fixed camera spot and
rem stay focused for at least 5 minutes. It never logs in. See doc/vulkan/parity-run.md for the
rem full procedure and what to read in the log.
rem
rem Environment:
rem   FS_RENDER_BACKEND      "vulkan" (default) or "opengl" to compare backends.
rem   FS_VK_RENDER_THREAD    1/0 (default 1)
rem   FS_VK_FRAMES_IN_FLIGHT 1/2 (default 1)
rem   FS_VK_PASS_TIMING      1 for the per-pass and per-shader GPU lines (default 0).
rem
rem The viewer must already be closed and Hoofstorm.exe must be the build you want to measure,
rem in build-vc170-64\newview\Release. Closing the viewer normally saves the driver cache.
if "%1"=="" set "LABEL=run" else set "LABEL=%1"
set "OUTDIR=C:\phoenix-firestorm\doc\vulkan\parity"
if not exist "%OUTDIR%" mkdir "%OUTDIR%"
for /f "tokens=1-7 delims=/:. " %%a in ('echo %date% %time%') do set "STAMP=%%a_%%b_%%c_%%d_%%e_%%f_%%g"
set "STAMP=%STAMP: =%"
echo Starting Hoofstorm.exe (label=%LABEL%, stamp=%STAMP%).
start "" Hoofstorm.exe
timeout /t 5 /nobreak >nul
echo.
echo The viewer is running. Log in, go to the fixed camera spot in the busy region and stay
echo focused for at least 5 minutes. Do NOT switch focus to another window.
echo When you are done, close the viewer normally (this saves the driver cache).
echo.
echo Then: copy the last "VulkanPacing" 300-frame block from
echo   %APPDATA%\Firestorm_x64\logs\Firestorm.log
echo into  %OUTDIR%\%STAMP%_%LABEL%.log
echo and write the FPS shown in the status bar into  %OUTDIR%\%STAMP%_%LABEL%.txt
echo (one line per run: backend, FPS, region, camera spot, notes).
exit /b 0