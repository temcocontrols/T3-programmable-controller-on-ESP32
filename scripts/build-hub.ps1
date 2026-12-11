# Build the Hub firmware (HUB2, ESP32-S3) on a Windows box.
#
# Usage:
#   .\scripts\build-hub.ps1                 # normal build
#   .\scripts\build-hub.ps1 -Clean          # fullclean first
#   .\scripts\build-hub.ps1 -Target esp32s3 # explicit target
#
# Expects ESP-IDF 5.5.x at C:\esp\esp-idf with tools at C:\esp\.espressif,
# which is what the installer in section 5 of the parallel build plan sets up.
# IDF_GITHUB_ASSETS is pinned to the Espressif mirror because direct GitHub
# release downloads from this network time out.

param(
    [string]$Target = 'esp32s3',
    [switch]$Clean,
    [string]$IdfPath = 'C:\esp\esp-idf',
    [string]$ToolsPath = 'C:\esp\.espressif'
)

$ErrorActionPreference = 'Stop'

if (-not (Test-Path $IdfPath)) {
    throw "ESP-IDF not found at $IdfPath. Run install.ps1 first."
}
if (-not (Test-Path $ToolsPath)) {
    throw "IDF tools not found at $ToolsPath. Run install.ps1 first."
}

$env:IDF_PATH = $IdfPath
$env:IDF_TOOLS_PATH = $ToolsPath
$env:IDF_GITHUB_ASSETS = 'dl.espressif.com'

$exportScript = Join-Path $IdfPath 'export.ps1'
if (-not (Test-Path $exportScript)) {
    throw "export.ps1 missing from $IdfPath - the IDF checkout is incomplete."
}
. $exportScript | Out-Null

$repo = Split-Path -Parent $PSScriptRoot
Push-Location $repo
try {
    Write-Host "repo:   $repo"
    Write-Host "target: $Target"
    & idf.py --version

    if ($Clean) {
        & idf.py fullclean
    }

    # set-target rewrites sdkconfig, so only do it when the target differs.
    $current = $null
    if (Test-Path 'sdkconfig') {
        $line = Select-String -Path 'sdkconfig' -Pattern '^CONFIG_IDF_TARGET="(.+)"' |
                Select-Object -First 1
        if ($line) { $current = $line.Matches[0].Groups[1].Value }
    }
    if ($current -ne $Target) {
        Write-Host "switching target: $current -> $Target"
        & idf.py set-target $Target
    }

    & idf.py build
    if ($LASTEXITCODE -ne 0) {
        throw "build failed with exit code $LASTEXITCODE"
    }

    Write-Host ''
    Write-Host 'build ok - artifacts in build/'
    Get-ChildItem 'build' -Filter '*.bin' -ErrorAction SilentlyContinue |
        Select-Object Name, Length |
        Format-Table -AutoSize
}
finally {
    Pop-Location
}
