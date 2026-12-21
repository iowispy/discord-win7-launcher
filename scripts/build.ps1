<#
.SYNOPSIS
    Builds kxgdi.dll and DiscordWin7.exe targeting Windows 7 SP1 x64 (subsystem 6.01).

.DESCRIPTION
    Requires:
      - Windows 7 SDK / VC++ x64 toolchain (cl.exe, link.exe, rc.exe) in PATH or via -SdkBin / -VcBin
      - Patched KxBase.dll and KxDx.dll placed in .\build\ (built from VxKex-NEXT with patches/vxkex-next/vxkex-next-discord-win7.patch)
#>
param(
    [string]$BuildDir = (Join-Path $PSScriptRoot "..\build")
)

$ErrorActionPreference = "Stop"
$RepoRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
$BuildDir = (Resolve-Path $BuildDir).Path

# 1. Build kxgdi.dll
Write-Host "[1/3] Building kxgdi.dll..." -ForegroundColor Cyan
$kxgdiSrc = Join-Path $RepoRoot "src\kxgdi\kxgdi.c"
$kxgdiOut = Join-Path $BuildDir "kxgdi.dll"
& cl.exe /nologo /O2 /LD /MT /GS- $kxgdiSrc /Fo"$BuildDir\kxgdi.obj" /Fe"$kxgdiOut" /link /SUBSYSTEM:WINDOWS,6.01 /NODEFAULTLIB /ENTRY:DllMain kernel32.lib
if ($LASTEXITCODE -ne 0) { throw "Failed to build kxgdi.dll" }

# 2. Verify KxBase.dll & KxDx.dll are present in build/
foreach ($dll in @("KxBase.dll", "KxDx.dll")) {
    $p = Join-Path $BuildDir $dll
    if (-not (Test-Path $p)) {
        throw "Missing $p. Build VxKex-NEXT with patches\vxkex-next\vxkex-next-discord-win7.patch and copy $dll into build\."
    }
}

# 3. Compile resources & DiscordWin7.exe
Write-Host "[2/3] Compiling resource.rc..." -ForegroundColor Cyan
$launcherDir = Join-Path $RepoRoot "src\launcher"
$resOut = Join-Path $BuildDir "resource.res"
& rc.exe /nologo /fo "$resOut" (Join-Path $launcherDir "resource.rc")
if ($LASTEXITCODE -ne 0) { throw "Failed to compile resource.rc" }

Write-Host "[3/3] Compiling DiscordWin7.exe..." -ForegroundColor Cyan
$exeOut = Join-Path $BuildDir "DiscordWin7.exe"
& cl.exe /nologo /O2 /MT /W3 /DUNICODE /D_UNICODE `
    (Join-Path $launcherDir "main.c") $resOut `
    /Fo"$BuildDir\main.obj" /Fe"$exeOut" `
    /link /SUBSYSTEM:WINDOWS,6.01 user32.lib gdi32.lib shell32.lib ole32.lib advapi32.lib comctl32.lib uuid.lib
if ($LASTEXITCODE -ne 0) { throw "Failed to build DiscordWin7.exe" }

Write-Host "Build succeeded: $exeOut" -ForegroundColor Green
