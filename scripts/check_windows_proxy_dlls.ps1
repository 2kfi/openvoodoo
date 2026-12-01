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
$stream = [System.IO.File]::OpenRead($coreDll)
$reader = [System.IO.BinaryReader]::new($stream)
try {
    if ($reader.ReadUInt16() -ne 0x5A4D) {
        throw "Main module has no MZ header: $coreDll"
    }
    $stream.Position = 0x3C
    $peOffset = $reader.ReadInt32()
    if ($peOffset -lt 64 -or $peOffset -gt ($stream.Length - 6)) {
        throw "Main module has an invalid PE header: $coreDll"
    }
    $stream.Position = $peOffset
    if ($reader.ReadUInt32() -ne 0x00004550) {
        throw "Main module has no PE signature: $coreDll"
    }
    $machine = $reader.ReadUInt16()
}
finally {
    $reader.Dispose()
    $stream.Dispose()
}

$proxyNames = @(
    "ddraw",
    "d3d8",
    "d3d9",
    "d3d10",
    "d3d11",
    "glide2x",
    "glide3x"
)
if ($machine -eq 0x8664) {
    $proxyNames += "d3d12"
}
elseif ($machine -ne 0x014c) {
    throw ("Unsupported OpenVoodoo PE machine: 0x{0:X4}" -f $machine)
}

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
