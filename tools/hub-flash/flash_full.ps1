# Full write of a HUB2 (ESP32-S3, 32 MB) from the bench. One command.
#
# Why this exists
# ---------------
# App-only flashes from the Temco ISP tool land at 0x10000. This project's
# factory slot is 0x120000, so those writes go to unused flash and the board keeps
# booting the older image. This script does the one write that fixes the layout:
# bootloader, partition table and app, with the app at the offset the table says.
#
# Use it once with `-Table isp`, then later app-only ISP flashes hit the live
# slot. Build with the same table first:
#
#   idf.py -B build_isp -D PARTITION_TABLE_CUSTOM_FILENAME=temco_partitions_isp.csv build
#   tools\hub-flash\flash_full.ps1 -Com COM5 -Table isp -BuildDir build_isp
#
# Without -Com the script only reports the artifact set and the addresses.

param(
    [string]$Com = '',
    [ValidateSet('factory', 'isp')][string]$Table = 'factory',
    [string]$BuildDir = 'build',
    [int]$Baud = 460800,
    [switch]$NoVerify
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$bd = Join-Path $repo $BuildDir

$tableFile = if ($Table -eq 'isp') { 'temco_partitions_isp.csv' } else { 'temco_partitions.csv' }
$appOffset = if ($Table -eq 'isp') { '0x10000' } else { '0x120000' }

$arts = @(
    @{ name = 'bootloader.bin';        addr = '0x0' },
    @{ name = 'partition-table.bin';   addr = '0x8000' },
    @{ name = 'ota_data_initial.bin';  addr = '0x19000' },
    @{ name = 'temco_app.bin';         addr = $appOffset }
)

Write-Host "repo      : $repo"
Write-Host "build dir : $bd"
Write-Host "table     : $tableFile (app at $appOffset)"

$missing = @()
$plan = @()
foreach ($a in $arts) {
    $p = Join-Path $bd $a.name
    if (Test-Path $p) {
        $h = (Get-FileHash $p -Algorithm SHA256).Hash
        $len = (Get-Item $p).Length
        $plan += "$($a.addr) $($a.name) $len B sha256=$($h.Substring(0,16))"
    } else {
        $missing += $a.name
    }
}

$plan | ForEach-Object { Write-Host "  $_" }

if ($missing.Count -gt 0) {
    Write-Host ""
    Write-Host "MISSING: $($missing -join ', ')" -ForegroundColor Red
    exit 3
}

if (-not $Com) {
    Write-Host ""
    Write-Host "(dry run: no -Com given, nothing written)"
    exit 0
}

$esptool = 'C:\Espressif\python_env\idf5.5_py3.12_env\Scripts\python.exe'
if (-not (Test-Path $esptool)) { Write-Host "esptool python not found: $esptool" -ForegroundColor Red; exit 4 }

Write-Host ""
Write-Host "writing $Com at $Baud baud ..."
$espArgs = @('-m', 'esptool', '--chip', 'esp32s3', '-p', $Com, '-b', "$Baud",
          '--before', 'default_reset', '--after', 'hard_reset',
          'write_flash', '--flash_mode', 'dout', '--flash_size', '32MB',
          '--flash_freq', '80m', '--verify')
foreach ($a in $arts) {
    $espArgs += $a.addr
    $espArgs += (Join-Path $bd $a.name)
}
& $esptool @espArgs
$rc = $LASTEXITCODE
Write-Host "esptool exit: $rc"
if ($rc -ne 0) { exit $rc }

if (-not $NoVerify) {
    Write-Host ""
    Write-Host "read back md5 of the app region ..."
    & $esptool -m esptool --chip esp32s3 -p $Com -b $Baud verify_flash --flash_size 32MB $appOffset (Join-Path $bd 'temco_app.bin')
}

Write-Host ""
Write-Host "done. Open http://192.168.0.191/hub and check five pages."


