param(
    [string]$BuildDirectory = "build-msvc"
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $BuildDirectory -PathType Container)) {
    throw "Build directory does not exist: $BuildDirectory"
}

$buildRoot = (Resolve-Path -LiteralPath $BuildDirectory).Path
$coreDll = Join-Path $buildRoot "openvoodoo.dll"

if (-not (Test-Path -LiteralPath $coreDll -PathType Leaf)) {
    throw "Expected main module was not found: $coreDll"
}

$coreHash = (Get-FileHash -LiteralPath $coreDll -Algorithm SHA256).Hash
$proxyNames = @(
    "ddraw",
    "d3d8",
    "d3d9",
    "d3d10",
    "d3d11",
    "d3d12",
    "glide2x",
    "glide3x"
)

foreach ($name in $proxyNames) {
    $proxyDll = Join-Path $buildRoot "$name.dll"
    if (-not (Test-Path -LiteralPath $proxyDll -PathType Leaf)) {
        throw "Missing game-local proxy DLL: $proxyDll"
    }

    $proxyHash = (Get-FileHash -LiteralPath $proxyDll -Algorithm SHA256).Hash
    if ($proxyHash -cne $coreHash) {
        throw "$proxyDll is not an exact copy of openvoodoo.dll"
    }

    Write-Host "PASS $name.dll"
}

Write-Host "Verified $($proxyNames.Count) proxy DLL aliases against openvoodoo.dll."
