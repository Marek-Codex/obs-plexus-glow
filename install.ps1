<#
.SYNOPSIS
    Installs obs-plexus-glow into C:\ProgramData\obs-studio\plugins\obs-plexus-glow (OBS 33+ flattened layout).
#>
[CmdletBinding()]
param(
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$Root = $PSScriptRoot
$PluginName = "obs-plexus-glow"
$Dll = Join-Path $Root ".build\msvc\$PluginName.dll"
$LocaleSrc = Join-Path $Root "data\locale\en-US.ini"
$ShadersSrc = Join-Path $Root "data\shaders"
$TargetDir = "C:\ProgramData\obs-studio\plugins\$PluginName"

$obsProc = Get-Process obs64 -ErrorAction SilentlyContinue
if ($obsProc) {
    Write-Error "OBS Studio (obs64.exe) is currently running. Please close OBS Studio first and re-run install.ps1."
    exit 1
}

if (-not $SkipBuild -or -not (Test-Path $Dll)) {
    & (Join-Path $Root "scripts\build.ps1")
    if ($LASTEXITCODE -ne 0) { throw "Build failed" }
}

$SrcShaders = Get-ChildItem -Path $ShadersSrc -Filter "*.effect" -File
if ($SrcShaders.Count -ne 5) {
    throw "Expected 5 .effect shaders in $ShadersSrc, found $($SrcShaders.Count)."
}

New-Item -ItemType Directory -Force -Path $TargetDir, (Join-Path $TargetDir "data\locale"), (Join-Path $TargetDir "data\shaders") | Out-Null
Copy-Item -Path $Dll -Destination (Join-Path $TargetDir "$PluginName.dll") -Force
Copy-Item -Path $LocaleSrc -Destination (Join-Path $TargetDir "data\locale\en-US.ini") -Force
Copy-Item -Path (Join-Path $ShadersSrc "*.effect") -Destination (Join-Path $TargetDir "data\shaders") -Force

$ExpectedHash = (Get-FileHash -Path $Dll -Algorithm SHA256).Hash
if ((Get-FileHash -Path (Join-Path $TargetDir "$PluginName.dll") -Algorithm SHA256).Hash -ne $ExpectedHash) {
    throw "SHA-256 verification failed!"
}

Write-Host "[install] Installed OBS Plexus Glow to $TargetDir"
