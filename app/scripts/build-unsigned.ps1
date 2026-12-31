#requires -Version 7.0
<#
.SYNOPSIS
  Build the unsigned Fenwing entry HAP offline.

.DESCRIPTION
  Uses the DevEco Studio bundled Node/ohpm/hvigor, installs only local file:
  dependencies, and runs assembleHap --no-daemon. It never calls hdc. With a local DevEco signing configuration, hvigor can
  also produce a signed debug HAP. Never publish that file.

.PARAMETER DevEcoHome
  DevEco Studio installation directory. Defaults to the standard location.

.PARAMETER SkipOhpmInstall
  Reuse the existing entry/oh_modules links and skip "ohpm install --all".
#>
param(
  [string]$DevEcoHome = 'C:\Program Files\Huawei\DevEco Studio',
  [switch]$SkipOhpmInstall
)
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$nodeHome = Join-Path $DevEcoHome 'tools\node'
$ohpm = Join-Path $DevEcoHome 'tools\ohpm\bin\ohpm.bat'
$hvigor = Join-Path $DevEcoHome 'tools\hvigor\bin\hvigorw.bat'
foreach ($required in @($nodeHome, $ohpm, $hvigor, (Join-Path $DevEcoHome 'sdk'))) {
  if (-not (Test-Path -LiteralPath $required)) {
    throw "DevEco component not found: $required (pass -DevEcoHome <dir>)"
  }
}
$logs = Join-Path $project 'logs'
New-Item -ItemType Directory -Force -Path $logs | Out-Null
$ohpmLog = Join-Path $logs 'ohpm-install.log'
$hvigorLog = Join-Path $logs 'hvigor-assembleHap.log'

$env:PATH = "$nodeHome;$(Join-Path $DevEcoHome 'tools\ohpm\bin');$env:PATH"
$env:NODE_HOME = $nodeHome
$env:DEVECO_SDK_HOME = Join-Path $DevEcoHome 'sdk'

Push-Location -LiteralPath $project
try {
  if (-not $SkipOhpmInstall) {
    $ErrorActionPreference = 'Continue'
    & $ohpm install --all *> $ohpmLog
    $ohpmCode = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($ohpmCode -ne 0) {
      Get-Content -LiteralPath $ohpmLog -Tail 40
      throw "ohpm install failed with exit code $ohpmCode"
    }
    Write-Host "ohpm install: exit 0 (log: $ohpmLog)"
  }
  $ErrorActionPreference = 'Continue'
  & $hvigor assembleHap --no-daemon --stacktrace *> $hvigorLog
  $buildCode = $LASTEXITCODE
  $ErrorActionPreference = 'Stop'
} finally {
  Pop-Location
}

if ($buildCode -ne 0) {
  Select-String -Path $hvigorLog -Pattern 'ArkTS Compiler Error|ERROR:|Error Message' |
    Select-Object -First 12 | ForEach-Object { $_.Line }
  Get-Content -LiteralPath $hvigorLog -Tail 20
  exit $buildCode
}

$hap = Join-Path $project 'entry\build\default\outputs\default\entry-default-unsigned.hap'
if (-not (Test-Path -LiteralPath $hap)) {
  throw "hvigor exited 0 but unsigned HAP is missing: $hap"
}
$item = Get-Item -LiteralPath $hap
$hash = (Get-FileHash -LiteralPath $hap -Algorithm SHA256).Hash.ToLowerInvariant()
Write-Host "hvigor assembleHap: exit 0"
Write-Host "unsigned HAP: $($item.FullName)"
Write-Host "size: $($item.Length) bytes"
Write-Host "sha256: $hash"
Write-Host "hvigor log: $hvigorLog"
