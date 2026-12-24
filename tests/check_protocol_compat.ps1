# Check against the latest reachable production tag, without fetching anything.
# Source archives still run the hardware-free scan and packet tests.
param([string]$Candidate = "engine\prototable.h")

$ErrorActionPreference = "Stop"
$tag = $null
if ((Test-Path -LiteralPath ".git") -and (Get-Command git -ErrorAction SilentlyContinue)) {
    $tag = git tag --merged HEAD --list "v[0-9]*" --sort=-version:refname |
        Where-Object { $_ -match '^v\d+\.\d+\.\d+$' } | Select-Object -First 1
}
if (!$tag) {
    if ($env:CI -eq 'true') { throw "Fetch production tags and their history before the CI build." }
    Write-Warning "No local release tag. Skipping historical protocol comparison."
    return
}

function Read-OctansProtocolTable([string]$source) {
    $source = $source -replace '(?s)/\*.*?\*/|//[^\r\n]*', ''
    $variants = [regex]::Match($source, '(?s)enum octans_proto_variant\s*\{(.*?)\}').Groups[1].Value
    $ids = @($variants.Split(',') | ForEach-Object { $_ -replace '\s', '' } | Where-Object { $_ })
    $rows = [regex]::Matches($source, '(?ms)^\s*OCTANS_PROTO\((.*?)\),\s*$')
    if (!$ids.Count -or !$rows.Count) { throw "Cannot read Octans protocol definitions." }
    $keys = [System.Collections.Hashtable]::new([StringComparer]::Ordinal)
    foreach ($row in $rows) {
        # Ignore formatting only outside quoted brand/model strings.
        $key = $row.Groups[1].Value -replace '\s+(?=(?:[^"]*"[^"]*")*[^"]*$)', ''
        if ($keys.ContainsKey($key)) { $keys[$key].Count++; continue }
        $keys[$key] = @{ Text = $row.Groups[1].Value -replace '\s+', ' '; Count = 1 }
    }
    return @{ Ids = $ids; Keys = $keys; Count = $rows.Count }
}

$reference = git show "$($tag):engine/prototable.h"
if ($LASTEXITCODE) { throw "Cannot read the protocol table at $tag." }
$before = Read-OctansProtocolTable ($reference -join [Environment]::NewLine)
$after = Read-OctansProtocolTable (Get-Content -LiteralPath $Candidate -Raw -Encoding UTF8)
for ($i = 0; $i -lt $before.Ids.Count; $i++) {
    if ($before.Ids[$i] -cne $after.Ids[$i]) {
        throw "Protocol ID $i changed from $($before.Ids[$i]) in $tag. Append new variants at the end."
    }
}
# Deliberate replacements must name the exact old and new normalized rows,
# the affected release, and a corresponding replay case in this repository.
# A HUB 2.0 reserves usage 000E for firmware. Pair 14A9 with its wired 46A9.
$reviewed = @(@{
    Tag = 'v2.1.27'
    Old = '"Rapoo","Rapoo VT9 Pro V2",0x24AE,0x14A9,0xFF00,0x000E,-1,OCTANS_DEV_MOUSE,OCTANS_CONN_DONGLE_24G,FAM_RAPOO_PUSH,VAR_RAPOO_MOUSE_R7,TX_LISTEN,0x07,64,0x07,CURVE_NONE,PROTO_F_PASSIVE_ONLY'
    New = '"Rapoo","Rapoo VT9 Pro V2",0x24AE,0x14A9,0xFF00,0x0002,-1,OCTANS_DEV_MOUSE,OCTANS_CONN_DONGLE_24G,FAM_RAPOO_PUSH,VAR_RAPOO_MOUSE_R7,TX_LISTEN,0x07,19,0x07,CURVE_NONE,PROTO_F_PASSIVE_ONLY|PROTO_F_FORCE_NAME'
    Test = 'test_rapoo_nordic_routes'
})
$lost = @($before.Keys.Keys | Where-Object {
    $key = $_
    if ($after.Keys.ContainsKey($key) -and $after.Keys[$key].Count -ge $before.Keys[$key].Count) {
        return $false
    }
    foreach ($change in $reviewed) {
        if ($change.Tag -ceq $tag -and $change.Old -ceq $key -and $after.Keys.ContainsKey($change.New) -and
            $change.Test -match '^test_[a-zA-Z0-9_]+$' -and
            (Select-String -Path tests\test_engine.c,tests\test_device_scan.c -SimpleMatch "$($change.Test)();" -Quiet)) {
            return $false
        }
    }
    return $true
})
if ($lost.Count) {
    foreach ($key in $lost) { Write-Host "Missing or modified from $tag : $($before.Keys[$key].Text)" }
    throw "Review $($lost.Count) changed or removed protocol definitions for backward compatibility."
}
Write-Host "[compat] $tag - $($before.Count) published protocol rows checked."
