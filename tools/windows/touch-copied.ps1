# Gives the files robocopy just copied the time of now (see build-windows.cmd).
# SPDX-License-Identifier: MPL-2.0
param([string]$Log, [string]$From, [string]$To)
$from = [IO.Path]::GetFullPath($From).TrimEnd('\') + '\'
$to = [IO.Path]::GetFullPath($To).TrimEnd('\') + '\'
$now = Get-Date
$n = 0
foreach ($line in Get-Content -Encoding Unicode $Log) {
  $p = $line.Trim()
  if (-not $p.StartsWith($from, [StringComparison]::OrdinalIgnoreCase)) { continue }
  $t = $to + $p.Substring($from.Length)
  if (Test-Path -LiteralPath $t -PathType Leaf) { (Get-Item -LiteralPath $t).LastWriteTime = $now; $n++ }
}
"touched $n copied file(s)"
