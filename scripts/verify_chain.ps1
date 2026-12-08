# verify_chain.ps1 - Windows version of verify_chain.sh.
# Checks bsty-miner's PoW hash against real GlobalBoost-Y blocks from your node.
#
# Usage (PowerShell, from the miner folder):
#   .\scripts\verify_chain.ps1 -Recent 200 -Spread 100
#   .\scripts\verify_chain.ps1 -Cli "C:\GlobalBoost\globalboost-cli.exe" -CliArgs "-datadir=D:\bsty"
param(
    [int]$Recent = 200,
    [int]$Spread = 100,
    [string]$Cli = "globalboost-cli.exe",
    [string]$CliArgs = "",
    [string]$Miner = ".\bsty-miner.exe"
)
$ErrorActionPreference = "Stop"

function Invoke-Cli([string[]]$a) {
    $all = @()
    if ($CliArgs) { $all += $CliArgs.Split(" ") }
    $all += $a
    (& $Cli @all).Trim()
}

$tip = [int](Invoke-Cli @("getblockcount"))
Write-Host "Chain tip: $tip. Checking $Recent recent blocks and $Spread spread over the chain."

$heights = New-Object System.Collections.Generic.SortedSet[int]
for ($i = 0; $i -le $Spread; $i++) {
    [void]$heights.Add([int][math]::Floor($tip * $i / [math]::Max($Spread, 1)))
}
for ($h = [math]::Max(0, $tip - $Recent + 1); $h -le $tip; $h++) { [void]$heights.Add($h) }

$headers = foreach ($h in $heights) {
    $hash = Invoke-Cli @("getblockhash", "$h")
    Invoke-Cli @("getblockheader", $hash, "false")
}
$headers | & $Miner --check-header -
exit $LASTEXITCODE
