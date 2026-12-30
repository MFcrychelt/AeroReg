[CmdletBinding()]
param(
    [string]$CertPath,
    [string]$MsixPath
)

$ErrorActionPreference = 'Stop'
$Thumbprint = '572ED2AB24FEF0E796F8895DF0710D6B87F87CDD'
$TrustedPeople = 'Cert:\LocalMachine\TrustedPeople'

if (-not $CertPath) { $CertPath = Join-Path $PSScriptRoot 'AeroRegDev.cer' }
if (-not $MsixPath) {
    $MsixPath = (Get-ChildItem $PSScriptRoot -Filter *.msix |
                 Sort-Object LastWriteTime | Select-Object -Last 1).FullName
}

$cert = if (Test-Path $CertPath) {
    New-Object System.Security.Cryptography.X509Certificates.X509Certificate2((Resolve-Path $CertPath).Path)
} else {
    Get-ChildItem $TrustedPeople, 'Cert:\LocalMachine\Root', 'Cert:\LocalMachine\My',
                  'Cert:\CurrentUser\TrustedPeople', 'Cert:\CurrentUser\Root', 'Cert:\CurrentUser\My' `
                  -ErrorAction SilentlyContinue |
        Where-Object Thumbprint -eq $Thumbprint | Select-Object -First 1
}
if ($cert.Thumbprint -ne $Thumbprint) { throw "Сертификат AeroReg не найден: $CertPath" }
if ((Get-AuthenticodeSignature $MsixPath).SignerCertificate.Thumbprint -ne $Thumbprint) {
    throw 'MSIX подписан другим сертификатом'
}

$trusted = Get-ChildItem $TrustedPeople -ErrorAction SilentlyContinue |
           Where-Object Thumbprint -eq $Thumbprint
Write-Host "Сертификат: $($cert.Subject) | доверен: $([bool]$trusted)"

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Start-Process powershell -Verb RunAs -Wait -ArgumentList @(
        '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"",
        '-CertPath', "`"$CertPath`"", '-MsixPath', "`"$MsixPath`""
    )
    return
}

if (-not $trusted) {
    if (-not (Test-Path $CertPath)) {
        $CertPath = Join-Path $env:TEMP 'AeroRegDev.cer'
        [IO.File]::WriteAllBytes($CertPath, $cert.Export('Cert'))
    }
    Import-Certificate -FilePath $CertPath -CertStoreLocation $TrustedPeople | Out-Null
}

$local = Join-Path $env:TEMP 'AeroReg.msix'
Copy-Item $MsixPath $local -Force
Unblock-File $local
Add-AppxPackage -Path $local
Remove-Item $local -Force
Write-Host 'Установлено' -ForegroundColor Green
