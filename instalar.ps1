# StrangerThings v2 - descarga WLED dentro de esta carpeta sin tocar los ficheros propios
# (usermods/stranger_things, platformio_override.ini, LEEME.md, este script).
#
# Uso (PowerShell, en esta carpeta):
#   powershell -ExecutionPolicy Bypass -File .\instalar.ps1

$WLED_TAG = 'v16.0.1'
Set-Location -LiteralPath $PSScriptRoot

if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    throw 'No encuentro git. Instalalo desde https://git-scm.com y vuelve a ejecutar.'
}
if (-not (Get-Command npm -ErrorAction SilentlyContinue)) {
    throw 'No encuentro npm. Instala Node.js LTS desde https://nodejs.org y vuelve a ejecutar.'
}

if (-not (Test-Path -LiteralPath '.git')) {
    git init -q
    git remote add origin https://github.com/wled/WLED.git
}

Write-Host "Descargando WLED $WLED_TAG ..."
git fetch --depth 1 origin "refs/tags/${WLED_TAG}:refs/tags/${WLED_TAG}"
if ($LASTEXITCODE -ne 0) { throw 'git fetch ha fallado' }

git -c advice.detachedHead=false checkout -q $WLED_TAG
if ($LASTEXITCODE -ne 0) { throw 'git checkout ha fallado' }

Write-Host 'Instalando dependencias de la interfaz web (npm ci) ...'
npm ci
if ($LASTEXITCODE -ne 0) { throw 'npm ci ha fallado' }

Write-Host ''
Write-Host 'Listo. Abre esta carpeta en VS Code y compila el entorno "strangerthings" de PlatformIO.'
