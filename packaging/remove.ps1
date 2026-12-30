$ErrorActionPreference = 'Stop'
$Thumbprint = '572ED2AB24FEF0E796F8895DF0710D6B87F87CDD'
$PackageName = 'AeroReg'
$stores = 'Cert:\LocalMachine\TrustedPeople', 'Cert:\LocalMachine\Root', 'Cert:\LocalMachine\My',
          'Cert:\CurrentUser\TrustedPeople', 'Cert:\CurrentUser\Root', 'Cert:\CurrentUser\My'

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Start-Process powershell -Verb RunAs -Wait -ArgumentList @(
        '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`""
    )
    return
}

$package = Get-AppxPackage -Name $PackageName
if ($package) {
    $package | Remove-AppxPackage
    Write-Host 'Приложение удалено' -ForegroundColor Green
} else {
    Write-Host 'Приложение не установлено'
}

$found = Get-ChildItem $stores -ErrorAction SilentlyContinue |
         Where-Object Thumbprint -eq $Thumbprint
if ($found) {
    $found | Remove-Item -Force
    Write-Host "Сертификат удалён (копий: $($found.Count))" -ForegroundColor Green
} else {
    Write-Host 'Сертификат не найден'
}
