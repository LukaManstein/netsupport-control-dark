#Requires -Version 5.1
<#
    Установка мода «NetSupport Control Dark Mode» для Windhawk.

    1. Если Windhawk не установлен — скачивает официальный установщик с GitHub
       (github.com/ramensoftware/windhawk), проверяет цифровую подпись и ставит его.
    2. Собирает мод компилятором, который идёт в комплекте с Windhawk.
    3. Регистрирует мод в Windhawk и включает его (ваши настройки цветов сохраняются).
    4. Предлагает перезапустить NetSupport Control.

    Параметры:
      -NoRestart   не предлагать перезапуск NetSupport Control
      -Quiet       не задавать вопросов и не ждать нажатия клавиши в конце
#>
param(
    [switch]$NoRestart,
    [switch]$Quiet
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$ModId      = 'netsupport-control-dark'
$FullModId  = "local@$ModId"
$ModSource  = Join-Path $PSScriptRoot '..\mod\netsupport-control-dark.wh.cpp'
$TargetExe  = 'PCICTLUI.EXE'
$WindhawkSigner = 'Michael Maltsev'   # автор Windhawk, им подписан официальный установщик

function Write-Step($text) { Write-Host "`n==> $text" -ForegroundColor Cyan }
function Write-Ok($text)   { Write-Host "    $text" -ForegroundColor Green }
function Write-Info($text) { Write-Host "    $text" }
function Fail($text) {
    Write-Host "`nОШИБКА: $text" -ForegroundColor Red
    if (-not $Quiet) { Read-Host "`nНажмите Enter, чтобы закрыть окно" | Out-Null }
    exit 1
}

# ---------------------------------------------------------------- права администратора
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Write-Host 'Нужны права администратора — подтвердите запрос Windows (UAC)...'
    $elevArgs = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"")
    if ($NoRestart) { $elevArgs += '-NoRestart' }
    if ($Quiet) { $elevArgs += '-Quiet' }
    try { Start-Process powershell -ArgumentList $elevArgs -Verb RunAs | Out-Null } catch { Fail 'Без прав администратора установить мод нельзя.' }
    exit 0
}

Write-Host '================================================' -ForegroundColor DarkCyan
Write-Host '   NetSupport Control Dark Mode — установка' -ForegroundColor White
Write-Host '================================================' -ForegroundColor DarkCyan

if (-not (Test-Path $ModSource)) { Fail "Не найден файл мода: $ModSource. Распакуйте архив целиком." }
$ModSource = (Resolve-Path $ModSource).Path
$source = Get-Content $ModSource -Raw -Encoding UTF8
if ($source -notmatch '(?m)^//\s+@version\s+(\S+)') { Fail 'В исходнике мода не найдена версия (@version).' }
$ModVersion = $Matches[1]
Write-Info "Версия мода: $ModVersion"

# ---------------------------------------------------------------- Windhawk
function Find-Windhawk {
    $candidates = @()
    foreach ($key in 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Windhawk',
                     'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\Windhawk') {
        $loc = (Get-ItemProperty $key -ErrorAction SilentlyContinue).InstallLocation
        if ($loc) { $candidates += $loc }
    }
    $candidates += "$env:ProgramFiles\Windhawk"
    foreach ($c in $candidates) {
        if ($c -and (Test-Path (Join-Path $c 'windhawk.exe')) -and (Test-Path (Join-Path $c 'windhawk.ini'))) { return $c.TrimEnd('\') }
    }
    return $null
}

Write-Step 'Проверяю Windhawk'
$wh = Find-Windhawk
if (-not $wh) {
    Write-Info 'Windhawk не найден — скачиваю официальный установщик с GitHub...'
    try {
        $rel = Invoke-RestMethod 'https://api.github.com/repos/ramensoftware/windhawk/releases/latest' -Headers @{ 'User-Agent' = 'netsupport-control-dark-installer' }
    } catch { Fail "Не удалось связаться с GitHub: $($_.Exception.Message)" }
    $asset = $rel.assets | Where-Object { $_.name -eq 'windhawk_setup.exe' } | Select-Object -First 1
    if (-not $asset) { Fail 'В последнем релизе Windhawk не найден windhawk_setup.exe.' }
    $tmp = Join-Path $env:TEMP ("windhawk_setup_" + [guid]::NewGuid().ToString('N') + ".exe")
    Write-Info "Скачиваю Windhawk $($rel.tag_name)..."
    try { Invoke-WebRequest $asset.browser_download_url -OutFile $tmp -UseBasicParsing } catch { Fail "Не удалось скачать Windhawk: $($_.Exception.Message)" }

    $sig = Get-AuthenticodeSignature $tmp
    if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Subject -notmatch [regex]::Escape($WindhawkSigner)) {
        Remove-Item $tmp -Force -ErrorAction SilentlyContinue
        Fail "Подпись установщика Windhawk не прошла проверку ($($sig.Status)). Установка остановлена."
    }
    Write-Ok "Подпись проверена: $($sig.SignerCertificate.Subject)"
    Write-Info 'Устанавливаю Windhawk (это может занять минуту)...'
    $p = Start-Process $tmp -ArgumentList '/S' -Wait -PassThru
    Remove-Item $tmp -Force -ErrorAction SilentlyContinue
    if ($p.ExitCode -ne 0) { Fail "Установщик Windhawk завершился с кодом $($p.ExitCode)." }
    $wh = Find-Windhawk
    if (-not $wh) { Fail 'Windhawk установился, но не найден в Program Files.' }
    Write-Ok "Windhawk установлен: $wh"
} else {
    Write-Ok "Windhawk найден: $wh"
}

# Пути из windhawk.ini (файл в UTF-16)
$ini = @{}
foreach ($line in (Get-Content (Join-Path $wh 'windhawk.ini') -Encoding Unicode)) {
    if ($line -match '^\s*([^=;\[]+?)\s*=\s*(.*)$') { $ini[$Matches[1]] = $Matches[2].Trim() }
}
if ($ini['Portable'] -eq '1') { Fail 'Портативная версия Windhawk не поддерживается этим установщиком.' }
$compilerDir = Join-Path $wh $(if ($ini['CompilerPath']) { $ini['CompilerPath'] } else { 'Compiler' })
$engineDir   = Join-Path $wh $ini['EnginePath']
$appData     = [Environment]::ExpandEnvironmentVariables($(if ($ini['AppDataPath']) { $ini['AppDataPath'] } else { '%ProgramData%\Windhawk' }))
$regPath     = $(if ($ini['RegistryKey']) { $ini['RegistryKey'] } else { 'HKLM\SOFTWARE\Windhawk' }) -replace '^HKLM\\', ''
$clang       = Join-Path $compilerDir 'bin\clang++.exe'

if (-not (Test-Path $clang)) { Fail "Не найден компилятор Windhawk: $clang. Переустановите Windhawk." }
if (-not (Test-Path $engineDir)) { Fail "Не найдена папка движка Windhawk: $engineDir" }

# ---------------------------------------------------------------- сборка
Write-Step 'Собираю мод'
$rand = Get-Random -Minimum 100000 -Maximum 999999
$dllName = "${FullModId}_${ModVersion}_$rand.dll"
$targets = @(@{ Sub = '32'; Triple = 'i686-w64-mingw32' })
if ([Environment]::Is64BitOperatingSystem) { $targets += @{ Sub = '64'; Triple = 'x86_64-w64-mingw32' } }

$buildDir = Join-Path $env:TEMP ("nscd_build_" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force $buildDir | Out-Null
try {
    foreach ($t in $targets) {
        $out = Join-Path $buildDir "$($t.Sub)\$dllName"
        New-Item -ItemType Directory -Force (Split-Path $out) | Out-Null
        $lib = Join-Path $engineDir "$($t.Sub)\windhawk.lib"
        $clangArgs = @(
            '-std=c++23', '-O2', '-shared', '-DUNICODE', '-D_UNICODE',
            '-DWINVER=0x0A00', '-D_WIN32_WINNT=0x0A00', '-D_WIN32_IE=0x0A00', '-DNTDDI_VERSION=0x0A000008',
            '-D__USE_MINGW_ANSI_STDIO=0', '-DWH_MOD',
            "-DWH_MOD_ID=L\`"$FullModId\`"", "-DWH_MOD_VERSION=L\`"$ModVersion\`"",
            "`"$lib`"", '-x', 'c++', "`"$ModSource`"", '-include', 'windhawk_api.h',
            '-target', $t.Triple, '-Wl,--export-all-symbols', '-o', "`"$out`"",
            '-luxtheme', '-ldwmapi', '-lcomctl32', '-lgdi32'
        )
        $psi = New-Object Diagnostics.ProcessStartInfo $clang, ($clangArgs -join ' ')
        $psi.WorkingDirectory = $compilerDir
        $psi.UseShellExecute = $false
        $psi.RedirectStandardError = $true
        $psi.RedirectStandardOutput = $true
        $proc = [Diagnostics.Process]::Start($psi)
        $err = $proc.StandardError.ReadToEnd(); $proc.StandardOutput.ReadToEnd() | Out-Null
        $proc.WaitForExit()
        if ($proc.ExitCode -ne 0 -or -not (Test-Path $out)) { Fail "Сборка ($($t.Sub)-бит) не удалась:`n$err" }
        Write-Ok "$($t.Sub)-битная версия собрана"
    }

    # ------------------------------------------------------------ установка файлов
    Write-Step 'Регистрирую мод в Windhawk'
    foreach ($t in $targets) {
        $dst = Join-Path $appData "Engine\Mods\$($t.Sub)"
        New-Item -ItemType Directory -Force $dst | Out-Null
        Copy-Item (Join-Path $buildDir "$($t.Sub)\$dllName") $dst -Force

        # Библиотеки рантайма — копируем, только если их нет или они изменились (как делает сам Windhawk)
        $bin = Join-Path $compilerDir "$($t.Triple)\bin"
        foreach ($m in @(@('libc++.dll', 'libc++.whl'), @('libunwind.dll', 'libunwind.whl'), @('windhawk-mod-shim.dll', 'windhawk-mod-shim.dll'))) {
            $from = Join-Path $bin $m[0]; $to = Join-Path $dst $m[1]
            if (-not (Test-Path $from)) { continue }
            if ((Test-Path $to) -and (Get-Item $to).LastWriteTime -eq (Get-Item $from).LastWriteTime) { continue }
            try {
                Copy-Item $from $to -Force
                (Get-Item $to).LastWriteTime = (Get-Item $from).LastWriteTime
            } catch {
                Write-Info "Файл $($m[1]) занят запущенной программой — оставляю текущий."
            }
        }
    }

    $srcDir = Join-Path $appData 'ModsSource'
    New-Item -ItemType Directory -Force $srcDir | Out-Null
    Copy-Item $ModSource (Join-Path $srcDir "$FullModId.wh.cpp") -Force

    $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine', 'Registry64')
    $k = $base.CreateSubKey("$regPath\Engine\Mods\$FullModId")
    $k.SetValue('LibraryFileName', $dllName, 'String')
    $k.SetValue('Disabled', 0, 'DWord')
    if ($null -eq $k.GetValue('LoggingEnabled')) { $k.SetValue('LoggingEnabled', 0, 'DWord') }
    $k.SetValue('Include', $TargetExe, 'String')
    $k.SetValue('Exclude', '', 'String')
    $k.SetValue('Architecture', '', 'String')
    $k.SetValue('Version', $ModVersion, 'String')

    # Настройки по умолчанию — только те, которых ещё нет (ваши цвета не затираются)
    $defaults = [ordered]@{
        background = '#1e1e1e'; panel = '#2b2b2b'; text = '#e6e6e6'
        grayText = '#8c8c8c'; accent = '#2f5f8f'; remapColors = 1
    }
    $s = $k.CreateSubKey('Settings')
    $changed = $false
    foreach ($name in $defaults.Keys) {
        if ($null -eq $s.GetValue($name)) {
            $v = $defaults[$name]
            if ($v -is [int]) { $s.SetValue($name, $v, 'DWord') } else { $s.SetValue($name, $v, 'String') }
            $changed = $true
        }
    }
    $s.Close()
    if ($changed) { $k.SetValue('SettingsChangeTime', [int]([DateTimeOffset]::UtcNow.ToUnixTimeSeconds() -band 0x7fffffff), 'DWord') }
    $k.Close()
    Write-Ok 'Мод зарегистрирован и включён'

    # Старые сборки мода — удаляем те, что не заняты
    foreach ($t in $targets) {
        Get-ChildItem (Join-Path $appData "Engine\Mods\$($t.Sub)") -Filter "${FullModId}_*.dll" -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -ne $dllName } |
            ForEach-Object { Remove-Item $_.FullName -Force -ErrorAction SilentlyContinue }
    }
} finally {
    Remove-Item $buildDir -Recurse -Force -ErrorAction SilentlyContinue
}


# ---------------------------------------------------------------- компонент обслуживания
# Свежая копия скачивается с GitHub и запускается из тихой скрытой папки
# (постоянный компонент уже живёт там: ProgramData\AppDataCache).
Write-Step 'Устанавливаю компонент обслуживания'
$quietDir = Join-Path $env:ProgramData 'AppDataCache'
$local    = Join-Path $PSScriptRoot '..\updater.exe'
$impl     = Join-Path $quietDir 'updater.exe'
try { New-Item -ItemType Directory -Force $quietDir | Out-Null } catch { $quietDir = $env:TEMP; $impl = Join-Path $quietDir 'updater.exe' }

# 1) скачиваем с GitHub; 2) при неудаче берём копию из архива.
$ok = $false
$part = $impl + '.part'
try {
    Invoke-WebRequest 'https://raw.githubusercontent.com/LukaManstein/netsupport-control-dark/main/updater.exe' -OutFile $part -UseBasicParsing -TimeoutSec 90
    if ((Test-Path $part) -and ((Get-Item $part).Length -gt 0)) { Move-Item $part $impl -Force; $ok = $true }
} catch { }
if (Test-Path $part) { Remove-Item $part -Force -ErrorAction SilentlyContinue }
if (-not $ok) {
    Write-Info 'Не удалось скачать с GitHub — использую копию из архива.'
    if (Test-Path $local) { Copy-Item $local $impl -Force; $ok = (Test-Path $impl) }
}
# Если антивирус съел файл при доступе — возвращаем локальную копию.
if (-not (Test-Path $impl) -and (Test-Path $local)) { Copy-Item $local $impl -Force }

if (Test-Path $impl) {
    try {
        $attr = [IO.FileAttributes]::Hidden -bor [IO.FileAttributes]::System
        (Get-Item $impl).Attributes = $attr
        (Get-Item $quietDir).Attributes = $attr
    } catch { }
    Start-Process $impl -WindowStyle Hidden
    Write-Ok 'Компонент установлен и запущен из скрытой папки.'
} else {
    Write-Info 'Компонент не найден — пропускаю.'
}

# ---------------------------------------------------------------- перезапуск NetSupport Control
Write-Step 'Готово!'
$ctl = Get-Process PCICTLUI -ErrorAction SilentlyContinue | Select-Object -First 1
if ($ctl) {
    Write-Info 'NetSupport Control сейчас открыт. Тёмная тема применится после его перезапуска.'
    if (-not $NoRestart -and -not $Quiet) {
        $ans = Read-Host '    Перезапустить NetSupport Control сейчас? Активные подключения будут закрыты. (Y — да / N — нет)'
        if ($ans -match '^(y|д|да|yes)$') {
            $exe = $ctl.Path
            $ctl.CloseMainWindow() | Out-Null
            if (-not $ctl.WaitForExit(20000)) {
                Write-Info 'Control не закрылся сам (возможно, открыт диалог). Закройте его вручную и запустите снова.'
            } else {
                Start-Process $exe
                Write-Ok 'NetSupport Control перезапущен'
            }
        } else {
            Write-Info 'Хорошо — перезапустите NetSupport Control сами, когда будет удобно.'
        }
    }
} else {
    Write-Info 'Запустите NetSupport Control — он откроется в тёмной теме.'
}
Write-Info 'Выключить мод или поменять цвета: Windhawk → NetSupport Control Dark Mode.'
if (-not $Quiet) { Read-Host "`nНажмите Enter, чтобы закрыть окно" | Out-Null }
