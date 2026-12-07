<#
  hub_bringup.ps1 - one pass over everything the PLC image is supposed to do.

  Run it on any Windows box that can reach the hub. It changes nothing on the
  hub: every check is a read over HTTP or Modbus TCP.

  Usage
    .\hub_bringup.ps1 -Hub 192.168.1.50
    .\hub_bringup.ps1 -Hub 192.168.1.50 -Tls -SkipModbus

  Exit code is the number of failed checks, so a script can gate on it.
  PowerShell 5.1 compatible: no ternaries, no null-coalescing.
#>

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string] $Hub,
    [int]    $HttpPort = 80,
    [int]    $ModbusPort = 502,
    [switch] $Tls,
    [switch] $SkipModbus,
    [switch] $Verbose2
)

$ErrorActionPreference = 'Stop'
$script:results = New-Object System.Collections.ArrayList
$script:notes = New-Object System.Collections.ArrayList

function Add-Result {
    param([string]$Name, [string]$State, [string]$Detail)
    [void]$script:results.Add([pscustomobject]@{
        Check = $Name; State = $State; Detail = $Detail
    })
    if ($Verbose2) { Write-Host ("[{0}] {1} - {2}" -f $State, $Name, $Detail) }
}

function Get-Base {
    if ($Tls) { return ("https://{0}:443" -f $Hub) }
    if ($HttpPort -eq 80) { return ("http://{0}" -f $Hub) }
    return ("http://{0}:{1}" -f $Hub, $HttpPort)
}

function Get-Text {
    param([string]$Path, [int]$TimeoutSec = 15)
    $url = (Get-Base) + $Path
    $p = @{ Uri = $url; TimeoutSec = $TimeoutSec; UseBasicParsing = $true }
    if ($Tls) {
        # The hub serves a self-signed certificate. Reaching it is the point of
        # the check, so validation is skipped here and the subject is reported.
        $p['SkipCertificateCheck'] = $true
    }
    $r = Invoke-WebRequest @p
    return $r.Content
}

function Get-Json {
    param([string]$Path, [int]$TimeoutSec = 15)
    return (Get-Text -Path $Path -TimeoutSec $TimeoutSec | ConvertFrom-Json)
}

# ---------------------------------------------------------------- Modbus read

function Read-ModbusRegisters {
    param([string]$ComputerName, [int]$Port, [int]$Start, [int]$Count, [int]$UnitId = 1)
    $client = New-Object System.Net.Sockets.TcpClient
    try {
        $iar = $client.BeginConnect($ComputerName, $Port, $null, $null)
        if (-not $iar.AsyncWaitHandle.WaitOne(4000)) { throw "connect timeout to $ComputerName`:$Port" }
        $client.EndConnect($iar)
        $stream = $client.GetStream()
        $stream.ReadTimeout = 4000
        $stream.WriteTimeout = 4000

        $req = New-Object byte[] 12
        $req[0] = 0; $req[1] = 1              # transaction
        $req[2] = 0; $req[3] = 0              # protocol
        $req[4] = 0; $req[5] = 6              # length
        $req[6] = [byte]$UnitId
        $req[7] = 3                            # read holding registers
        $req[8] = [byte](($Start -shr 8) -band 0xFF); $req[9] = [byte]($Start -band 0xFF)
        $req[10] = [byte](($Count -shr 8) -band 0xFF); $req[11] = [byte]($Count -band 0xFF)
        $stream.Write($req, 0, $req.Length)

        $hdr = New-Object byte[] 9
        $got = 0
        while ($got -lt 9) {
            $n = $stream.Read($hdr, $got, 9 - $got)
            if ($n -le 0) { throw "short header" }
            $got += $n
        }
        if ($hdr[7] -ne 3) { throw ("modbus exception {0}" -f $hdr[8]) }
        $bytes = $hdr[8]
        $data = New-Object byte[] $bytes
        $got = 0
        while ($got -lt $bytes) {
            $n = $stream.Read($data, $got, $bytes - $got)
            if ($n -le 0) { throw "short body" }
            $got += $n
        }
        $vals = @()
        for ($i = 0; $i -lt $bytes; $i += 2) {
            $vals += ([int]$data[$i] -shl 8) -bor [int]$data[$i + 1]
        }
        return $vals
    }
    finally {
        $client.Close()
    }
}

# ------------------------------------------------------------------- checks

Write-Host ("Hub bring-up  {0}" -f (Get-Base))
Write-Host ("Time          {0}" -f (Get-Date -Format s))
Write-Host ''

# 1. /status
$status = $null
try {
    $status = Get-Json -Path '/status'
    $detail = "ip={0} product={1} hw={2} ver={3}" -f $status.ip, $status.product, $status.hw, $status.ver
    Add-Result '/status answers' 'PASS' $detail
} catch {
    Add-Result '/status answers' 'FAIL' $_.Exception.Message
}

if ($status -ne $null) {
    if ([string]$status.ver -ne '') {
        Add-Result 'firmware revision present' 'PASS' ([string]$status.ver)
    } else {
        Add-Result 'firmware revision present' 'FAIL' 'ver is empty: fw_rev did not reach /status'
    }
    if ([string]$status.ui -eq '/hub') {
        Add-Result '/status advertises the page' 'PASS' '/hub'
    } else {
        Add-Result '/status advertises the page' 'FAIL' ("ui field is '{0}'" -f $status.ui)
    }
}

# 2. the page
try {
    $html = Get-Text -Path '/hub'
    if ($html -match 'T3 <span>HUB' -or $html -match 'T3 HUB') {
        Add-Result '/hub serves the dashboard' 'PASS' ("{0} bytes" -f $html.Length)
    } else {
        Add-Result '/hub serves the dashboard' 'FAIL' 'page came back but is not the hub page'
    }
} catch {
    Add-Result '/hub serves the dashboard' 'FAIL' $_.Exception.Message
}

# 3. points
$points = @()
try {
    $pj = Get-Json -Path '/api/v1/points'
    $points = @($pj.data)
    if ($points.Count -gt 0) {
        $first = $points[0]
        $detail = "{0} points, first {1}={2}{3}" -f $points.Count, $first.id, $first.value, $first.unit
        Add-Result '/api/v1/points lists points' 'PASS' $detail
        $noId = @($points | Where-Object { [string]$_.id -eq '' }).Count
        if ($noId -eq 0) {
            Add-Result 'every point has an id' 'PASS' ("{0} ids" -f $points.Count)
        } else {
            Add-Result 'every point has an id' 'FAIL' ("{0} points without an id" -f $noId)
        }
    } else {
        Add-Result '/api/v1/points lists points' 'FAIL' 'the list is empty: no point source registered'
    }
} catch {
    Add-Result '/api/v1/points lists points' 'FAIL' $_.Exception.Message
}

# 4. instant query
try {
    $q = Get-Json -Path '/api/v1/query?query=*'
    $seriesCount = @($q.data.result).Count
    if ($q.status -eq 'success' -and $q.data.resultType -eq 'vector' -and $seriesCount -gt 0) {
        Add-Result '/api/v1/query returns a vector' 'PASS' ("{0} series" -f $seriesCount)
    } elseif ($q.status -eq 'success' -and $seriesCount -eq 0) {
        Add-Result '/api/v1/query returns a vector' 'FAIL' 'the vector is empty: no point source registered'
    } else {
        Add-Result '/api/v1/query returns a vector' 'FAIL' ("status={0} type={1}" -f $q.status, $q.data.resultType)
    }
} catch {
    Add-Result '/api/v1/query returns a vector' 'FAIL' $_.Exception.Message
}

# 5. labels and series, which Grafana calls when a dashboard loads
try {
    $l = Get-Json -Path '/api/v1/labels'
    if ($l.status -eq 'success') {
        Add-Result '/api/v1/labels answers' 'PASS' ("{0} names" -f @($l.data).Count)
    } else {
        Add-Result '/api/v1/labels answers' 'FAIL' ("status={0}" -f $l.status)
    }
} catch {
    Add-Result '/api/v1/labels answers' 'FAIL' $_.Exception.Message
}

# 6. metrics text
try {
    $m = Get-Text -Path '/metrics'
    $lines = ($m -split "`n" | Where-Object { $_ -match '^t3_' }).Count
    if ($lines -gt 0) {
        Add-Result '/metrics exposes t3_ series' 'PASS' ("{0} sample lines" -f $lines)
    } else {
        Add-Result '/metrics exposes t3_ series' 'FAIL' 'no t3_ lines: point source or naming changed'
    }
} catch {
    Add-Result '/metrics exposes t3_ series' 'FAIL' $_.Exception.Message
}

# 7. history: one series per point, all samples inside it
if ($points.Count -gt 0) {
    $now = [int][double]::Parse((Get-Date -UFormat %s))
    $start = $now - 3600
    $ok = 0; $bad = @()
    foreach ($p in ($points | Select-Object -First 2)) {
        $path = "/api/v1/query_range?query={0}&start={1}&end={2}" -f $p.id, $start, $now
        try {
            $r = Get-Json -Path $path -TimeoutSec 30
            $series = @($r.data.result)
            if ($series.Count -eq 0) {
                $bad += ("{0}: no series" -f $p.id)
                continue
            }
            if ($series.Count -gt 1) {
                $bad += ("{0}: {1} series, expected one" -f $p.id, $series.Count)
                continue
            }
            $vals = @($series[0].values)
            if ($vals.Count -lt 2) {
                $bad += ("{0}: {1} samples, expected at least 2" -f $p.id, $vals.Count)
                continue
            }
            $prev = -1; $order = $true
            foreach ($v in $vals) {
                $t = [int64]$v[0]
                if ($t -lt $prev) { $order = $false }
                $prev = $t
            }
            if (-not $order) { $bad += ("{0}: samples out of time order" -f $p.id); continue }
            $ok++
        } catch {
            $bad += ("{0}: {1}" -f $p.id, $_.Exception.Message)
        }
    }
    if ($bad.Count -eq 0 -and $ok -gt 0) {
        Add-Result 'query_range folds records into one series' 'PASS' ("{0} points, ordered samples" -f $ok)
    } elseif ($ok -eq 0 -and $bad.Count -eq 0) {
        Add-Result 'query_range folds records into one series' 'FAIL' 'no point was tested'
    } elseif ($bad.Count -gt 0 -and $ok -eq 0) {
        # A brand new unit has an empty trendlog. That is a SKIP, not a failure.
        $empty = @($bad | Where-Object { $_ -match 'no series|0 samples' }).Count
        if ($empty -eq $bad.Count) {
            Add-Result 'query_range folds records into one series' 'SKIP' 'trendlog has no records in the last hour yet'
        } else {
            Add-Result 'query_range folds records into one series' 'FAIL' ($bad -join '; ')
        }
    } else {
        Add-Result 'query_range folds records into one series' 'FAIL' ($bad -join '; ')
    }
} else {
    Add-Result 'query_range folds records into one series' 'SKIP' 'no points reported, nothing to ask for'
}

# 8. TLS on 443, when asked for
if ($Tls) {
    try {
        $tc = New-Object System.Net.Sockets.TcpClient
        $tc.Connect($Hub, 443)
        $ssl = New-Object System.Net.Security.SslStream($tc.GetStream(), $false, { param($s, $cert, $chain, $errors) return $true })
        $ssl.AuthenticateAsClient($Hub)
        $cert = New-Object System.Security.Cryptography.X509Certificates.X509Certificate2($ssl.RemoteCertificate)
        Add-Result 'TLS on 443' 'PASS' ("subject={0} until {1}" -f $cert.Subject, $cert.NotAfter.ToString('yyyy-MM-dd'))
        $ssl.Close(); $tc.Close()
    } catch {
        Add-Result 'TLS on 443' 'FAIL' $_.Exception.Message
    }
}

# 9. Modbus, which is what the site's own equipment talks
if (-not $SkipModbus) {
    try {
        $regs = Read-ModbusRegisters -ComputerName $Hub -Port $ModbusPort -Start 0 -Count 8
        Add-Result 'Modbus TCP reads registers 0-7' 'PASS' (($regs | ForEach-Object { '{0:X4}' -f $_ }) -join ' ')
    } catch {
        Add-Result 'Modbus TCP reads registers 0-7' 'FAIL' $_.Exception.Message
    }

    try {
        $wg = Read-ModbusRegisters -ComputerName $Hub -Port $ModbusPort -Start 2210 -Count 2
        Add-Result 'WireGuard state in 2210-2211' 'PASS' (("enabled={0} connected={1}" -f $wg[0], $wg[1]))
    } catch {
        Add-Result 'WireGuard state in 2210-2211' 'FAIL' $_.Exception.Message
    }
}

# ------------------------------------------------------------------- report

$pad = 41
Write-Host ''
Write-Host ("{0} {1}  {2}" -f 'CHECK'.PadRight($pad), 'STATE', 'DETAIL')
Write-Host ('-' * ($pad + 6 + 60))
foreach ($r in $script:results) {
    $state = $r.State.PadRight(6)
    Write-Host ("{0} {1}  {2}" -f $r.Check.PadRight($pad), $state, $r.Detail)
}
Write-Host ''
$fails = @($script:results | Where-Object { $_.State -eq 'FAIL' }).Count
$skips = @($script:results | Where-Object { $_.State -eq 'SKIP' }).Count
$pass = @($script:results | Where-Object { $_.State -eq 'PASS' }).Count
$c = $pass.ToString() + ' pass, ' + $fails.ToString() + ' fail, ' + $skips.ToString() + ' skip'
Write-Host $c
Write-Host ''
Write-Host 'Not checked by this script, do them by hand:'
Write-Host '  - SNMP trap: send one from a manager to UDP 162 and watch the hub log.'
Write-Host '  - Screens: look at the panel, PLC home and PLC energy.'
Write-Host '  - Trendlog depth: needs a unit that has run for weeks, then query 30 days.'
exit $fails

