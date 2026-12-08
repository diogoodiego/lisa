# Gera 3dsilu.cia a partir do 3dsilu.elf (compile com make antes).
# Usa o makerom.exe e o bannertool.exe que o setup.ps1 baixa em .\ferramentas;
# -Tools <pasta> aponta para outro lugar.
param([string]$Tools)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Split-Path -Parent $here
$banner = Join-Path $here 'banner.bnr'
$smdh = Join-Path $here 'icon.icn'

if (-not $Tools) { $Tools = Join-Path $root 'ferramentas' }
foreach ($exe in 'makerom.exe', 'bannertool.exe') {
    if (-not (Test-Path (Join-Path $Tools $exe))) {
        throw "Falta $exe em $Tools. Rode antes: powershell -ExecutionPolicy Bypass -File setup.ps1"
    }
}
if (-not (Test-Path "$root\3dsilu.elf")) { throw 'Falta o 3dsilu.elf. Compile antes (veja o README).' }

function Run($exe) {
    & (Join-Path $Tools $exe) @args
    if ($LASTEXITCODE -ne 0) { throw "$exe falhou ($LASTEXITCODE)" }
}

& (Join-Path $here 'assets.ps1')
Run bannertool.exe makebanner -i "$here\banner.png" -a "$here\silencio.wav" -o $banner
Run bannertool.exe makesmdh -s 3dsilu -l '3dsilu - ilustracao' -p diogoodiego -i "$here\icon.png" -o $smdh
Run makerom.exe -f cia -o "$root\3dsilu.cia" -elf "$root\3dsilu.elf" -rsf "$here\app.rsf" -icon $smdh -banner $banner -exefslogo -target t "-DAPP_ROMFS=$root\romfs"
Get-Item "$root\3dsilu.cia" | Select-Object Name, Length
