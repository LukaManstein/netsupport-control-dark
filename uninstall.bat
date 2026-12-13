@echo off
rem NetSupport Control Dark Mode - one-click uninstaller
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\uninstall.ps1" %*
