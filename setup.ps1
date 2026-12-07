# Baixa o que o projeto precisa para compilar e empacotar. Rode uma vez:
#   powershell -ExecutionPolicy Bypass -File setup.ps1
#
#   - makerom e bannertool em .\ferramentas, que geram o .cia
#   - a imagem Docker devkitpro/devkitarm, que compila o app
#
# Cada download e conferido por SHA-256.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'   # com a barra, o PowerShell 5 baixa devagar
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$tools = Join-Path $root 'ferramentas'
New-Item -ItemType Directory -Force $tools | Out-Null

function Get-Tool($name, $url, $sha256, $inside) {
    $exe = Join-Path $tools $name
    if (Test-Path $exe) { Write-Host "$name : ja instalado"; return }
    $tmp = Join-Path ([IO.Path]::GetTempPath()) ('3dsilu-' + [Guid]::NewGuid())
    New-Item -ItemType Directory $tmp | Out-Null
    try {
        Write-Host "$name : baixando de $url"
        $zip = Join-Path $tmp 'pacote.zip'
        Invoke-WebRequest $url -OutFile $zip -UseBasicParsing
        $got = (Get-FileHash $zip -Algorithm SHA256).Hash
        if ($got -ne $sha256) { throw "$name : SHA-256 diferente do esperado ($got). Nao foi instalado." }
        Expand-Archive $zip (Join-Path $tmp 'x')
        Copy-Item (Join-Path $tmp "x\$inside") $exe
        Write-Host "$name : instalado"
    } finally {
        Remove-Item $tmp -Recurse -Force
    }
}

Get-Tool 'makerom.exe' `
    'https://github.com/3DSGuy/Project_CTR/releases/download/makerom-v0.19.0/makerom-v0.19.0-win_x86_64.zip' `
    '88df4455e60556374e202d507f54ee03fac7493ec9554ab853157524b6d69db0' `
    'makerom.exe'

# o repositorio original do bannertool saiu do ar; este e um fork
Get-Tool 'bannertool.exe' `
    'https://github.com/Epicpkmn11/bannertool/releases/download/v1.2.2/bannertool.zip' `
    'e4259c08fe8944ebadd5f4b96f9a8603e5427338074cfc46323fbbc3410d51ed' `
    'windows-x86_64\bannertool.exe'

$image = 'devkitpro/devkitarm'
if (-not (Get-Command docker -ErrorAction SilentlyContinue)) {
    Write-Warning 'Docker nao encontrado. Para compilar, instale o Docker Desktop ou o devkitPro.'
    return
}
$id = docker image ls -q $image
if ($LASTEXITCODE -ne 0) { throw 'O Docker nao respondeu. Abra o Docker Desktop e rode o setup de novo.' }
if ($id) {
    Write-Host "$image : ja baixada"
} else {
    docker pull $image
    if ($LASTEXITCODE -ne 0) { throw "docker pull $image falhou" }
}
Write-Host 'Pronto.'
