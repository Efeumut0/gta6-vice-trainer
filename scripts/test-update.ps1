param([string]$Directory = 'dist')
$ErrorActionPreference = 'Stop'
$release = (Resolve-Path -LiteralPath $Directory).Path
$fixture = Join-Path ([IO.Path]::GetTempPath()) ("trainer-test-" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $fixture | Out-Null
$previousAppData = $env:LOCALAPPDATA
$env:LOCALAPPDATA = $fixture
$tamper = $false
function Invoke-WebRequest {
    param([switch]$UseBasicParsing,[int]$TimeoutSec,[uri]$Uri,[string]$OutFile)
    $name = [IO.Path]::GetFileName($Uri.LocalPath)
    Copy-Item -LiteralPath (Join-Path $release $name) -Destination $OutFile
    if ($tamper -and $name -eq 'manifest.json') { Add-Content -LiteralPath $OutFile -Value ' ' }
}
function Get-Process { param([string[]]$Name) }
try {
    # Match the packaged layout without installing or touching any actual game paths.
    foreach ($name in @('Update.ps1','ReleasePublicKey.xml')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $fixture
    }
    $update = Join-Path $fixture 'Update.ps1'
    $roots = @((Join-Path $fixture 'darner/mods'),(Join-Path $fixture 'JustCity/mods'),(Join-Path $fixture 'Larp/mods'))
    foreach ($root in $roots) {
        New-Item -ItemType Directory -Path (Join-Path $root 'gta6-mod-sdk') -Force | Out-Null
        Set-Content -LiteralPath (Join-Path $root 'gta6-mod-sdk.dll') -Value 'old SDK'
        Set-Content -LiteralPath (Join-Path $root 'gta6-mod-sdk/CheatMenuMod.dll') -Value 'legacy trainer'
        Set-Content -LiteralPath (Join-Path $root 'gta6-mod-sdk/external-window.txt') -Value 'local preference'
    }
    $result = & $update -InstalledVersion '0.0.0'
    if ($result -notmatch 'Update available') { throw 'Update check did not report a new version' }
    $tamper = $true
    try {
        & $update -InstalledVersion '0.0.0'
        throw 'Tampered manifest was accepted'
    } catch {
        if ($_.Exception.Message -ne 'Release signature validation failed.') { throw }
    }
    $tamper = $false
    $backup = Join-Path $fixture 'backups'
    & $update -Mode Install -LarpMods $roots[2] -BackupRoot $backup
    $manifest = Get-Content -Raw -LiteralPath (Join-Path $release 'manifest.json') | ConvertFrom-Json
    foreach ($root in $roots) {
        $trainer = 'gta6-mod-sdk/GTA6ViceTrainer.dll'
        if ((Get-FileHash -LiteralPath (Join-Path $root $trainer)).Hash.ToLowerInvariant() -ne $manifest.files."mods/$trainer") {
            throw 'Installed DLL hash mismatch'
        }
        if (Test-Path -LiteralPath (Join-Path $root 'gta6-mod-sdk/CheatMenuMod.dll')) { throw 'Legacy DLL was left behind' }
        if ((Get-Content -LiteralPath (Join-Path $root 'gta6-mod-sdk/external-window.txt')) -ne 'local preference') {
            throw 'User preference was changed'
        }
    }
    if (-not (Get-ChildItem -LiteralPath $backup -Recurse -Filter 'restore.json')) { throw 'Backup manifest missing' }
    Write-Output 'Updater passed manifest, tamper rejection, three-target installation, migration, and backup checks.'
} finally {
    $env:LOCALAPPDATA = $previousAppData
    [IO.Directory]::Delete($fixture,$true)
}
