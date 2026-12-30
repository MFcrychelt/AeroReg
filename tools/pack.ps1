# Builds the MSIX package and signs it with the dev certificate.
# Usage: powershell -ExecutionPolicy Bypass -File tools\pack.ps1
param(
    [string]$Configuration = "Release",
    [string]$Platform      = "x64",
    [string]$PfxPath       = "$PSScriptRoot\AeroRegDev.pfx",
    [string]$PfxPassword   = "AeroRegDev!"
)
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -find "MSBuild\**\Bin\MSBuild.exe" | Select-Object -First 1
if (-not $msbuild) { throw "MSBuild not found" }
& $msbuild "$root\AeroReg.slnx" /p:Configuration=$Configuration /p:Platform=$Platform /m /nologo /v:m
if ($LASTEXITCODE) { throw "msbuild failed: $LASTEXITCODE" }

$msix = Get-ChildItem "$root\AppPackages\AeroReg\*_${Platform}_Test\*.msix" |
        Sort-Object LastWriteTime | Select-Object -Last 1
$signtool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\signtool.exe" |
            Sort-Object FullName -Descending | Select-Object -First 1
& $signtool.FullName sign /fd SHA256 /f $PfxPath /p $PfxPassword /a $msix.FullName
if ($LASTEXITCODE) { throw "signtool failed: $LASTEXITCODE" }
Write-Host "signed: $($msix.FullName)"
