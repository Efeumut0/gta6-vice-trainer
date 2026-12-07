param([string]$Directory = 'dist')
$ErrorActionPreference = 'Stop'
$manifestPath = (Resolve-Path -LiteralPath (Join-Path $Directory 'manifest.json')).Path
$rsa = [Security.Cryptography.RSACryptoServiceProvider]::new()
try {
    $rsa.PersistKeyInCsp = $false
    $rsa.FromXmlString((Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'ReleasePublicKey.xml')))
    $oid = [Security.Cryptography.CryptoConfig]::MapNameToOID('SHA256')
    $signature = (Resolve-Path -LiteralPath (Join-Path $Directory 'manifest.sig')).Path
    if (-not $rsa.VerifyData([IO.File]::ReadAllBytes($manifestPath),$oid,[IO.File]::ReadAllBytes($signature))) {
        throw 'Signature validation failed'
    }
} finally { $rsa.Dispose() }

$manifest = Get-Content -Raw -LiteralPath $manifestPath | ConvertFrom-Json
$zipPath = Join-Path $Directory $manifest.archive
if ((Get-Item -LiteralPath $zipPath).Length -ne $manifest.size -or
    (Get-FileHash -LiteralPath $zipPath).Hash.ToLowerInvariant() -cne $manifest.sha256) {
    throw 'ZIP validation failed'
}
Write-Output 'Verified manifest signature and ZIP digest.'
