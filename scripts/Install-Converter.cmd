@echo off
setlocal
cd /d "%~dp0Converter" || exit /b 1
where py >nul 2>&1
if errorlevel 1 goto python
py -3.12 -m venv .venv || goto python
goto install
:python
python -c "import sys; assert sys.version_info[:2]==(3,12) and sys.maxsize>2**32" || goto failed
python -m venv .venv || goto failed
:install
".venv\Scripts\python.exe" -m pip install --only-binary=:all: --disable-pip-version-check -r requirements.txt || goto failed
".venv\Scripts\python.exe" -c "import PIL, pillow_heif, defusedxml, pypdfium2, imageio_ffmpeg; print(imageio_ffmpeg.get_ffmpeg_version())" || goto failed
echo Converter ready. Return to DSi Fliptune and press F4.
if /I not "%~1"=="--quiet" pause
exit /b 0
:failed
echo Install Python 3.12 x64, check your network and retry in a writable folder.
if /I not "%~1"=="--quiet" pause
exit /b 1
