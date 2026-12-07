param([string]$CMake = 'cmake', [string]$Generator = 'Visual Studio 17 2022')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$build = Join-Path $root 'build'
$version = (Get-Content -Raw -LiteralPath (Join-Path $root 'VERSION.txt')).Trim()
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'VERSION.txt must use MAJOR.MINOR.PATCH' }

function Invoke-CMake([string[]]$Arguments) {
    & $CMake @Arguments
    if ($LASTEXITCODE -ne 0) { throw "CMake failed ($LASTEXITCODE)" }
}

function Build-Component($Name, $Targets, $Options = @()) {
    $directory = Join-Path $build $Name
    Invoke-CMake (@('-S', (Join-Path $root $Name), '-B', $directory, '-G', $Generator, '-A', 'x64') + $Options)
    Invoke-CMake (@('--build', $directory, '--config', 'Release', '--parallel', '3', '--target') + $Targets)
}

Build-Component 'sdk-input' @('victory_mod_host', 'menu_focus') @('-DGTA6_MOD_SDK_DEPLOY=OFF')
Build-Component 'cheat-source' @('cheat_menu_mod') @('-DGTA6_MOD_SDK_DEPLOY=OFF', "-DFETCHCONTENT_SOURCE_DIR_GTA6_MOD_SDK=$root/sdk-input", "-DTRAINER_VERSION=$version")
Build-Component 'vice-reference' @('ViceHook')
Build-Component 'vitals-check' @('panel_test', 'menu_test', 'extras_test', 'vehicle_target_test')

foreach ($name in @('panel_test', 'extras_test', 'vehicle_target_test', 'menu_test')) {
    $testArguments = @()
    if ($name -eq 'menu_test') { $testArguments = @((Join-Path $build 'cheat-source/Release/GTA6ViceTrainer.dll')) }
    & (Join-Path $build "vitals-check/Release/$name.exe") @testArguments
    if ($LASTEXITCODE -ne 0) { throw "$name failed ($LASTEXITCODE)" }
}
