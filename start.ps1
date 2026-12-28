# Запуск Physics Sandbox.
#   .\start.ps1           — режим разработки (Vite + Electron)
#   .\start.ps1 -Release  — полная сборка и запуск

param(
  [switch]$Release
)

$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot

if (-not (Get-Command npm -ErrorAction SilentlyContinue)) {
  throw 'npm не найден. Установите Node.js 22+ и повторите запуск.'
}

if (-not (Test-Path -LiteralPath '.\node_modules')) {
  npm install
  if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
  }
}

$nativeAddon = '.\native\build\Release\physim_native.node'
if (-not (Test-Path -LiteralPath $nativeAddon)) {
  npm run build:native
  if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
  }
}

if ($Release) {
  npm start
} else {
  npm run sandbox
}

exit $LASTEXITCODE
