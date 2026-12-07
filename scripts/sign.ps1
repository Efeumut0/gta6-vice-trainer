param([string]$Directory = 'dist')
$ErrorActionPreference = 'Stop'
if (-not $env:TRAINER_RELEASE_KEY) { throw 'TRAINER_RELEASE_KEY is missing.' }
$manifest = (Resolve-Path -LiteralPath (Join-Path $Directory 'manifest.json')).Path
$rsa = [Security.Cryptography.RSACryptoServiceProvider]::new()
try {
    $rsa.PersistKeyInCsp = $false
    $rsa.FromXmlString($env:TRAINER_RELEASE_KEY)
    $algorithm = [Security.Cryptography.CryptoConfig]::MapNameToOID('SHA256')
    $signature = $rsa.SignData([IO.File]::ReadAllBytes($manifest), $algorithm)
    [IO.File]::WriteAllBytes((Join-Path (Split-Path $manifest) 'manifest.sig'), $signature)
} finally { $rsa.Dispose() }
