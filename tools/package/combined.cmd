@echo off
rem A launcher's package on Windows (docs/make-a-launcher.md, 13): from a vX.Y.Z tag, built in a clean worktree of its own
rem (package.cmd), into build-pkg\dist\windows\, named after family.json's first self_stems:
rem   <Stem><v>-windows-setup.exe, -windows.zip and -windows-portable.zip, and the first two as .update without Chromium's
rem   own files, for a launcher that has them
rem and their SHA256SUMS (tools\list\sums.py; again over every platform's files once collected).
rem In the launcher's own folder, with an unpacked CEF (launcher/src/window/CMakeLists.txt says which):
rem   extern\re-kit\tools\package\combined.cmd <ref> <CEF folder>     e.g. v1.6.1
rem The worktree is build-pkg\main (ours, replaced each run); deps\ is joined into it.
setlocal
if "%~2"=="" (echo Usage: combined.cmd ^<ref^> ^<CEF folder^> & exit /b 2)
set CEF=%~f2
for %%d in ("%~dp0..\..") do set KIT=%%~fd
python -I "%KIT%\tools\package\settings.py" sh >nul || exit /b 1
set ROOT=%CD%
set W=%ROOT%\build-pkg
set OUT=%W%\dist\windows
if not exist "%W%" mkdir "%W%"
set DIR=%W%\main
if exist "%DIR%" (
  if exist "%DIR%\deps" rmdir "%DIR%\deps"
  git worktree remove --force "%DIR%" || (echo %DIR% is not a worktree of ours: remove it yourself. & exit /b 1)
)
git worktree prune
git worktree add --detach "%DIR%" %1 >nul || exit /b 1
rem A checkout whose .git\config points the kit at a local clone (its developers) is allowed that clone.
git -C "%DIR%" -c protocol.file.allow=always submodule update --init --quiet || exit /b 1
if exist "%ROOT%\deps" mklink /J "%DIR%\deps" "%ROOT%\deps" >nul || exit /b 1
for /f "usebackq delims=" %%v in (`git -C "%DIR%" describe --tags --always --dirty`) do echo main: %%v
set THERE=%DIR%\extern\re-kit\tools
if not exist "%THERE%\package\package.cmd" (echo %1 is from before its kit had the package scripts: build it with its own. & exit /b 1)
rem The built-in games list is the live one, its pictures shipped: refused otherwise.
python -I "%THERE%\list\check_catalog.py" "%DIR%" || exit /b 1
if exist "%OUT%" rmdir /s /q "%OUT%"
mkdir "%OUT%" || exit /b 1

pushd "%DIR%" || exit /b 1
call "%THERE%\package\package.cmd" "%CEF%" || (popd & exit /b 1)
popd
set D=%DIR%\build-win\dist
for %%n in (-setup.exe .zip -portable.zip -setup.update .update) do copy /y "%D%\*-windows%%n" "%OUT%\" >nul || exit /b 1
for /d %%d in ("%D%\*-windows") do python -I "%KIT%\tools\package\next_offer.py" measured windows "%%d" "%W%\next-windows.json" "%D%\small-windows.json" "%OUT%" || exit /b 1
python -I "%KIT%\tools\list\sums.py" "%OUT%" || exit /b 1
dir /b "%OUT%"
