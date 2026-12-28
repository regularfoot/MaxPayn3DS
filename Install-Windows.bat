@echo off
setlocal
cd /d "%~dp0"
chcp 65001 >nul
if not exist "scripts\install_game.py" (
  echo Extract the entire project ZIP before running this file.
  pause
  exit /b 1
)
echo MaxPayn3DS - prepare your own copy of the game
echo First run downloads tools. No administrator password is needed.
if not exist ".installer\tools" mkdir ".installer\tools"
if not exist ".installer\tools\uv.exe" (
  powershell.exe -NoLogo -NoProfile -Command "$ErrorActionPreference='Stop'; $p='.installer/tools/uv.zip'; Invoke-WebRequest -UseBasicParsing 'https://github.com/astral-sh/uv/releases/download/0.13.10/uv-x86_64-pc-windows-msvc.zip' -OutFile $p; if ((Get-FileHash $p -Algorithm SHA256).Hash -ne '297b3881fe1adfb922becc2c1613202abb41dc83ea5ff43d472aa087ca1f8683') { throw 'Download checksum mismatch' }; Expand-Archive -LiteralPath $p -DestinationPath '.installer/tools' -Force"
  if errorlevel 1 goto failed
)
set "UV_CACHE_DIR=%CD%\.installer\uv-cache"
set "UV_PYTHON_INSTALL_DIR=%CD%\.installer\python-runtimes"
set "PYTHONUTF8=1"
if not exist ".installer\python\Scripts\python.exe" ".installer\tools\uv.exe" venv --python 3.13 ".installer\python"
if errorlevel 1 goto failed
".installer\tools\uv.exe" pip install --python ".installer\python\Scripts\python.exe" -r "installer\requirements.txt"
if errorlevel 1 goto failed
".installer\python\Scripts\python.exe" "scripts\install_game.py" --root "%CD%" %*
if errorlevel 1 goto failed
echo.
pause
exit /b 0
:failed
echo.
echo Installation stopped. Your game was not changed.
echo Check the error above and .installer\install.log if it exists.
pause
exit /b 1
