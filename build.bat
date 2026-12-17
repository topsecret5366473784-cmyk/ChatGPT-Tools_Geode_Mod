@echo off
setlocal
if "%GEODE_SDK%"=="" (
  echo GEODE_SDK is not set. Point it to your Geode 6 SDK folder.
  exit /b 1
)
geode build
if errorlevel 1 exit /b %errorlevel%
echo Build finished. Check the build output for ChatGPT Tools .geode package.
