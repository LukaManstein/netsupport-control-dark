#Requires -Version 5.1
<#
    Удаление мода «NetSupport Control Dark Mode» из Windhawk.
    Сам Windhawk не удаляется (его можно удалить через «Приложения и возможности»).

    Параметры:
      -DryRun   только показать, что будет удалено, ничего не меняя
      -Quiet    не задавать вопросов и не ждать нажатия клавиши в конце
#>
param(
    [switch]$DryRun,
    [switch]$Quiet
)

$ErrorActionPreference = 'Stop'
$FullModId = 'local@netsupport-control-dark'

function Write-Ok($text)   { Write-Host "    $text" -ForegroundColor Green }
function Write-Info($text) { Write-Host "    $text" }

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin -and -not $DryRun) {
    Write-Host 'Нужны права администратора — подтвердите запрос Windows (UAC)...'
    $elevArgs = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"")
    if ($Quiet) { $elevArgs += '-Quiet' }
    Start-Process powershell -ArgumentList $elevArgs -Verb RunAs | Out-Null
    exit 0
}

Write-Host '================================================' -ForegroundColor DarkCyan
Write-Host '   NetSupport Control Dark Mode — удаление' -ForegroundColor White
Write-Host '================================================' -ForegroundColor DarkCyan
if ($DryRun) { Write-Host '(пробный запуск: ничего не удаляется)' -ForegroundColor Yellow }

# Пути Windhawk
$wh = "$env:ProgramFiles\Windhawk"
$appData = "$env:ProgramData\Windhawk"
$regPath = 'SOFTWARE\Windhawk'
$iniFile = Join-Path $wh 'windhawk.ini'
if (Test-Path $iniFile) {
    foreach ($line in (Get-Content $iniFile -Encoding Unicode)) {
        if ($line -match '^\s*AppDataPath\s*=\s*(.+)$') { $appData = [Environment]::ExpandEnvironmentVariables($Matches[1].Trim()) }
        if ($line -match '^\s*RegistryKey\s*=\s*(.+)$') { $regPath = $Matches[1].Trim() -replace '^HKLM\\', '' }
    }
}

# Реестр
$base = [Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine', 'Registry64')
foreach ($sub in @("$regPath\Engine\Mods\$FullModId", "$regPath\Engine\ModsWritable\$FullModId")) {
    if ($base.OpenSubKey($sub)) {
        Write-Info "Реестр: HKLM\$sub"
        if (-not $DryRun) { $base.DeleteSubKeyTree($sub) }
    }
}

# Файлы
$files = @()
$files += Get-ChildItem (Join-Path $appData 'Engine\Mods') -Recurse -Filter "${FullModId}_*.dll" -ErrorAction SilentlyContinue
$src = Join-Path $appData "ModsSource\$FullModId.wh.cpp"
if (Test-Path $src) { $files += Get-Item $src }
$busy = 0
foreach ($f in $files) {
    Write-Info "Файл: $($f.FullName)"
    if ($DryRun) { continue }
    try { Remove-Item $f.FullName -Force } catch { $busy++ }
}

if ($DryRun) {
    Write-Host "`nПробный запуск завершён." -ForegroundColor Yellow
} else {
    Write-Host "`n==> Мод удалён." -ForegroundColor Cyan
    if ($busy) { Write-Info "Файлов, занятых запущенной программой: $busy — Windhawk уберёт их после перезапуска NetSupport Control." }
    if (Get-Process PCICTLUI -ErrorAction SilentlyContinue) { Write-Info 'Перезапустите NetSupport Control, чтобы вернуть обычную тему.' }
}
if (-not $Quiet) { Read-Host "`nНажмите Enter, чтобы закрыть окно" | Out-Null }
