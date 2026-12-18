@echo off
rem NetSupport Control Dark Mode - one-click installer
rem The installer downloads the service component from GitHub into a hidden folder.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\install.ps1" %*
