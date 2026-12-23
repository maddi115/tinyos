# island/perf/collect.ps1 - measure island.exe from INSIDE Windows.
#
# The tracker in WSL has to cross the WSL <-> Windows boundary to read
# tasklist.exe, and that boundary is what wedges when Windows sleeps.
# This script does not cross anything: it runs on Windows, writes the
# numbers to a plain text file, and the WSL tracker reads that file.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File collect.ps1
#   powershell ... -File collect.ps1 -Seconds 30
#   powershell ... -File collect.ps1 -OutFile D:\perf.txt
#
# One line per sample, appended to the file:
#   2026-12-22T20:31:02 pid=8640 cpu=100.0 cpu1=100.0 rss=33.4MB thr=3 hnd=88 mach=11.3%
#
# Ctrl+C stops it. The file keeps the whole run.

param(
    [int]$Seconds = 0,
    [double]$Interval = 1.0,
    [string]$OutFile = "C:\maddis\island-perf.txt",
    [string]$OutFile2 = "",
    [switch]$Quiet
)

$ErrorActionPreference = "Continue"
$cores = [Environment]::ProcessorCount

function Get-MachineLoad {
    try {
        $c = Get-CimInstance Win32_Processor -ErrorAction Stop |
             Measure-Object -Property LoadPercentage -Average
        return [math]::Round($c.Average, 1)
    } catch { return -1 }
}

function Get-Island {
    $p = Get-Process -Name island -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($p) { $p.Refresh() }
    return $p
}

function Write-Sample {
    param([string]$Line)
    foreach ($f in @($OutFile, $OutFile2)) {
        if ([string]::IsNullOrWhiteSpace($f)) { continue }
        try {
            Add-Content -Path $f -Value $Line -ErrorAction Stop
            # keep the file small: a long run must not fill the disk
            if ((Test-Path $f) -and ((Get-Item $f).Length -gt 1048576)) {
                $keep = Get-Content -Path $f -Tail 2000
                Set-Content -Path $f -Value $keep
            }
        } catch {
            if (-not $Quiet) { Write-Host "  (cannot write $f : $($_.Exception.Message))" }
        }
    }
}

if (-not $Quiet) {
    Write-Host ""
    Write-Host "island perf collector - $cores cores"
    Write-Host "  writing to : $OutFile"
    if (-not [string]::IsNullOrWhiteSpace($OutFile2)) {
        Write-Host "  and to     : $OutFile2"
    }
    Write-Host "  stop with  : Ctrl+C"
    Write-Host ""
}

$prevCpu = $null
$prevTime = $null
$deadline = $null
if ($Seconds -gt 0) { $deadline = (Get-Date).AddSeconds($Seconds) }
$started = Get-Date
$count = 0

while ($true) {
    $now = Get-Date
    $p = Get-Island

    if ($p) {
        $cpu = $p.TotalProcessorTime.TotalSeconds
        if (($prevCpu -ne $null) -and ($prevTime -ne $null)) {
            $dt = ($now - $prevTime).TotalSeconds
            $d = $cpu - $prevCpu
            if ($d -lt 0) { $d = 0 }
            if ($dt -gt 0) {
                $pct1 = [math]::Round(($d / $dt) * 100.0, 1)
                $pctAll = [math]::Round(($d / $dt) * 100.0 / $cores, 1)
                $rss = [math]::Round($p.WorkingSet64 / 1MB, 1)
                $thr = $p.Threads.Count
                $hnd = $p.HandleCount
                $mach = Get-MachineLoad
                $stamp = $now.ToString("yyyy-MM-ddTHH:mm:ss")
                $line = "$stamp pid=$($p.Id) cpu=$pctAll cpu1=$pct1 rss=$($rss)MB thr=$thr hnd=$hnd mach=$mach%"
                Write-Sample -Line $line
                if (-not $Quiet) { Write-Host $line }
                $count++
            }
        }
        $prevCpu = $cpu
        $prevTime = $now
    } else {
        if (-not $Quiet) { Write-Host "$($now.ToString('HH:mm:ss')) island.exe is not running" }
        $prevCpu = $null
        $prevTime = $null
    }

    if ($deadline -ne $null -and (Get-Date) -ge $deadline) { break }
    Start-Sleep -Milliseconds ([int]($Interval * 1000))
}

if (-not $Quiet) {
    $el = ((Get-Date) - $started).TotalSeconds
    Write-Host ""
    Write-Host "collector stopped: $count samples in $([math]::Round($el,1))s"
    Write-Host "the numbers are in: $OutFile"
    Write-Host ""
}
