# Gera 3dsilu.cia a partir do 3dsilu.elf (compile com make antes).
# Precisa de makerom.exe e bannertool.exe numa pasta: -Tools <pasta>
param([Parameter(Mandatory = $true)][string]$Tools)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Split-Path -Parent $here
$banner = Join-Path $here 'banner.bnr'
$smdh = Join-Path $here 'icon.icn'

function Run($exe) {
    & (Join-Path $Tools $exe) @args
    if ($LASTEXITCODE -ne 0) { throw "$exe falhou ($LASTEXITCODE)" }
}

& (Join-Path $here 'assets.ps1')
Run bannertool.exe makebanner -i "$here\banner.png" -a "$here\silencio.wav" -o $banner
Run bannertool.exe makesmdh -s 3dsilu -l '3dsilu - ilustracao' -p diogoodiego -i "$here\icon.png" -o $smdh
Run makerom.exe -f cia -o "$root\3dsilu.cia" -elf "$root\3dsilu.elf" -rsf "$here\app.rsf" -icon $smdh -banner $banner -exefslogo -target t
Get-Item "$root\3dsilu.cia" | Select-Object Name, Length
