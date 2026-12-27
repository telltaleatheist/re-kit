@echo off
rem Builds a launcher's Windows package for players (docs/make-a-launcher.md, 13; it downloads each game, so no game is in
rem it), into build-win\dist\, every name from the family's settings (settings.py):
rem   <Stem><version>-windows\<name>\    the package's folder: the program, the DLLs it loads (SDL3, the Visual C++ runtime),
rem                                      Chromium in chromium-<version>, the art, README.txt, THIRD-PARTY.txt, licenses\
rem   <Stem><version>-windows.zip        that folder, <name> at its top, so it unpacks as one
rem   ...-windows-portable.zip           the same with portable.txt
rem   ...-windows-setup.exe              the installer (installer.iss, Inno Setup)
rem   ...-windows.update, ...-windows-setup.update    the zip and the Setup without Chromium's own files (small_update.py)
rem Its own build tree, build-win-pkg.
rem In the launcher's own folder, with an unpacked CEF (launcher/src/window/CMakeLists.txt says which):
rem   extern\re-kit\tools\package\package.cmd <CEF folder>
rem Its libraries are in deps\: SDL3's -VC.zip release, unpacked, and what tools\deps\build_deps_ttf.cmd and
rem build_deps_archive.cmd build there.
setlocal
if "%~1"=="" (echo Usage: package.cmd ^<CEF folder^> & exit /b 2)
set CEF=%~f1
for %%d in ("%~dp0..\..") do set KIT=%%~fd
set PACK=%KIT%\tools\package
python -I "%PACK%\settings.py" sh >nul || exit /b 1
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS (echo No Visual Studio with the C++ tools found. & exit /b 1)
set HERE=%CD%
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%HERE%"
set SDL3_DIR=
for /d %%d in (deps\SDL3-3*) do set SDL3_DIR=%CD%\%%d\cmake
if not defined SDL3_DIR (echo No deps\SDL3-3...: unpack SDL3's -VC.zip release there first. & exit /b 1)
rem FreeType for the launcher's RmlUi, linked in, and SDL3_ttf with it: the same version as on the Mac and Linux.
if not exist deps\ttf\cmake\SDL3_ttfConfig.cmake (echo No deps\ttf: run extern\re-kit\tools\deps\build_deps_ttf.cmd first. & exit /b 1)
if not exist deps\ttf\share\licenses\freetype-2.14.3\FTL.TXT (echo deps\ttf has no licenses: run extern\re-kit\tools\deps\build_deps_ttf.cmd again. & exit /b 1)
set SDL3_ttf_DIR=%CD%\deps\ttf\cmake
set Freetype_ROOT=%CD%\deps\ttf
if not exist deps\archive\lib\archive.lib (echo No deps\archive: run extern\re-kit\tools\deps\build_deps_archive.cmd first. & exit /b 1)
if not exist deps\archive\share\licenses\libarchive-3.7.9\COPYING (echo deps\archive has no licenses: run extern\re-kit\tools\deps\build_deps_archive.cmd again. & exit /b 1)
python -I "%KIT%\tools\window\chromium.py" cef windows "%CEF%" || exit /b 1

rem The build, from scratch each time so the version and the switches are this checkout's.
set B=build-win-pkg
if exist %B% rmdir /s /q %B%
cmake -S . -B %B% -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
  -DLAUNCHER_PACKAGE=ON "-DSDL3_DIR=%SDL3_DIR%" "-DSDL3_ttf_DIR=%SDL3_ttf_DIR%" ^
  "-DREKIT_LIBARCHIVE_INCLUDE=%CD:\=/%/deps/archive/include" "-DREKIT_LIBARCHIVE_LIB=%CD:\=/%/deps/archive/lib/archive.lib" ^
  -DREKIT_WINDOW=ON -DREKIT_WINDOW_TEST=OFF "-DCEF_ROOT=%CEF:\=/%" || exit /b 1
python -I "%PACK%\settings.py" cmd %B% %B%\names.cmd || exit /b 1
call %B%\names.cmd || exit /b 1
cmake --build %B% --target %P_TARGET% rekit_window_files || exit /b 1

set OUT=build-win\dist
set NAME=%P_STEM%-windows
set DIST=%OUT%\%NAME%\%P_NAME%
if exist "%OUT%\%NAME%" rmdir /s /q "%OUT%\%NAME%"
if exist "%OUT%\%NAME%.zip" del "%OUT%\%NAME%.zip"
if exist "%OUT%\%NAME%-portable.zip" del "%OUT%\%NAME%-portable.zip"
mkdir "%DIST%\licenses" || exit /b 1

rem The launcher and the DLLs its build copied beside it.
copy /y "%B%\%P_PROGRAM%.exe" "%DIST%\" >nul || exit /b 1
copy /y %B%\*.dll "%DIST%\" >nul || exit /b 1
rem The Visual C++ runtime, app-local (a player may not have the redistributable).
for /d %%d in ("%VCToolsRedistDir%x64\Microsoft.VC*.CRT") do (
  for %%f in (msvcp140.dll vcruntime140.dll vcruntime140_1.dll) do if exist "%%d\%%f" copy /y "%%d\%%f" "%DIST%\" >nul
)

rem The family's parts: its read-me, the art, the notices, the licenses.
python -I "%PACK%\parts.py" readme windows "%DIST%\README.txt" || exit /b 1
python -I "%PACK%\parts.py" art %B% "%DIST%" || exit /b 1
python -I "%PACK%\parts.py" notices windows %B% "%DIST%\THIRD-PARTY.txt" || exit /b 1
python -I "%PACK%\parts.py" licenses "%DIST%\licenses" || exit /b 1
if exist LICENSE copy /y LICENSE "%DIST%\LICENSE.txt" >nul

rem The window's program with Chromium's files (rekit_window_files), each checked against the sums the kit names: only
rem those go through the local-path check below.
xcopy /e /i /q /y "%P_WINDOW%" "%DIST%" >nul || exit /b 1
set CHROMIUM=
for /d %%d in ("%DIST%\chromium-*") do set CHROMIUM=%%d
if not defined CHROMIUM (echo No chromium folder in the package. & exit /b 1)
set KNOWN=%CD%\%OUT%\chromium-files.txt
python -I "%KIT%\tools\window\chromium.py" packed windows "%CHROMIUM%" "%CEF%" "%KNOWN%" || exit /b 1
rem What a launcher that has it needs to know it by (docs/launcher-window.md, A small update).
for %%d in ("%CHROMIUM%") do python -I "%KIT%\tools\window\small_update.py" list windows "%KNOWN%" %%~nxd "%CHROMIUM%\chromium-files.txt" || exit /b 1
mkdir "%DIST%\licenses\chromium" || exit /b 1
copy /y "%CEF%\LICENSE.txt" "%DIST%\licenses\chromium\" >nul || exit /b 1
copy /y "%CEF%\CREDITS.html" "%DIST%\licenses\chromium\" >nul || exit /b 1

rem libarchive, zlib and liblzma, linked into the program: their licenses from build_deps_archive.cmd's folder; FreeType's
rem from build_deps_ttf.cmd's. The launcher loads no SDL3_ttf (only the Linux launcher does).
for /d %%d in (deps\archive\share\licenses\* deps\ttf\share\licenses\freetype-*) do (
  mkdir "%DIST%\licenses\%%~nxd" 2>nul
  copy /y "%%d\*" "%DIST%\licenses\%%~nxd\" >nul || exit /b 1
)
rem The other libraries' release folders in deps\ (not a -VC.zip SDL3_ttf's: the package's is deps\ttf's).
for /d %%d in (deps\*) do echo %%~nxd| findstr /i /r /c:"^archive$" /c:"^ttf$" /c:"^SDL3_ttf-" >nul || (
  mkdir "%DIST%\licenses\%%~nxd" 2>nul
  for %%f in ("%%d\LICENSE*" "%%d\COPYING*" "%%d\README-SDL.txt") do copy /y "%%f" "%DIST%\licenses\%%~nxd\" >nul
)
for /d %%d in ("%DIST%\licenses\*") do dir /b /a-d "%%d" >nul 2>nul || echo Warning: no license file found for %%~nxd: copy it into licenses\%%~nxd by hand.

rem Every DLL the launcher loads is in the folder or part of Windows, and nothing is that shouldn't be.
powershell -NoProfile -ExecutionPolicy Bypass -File "%PACK%\check_dist.ps1" "%DIST%" -Known "%KNOWN%" -Program %P_PROGRAM% || exit /b 1
python -I "%PACK%\parts.py" nothing-else windows %B% "%DIST%" || exit /b 1
rem Every program in it carries the UTF-8 code page in its manifest: without it, a user or folder name outside the
rem system's code page is read wrong.
python -I "%PACK%\code_page.py" "%DIST%" || exit /b 1

tar -a -c -f "%OUT%\%NAME%.zip" -C "%OUT%\%NAME%" "%P_NAME%" || exit /b 1
rem The portable zip (rekit/portable.h): portable.txt keeps the launcher's files, and the games it installs, in its
rem folder. The mark goes again before the Setup is made from this folder.
copy /y "%PACK%\portable.txt" "%DIST%\portable.txt" >nul || exit /b 1
tar -a -c -f "%OUT%\%NAME%-portable.zip" -C "%OUT%\%NAME%" "%P_NAME%" || exit /b 1
del "%DIST%\portable.txt" || exit /b 1

rem The installer, with Inno Setup's compiler: iscc on the PATH, else its usual folders.
set ISCC=
for %%i in (iscc.exe) do if not "%%~$PATH:i"=="" set "ISCC=%%~$PATH:i"
for %%d in ("%LOCALAPPDATA%\Programs\Inno Setup 7" "%LOCALAPPDATA%\Programs\Inno Setup 6" "%ProgramFiles(x86)%\Inno Setup 7" "%ProgramFiles(x86)%\Inno Setup 6" "%ProgramFiles%\Inno Setup 7") do (
  if not defined ISCC if exist "%%~d\ISCC.exe" set "ISCC=%%~d\ISCC.exe"
)
if not defined ISCC (echo No Inno Setup ^(jrsoftware.org^): its ISCC.exe makes the installer. & exit /b 1)
python -I "%PACK%\installer.py" %B%\installer.iss %B% || exit /b 1
"%ISCC%" /Qp "/DAppVersion=%P_VERSION%" "/DDist=%CD%\%DIST%" "/O%CD%\%OUT%" %B%\installer.iss || exit /b 1
rem The small packages: the same without Chromium's own files, under names that no one opens by mistake.
set SMALL=%OUT%\%NAME%-small
if exist "%SMALL%" rmdir /s /q "%SMALL%"
mkdir "%SMALL%" || exit /b 1
python -I "%KIT%\tools\window\small_update.py" make windows "%DIST%" "%SMALL%\%P_NAME%" %OUT%\small-windows.json || exit /b 1
if exist "%OUT%\%NAME%*.update" del "%OUT%\%NAME%*.update"
tar -a -c -f "%OUT%\%NAME%-small.zip" -C "%SMALL%" "%P_NAME%" || exit /b 1
ren "%OUT%\%NAME%-small.zip" "%NAME%.update" || exit /b 1
"%ISCC%" /Qp "/DAppVersion=%P_VERSION%" "/DDist=%CD%\%SMALL%\%P_NAME%" /DSmall "/O%CD%\%OUT%" %B%\installer.iss || exit /b 1
ren "%OUT%\%NAME%-setup-small.exe" "%NAME%-setup.update" || exit /b 1
python -I "%KIT%\tools\window\small_update.py" check windows "%OUT%\%NAME%.update" "%OUT%\%NAME%.zip" %OUT%\small-windows.json || exit /b 1
echo Package:  %DIST%
echo Setup:    %OUT%\%NAME%-setup.exe
echo Zip:      %OUT%\%NAME%.zip
echo Portable: %OUT%\%NAME%-portable.zip
