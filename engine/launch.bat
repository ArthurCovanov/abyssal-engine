@echo off
REM PC demo lives under platform/glfw (engine no longer builds bin/main).
set "ROOT=%~dp0"
set "PATH=%PATH%;%ROOT%..\platform\glfw\lib\dll;%ROOT%lib\dll"
"%ROOT%..\platform\glfw\bin\main.exe" %*
