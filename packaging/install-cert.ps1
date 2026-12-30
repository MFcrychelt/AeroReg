# Ставит сертификат AeroReg в LocalMachine\TrustedPeople. Приложение не устанавливает.
$ErrorActionPreference = 'Stop'
$Thumbprint = '572ED2AB24FEF0E796F8895DF0710D6B87F87CDD'
$TrustedPeople = 'Cert:\LocalMachine\TrustedPeople'
$CertPath = Join-Path $PSScriptRoot 'AeroRegDev.cer'

$cert = New-Object System.Security.Cryptography.X509Certificates.X509Certificate2((Resolve-Path $CertPath).Path)
if ($cert.Thumbprint -ne $Thumbprint) { throw "Это не сертификат AeroReg: $($cert.Thumbprint)" }

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Start-Process powershell -Verb RunAs -Wait -ArgumentList @(
        '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`""
    )
    return
}

if (Get-ChildItem $TrustedPeople -ErrorAction SilentlyContinue | Where-Object Thumbprint -eq $Thumbprint) {
    Write-Host 'Сертификат уже установлен' -ForegroundColor Green
    return
}

Import-Certificate -FilePath $CertPath -CertStoreLocation $TrustedPeople | Out-Null
Write-Host 'Сертификат установлен в LocalMachine\TrustedPeople' -ForegroundColor Green
