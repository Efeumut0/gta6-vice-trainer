param([string]$Directory = 'dist')
$ErrorActionPreference = 'Stop'
$release = (Resolve-Path -LiteralPath $Directory).Path
$fixture = Join-Path ([IO.Path]::GetTempPath()) ("trainer-test-" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $fixture | Out-Null
$previousAppData = $env:LOCALAPPDATA
$env:LOCALAPPDATA = $fixture
$tamper = $false
$global:ViceTrainerUpdateTestState = @{ running=$false; waited=$false; status=''; sdk='' }
$manifest = Get-Content -Raw -LiteralPath (Join-Path $release 'manifest.json') | ConvertFrom-Json
$global:ViceTrainerUpdateTestState.tag = "v$($manifest.version)"
function Invoke-RestMethod {
    param([switch]$UseBasicParsing,[int]$TimeoutSec,[uri]$Uri,[hashtable]$Headers)
    if ($Uri.Host -ne 'api.github.com' -or $Uri.AbsolutePath -notlike '*/releases/latest' -or $Headers['Cache-Control'] -ne 'no-cache') {
        throw 'Latest version lookup did not bypass the cached download redirect'
    }
    @{ tag_name=$global:ViceTrainerUpdateTestState.tag; draft=$false; prerelease=$false }
}
function Invoke-WebRequest {
    param([switch]$UseBasicParsing,[int]$TimeoutSec,[uri]$Uri,[string]$OutFile)
    $name = [IO.Path]::GetFileName($Uri.LocalPath)
    if ($Uri.AbsolutePath -notlike "*/releases/download/$($global:ViceTrainerUpdateTestState.tag)/*") {
        throw 'Asset was not pinned to the selected release tag'
    }
    if ($name.EndsWith('.zip') -and $global:ViceTrainerUpdateTestState.noDownload) {
        throw 'The current version tried to download its ZIP'
    }
    Copy-Item -LiteralPath (Join-Path $release $name) -Destination $OutFile
    if ($tamper -and $name -eq 'manifest.json') { Add-Content -LiteralPath $OutFile -Value ' ' }
}
function Get-Process {
    param([string[]]$Name,[int]$Id)
    if ($Id -eq 4242 -and $global:ViceTrainerUpdateTestState.running) {
        $process = [pscustomobject]@{ Id=$Id }
        $process | Add-Member ScriptMethod WaitForExit {
            $state = $global:ViceTrainerUpdateTestState
            $event = Get-Content -LiteralPath $state.status -Tail 1
            if ($event -notlike 'downloaded|*') { throw 'Wait started before the package was verified' }
            if ((Get-Content -LiteralPath $state.sdk) -ne 'old SDK') { throw 'SDK replaced before game exit' }
            $state.running = $false
            $state.waited = $true
        }
        $process
    }
}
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
        Set-Content -LiteralPath (Join-Path $root 'gta6-mod-sdk/trainer-version.txt') -Value '0.0.0'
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
    $global:ViceTrainerUpdateTestState.tag = 'v99.0.0'
    try {
        & $update -InstalledVersion '0.0.0'
        throw 'Signed manifest from a different tag was accepted'
    } catch {
        if ($_.Exception.Message -ne 'The signed manifest does not match the selected release tag.') { throw }
    }
    $global:ViceTrainerUpdateTestState.tag = "v$($manifest.version)"
    $backup = Join-Path $fixture 'backups'
    $status = Join-Path $fixture 'events.txt'
    $global:ViceTrainerUpdateTestState.status = $status
    $global:ViceTrainerUpdateTestState.sdk = Join-Path $roots[2] 'gta6-mod-sdk.dll'
    $global:ViceTrainerUpdateTestState.running = $true
    & $update -Mode Install -WaitForExit -HostProcessId 4242 -LarpMods $roots[2] -BackupRoot $backup -InstalledVersion '0.0.0' -StatusPath $status
    if (-not $global:ViceTrainerUpdateTestState.waited) { throw 'The updater did not wait for the game' }
    $events = (Get-Content -LiteralPath $status) -join ';'
    $version = $manifest.version
    if ($events -ne "downloading|0.0.0|$version;downloaded|0.0.0|$version;installed|0.0.0|$version") {
        throw "Unexpected update events: $events"
    }
    foreach ($root in $roots) {
        $trainer = 'gta6-mod-sdk/GTA6ViceTrainer.dll'
        if ((Get-FileHash -LiteralPath (Join-Path $root $trainer)).Hash.ToLowerInvariant() -ne $manifest.files."mods/$trainer") {
            throw 'Installed DLL hash mismatch'
        }
        if (Test-Path -LiteralPath (Join-Path $root 'gta6-mod-sdk/CheatMenuMod.dll')) { throw 'Legacy DLL was left behind' }
        if ((Get-Content -LiteralPath (Join-Path $root 'gta6-mod-sdk/external-window.txt')) -ne 'local preference') {
            throw 'User preference was changed'
        }
        if ((Get-Content -LiteralPath (Join-Path $root 'gta6-mod-sdk/update-history.txt')) -ne "installed|0.0.0|$version") {
            throw 'Version history missing'
        }
        $helper = 'gta6-mod-sdk/updater/Update.ps1'
        if ((Get-FileHash -LiteralPath (Join-Path $root $helper)).Hash.ToLowerInvariant() -ne $manifest.files."mods/$helper") {
            throw 'In-game updater was not installed'
        }
    }
    if (-not (Get-ChildItem -LiteralPath $backup -Recurse -Filter 'restore.json')) { throw 'Backup manifest missing' }
    $currentStatus = Join-Path $fixture 'current.txt'
    $global:ViceTrainerUpdateTestState.noDownload = $true
    & $update -Mode Install -WaitForExit -HostProcessId 4242 -LarpMods $roots[2] -InstalledVersion $version -StatusPath $currentStatus
    if ((Get-Content -LiteralPath $currentStatus) -ne "current|$version|$version") { throw 'Current version status is incorrect' }
    Write-Output 'Updater passed signature, progress, running-game wait, current-version, history, migration and backup checks.'
} finally {
    Remove-Variable -Scope Global ViceTrainerUpdateTestState
    $env:LOCALAPPDATA = $previousAppData
    [IO.Directory]::Delete($fixture,$true)
}
