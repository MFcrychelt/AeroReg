# Creates a self-signed code-signing certificate for local MSIX sideloading.
# Publisher in Package.appxmanifest must equal the certificate subject.
param(
    [string]$Subject  = "CN=AeroReg Dev",
    [string]$PfxPath  = "$PSScriptRoot\AeroRegDev.pfx",
    [string]$CerPath  = "$PSScriptRoot\AeroRegDev.cer",
    [string]$Password = "AeroRegDev!"
)
$ErrorActionPreference = "Stop"
$cert = New-SelfSignedCertificate `
    -Type Custom -Subject $Subject -KeyUsage DigitalSignature -FriendlyName "AeroReg Dev" `
    -CertStoreLocation "Cert:\CurrentUser\My" `
    -TextExtension @("2.5.29.37={text}1.3.6.1.5.5.7.3.3", "2.5.29.19={text}")
$secure = ConvertTo-SecureString -String $Password -Force -AsPlainText
Export-PfxCertificate -Cert $cert -FilePath $PfxPath -Password $secure | Out-Null
Export-Certificate  -Cert $cert -FilePath $CerPath | Out-Null
Write-Host "cert: $($cert.Thumbprint)"
Write-Host "pfx : $PfxPath"
Write-Host "cer : $CerPath"
