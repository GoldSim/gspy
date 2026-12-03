<#
.SYNOPSIS
    Build GSPy from this source tree and assemble the portable release zip.

.DESCRIPTION
    1. Builds GSPy.sln (Release|x64) for Python 3.14: the bridge (GSPy_Release_314.dll) and the
       loader (Loader\gspy.dll).
    2. Stages dist\gspy_v<version>_portable\ with:
         python_runtime\          copied from -PythonRuntime (a portable Python 3.14 with NumPy)
         examples\<each>\         the tracked example files + gspy.dll (loader) + gspy_core.dll (bridge)
         README.md, CHANGELOG.md, LICENSE, THIRD_PARTY_LICENSES.md, gspy.schema.json
    3. Zips it to dist\gspy_v<version>_portable.zip and prints its SHA-256.

    The release binaries therefore always come from the committed source.

.PARAMETER PythonRuntime
    Folder holding the portable Python to bundle (python.exe, python314.dll, Lib\site-packages\numpy ...).

.PARAMETER PythonHome
    Python 3.14 installation used to compile (headers, libs, NumPy headers). Default: $env:PYTHON_3_14_HOME.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 -PythonRuntime D:\gspy\python_runtime
#>
param(
    [Parameter(Mandatory = $true)][string]$PythonRuntime,
    [string]$PythonHome = $env:PYTHON_3_14_HOME,
    [string]$OutDir
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if (-not $OutDir) { $OutDir = Join-Path $repo 'dist' }

# --- version from GSPy.h ---
$h = Get-Content (Join-Path $repo 'GSPy.h') -Raw
$v = foreach ($part in 'MAJOR', 'MINOR', 'PATCH') {
    if ($h -notmatch "#define GSPY_VERSION_$part\s+(\d+)") { throw "GSPY_VERSION_$part not found in GSPy.h" }
    $Matches[1]
}
$version = $v -join '.'
Write-Host "GSPy version $version"

# --- checks ---
if (-not $PythonHome -or -not (Test-Path (Join-Path $PythonHome 'include\Python.h'))) {
    throw "PythonHome '$PythonHome' is not a Python 3.14 installation with headers (set PYTHON_3_14_HOME or pass -PythonHome)."
}
foreach ($f in 'python.exe', 'python314.dll', 'Lib\site-packages\numpy') {
    if (-not (Test-Path (Join-Path $PythonRuntime $f))) { throw "PythonRuntime '$PythonRuntime' has no $f." }
}

# --- build ---
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\amd64\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild) { throw 'MSBuild not found (install Visual Studio 2022 with "Desktop development with C++").' }
$env:PYTHON_3_14_HOME = $PythonHome
& $msbuild (Join-Path $repo 'GSPy.sln') -t:Rebuild -p:Configuration=Release -p:Platform=x64 -p:PYTHON_VERSION=314 -v:m -nologo
if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)." }
$core = Join-Path $repo 'x64\Release\GSPy_Release_314.dll'
$loader = Join-Path $repo 'x64\Release\Loader\gspy.dll'

# --- stage ---
$name = "gspy_v${version}_portable"
$stage = Join-Path $OutDir $name
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force $stage | Out-Null

Write-Host "Copying python_runtime ..."
robocopy $PythonRuntime (Join-Path $stage 'python_runtime') /E /NFL /NDL /NJH /NJS /NP /XD __pycache__ | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy failed ($LASTEXITCODE)." }
$lic = Join-Path $stage 'python_runtime\LICENSE.txt'
if (-not (Test-Path $lic) -and (Test-Path (Join-Path $PythonHome 'LICENSE.txt'))) { Copy-Item (Join-Path $PythonHome 'LICENSE.txt') $lic }

# Example files: only what git tracks (no logs, caches or local DLLs).
Push-Location $repo
try { $files = git ls-files examples } finally { Pop-Location }
foreach ($f in $files) {
    $dest = Join-Path $stage $f
    New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
    Copy-Item (Join-Path $repo $f) $dest
}
foreach ($dir in Get-ChildItem (Join-Path $stage 'examples') -Directory) {
    if (Test-Path (Join-Path $dir.FullName 'gspy.json')) {
        Copy-Item $loader (Join-Path $dir.FullName 'gspy.dll')
        Copy-Item $core (Join-Path $dir.FullName 'gspy_core.dll')
    }
}
Copy-Item (Join-Path $repo 'README.md') $stage
Copy-Item (Join-Path $repo 'gspy.schema.json') $stage
foreach ($d in 'CHANGELOG.md', 'LICENSE', 'THIRD_PARTY_LICENSES.md') { Copy-Item (Join-Path $repo "docs\$d") $stage }

# --- zip ---
$zip = Join-Path $OutDir "$name.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
# Write entries one by one so names use '/' (ZipFile.CreateFromDirectory on .NET Framework writes '\').
$archive = [System.IO.Compression.ZipFile]::Open($zip, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    $root = (Resolve-Path $OutDir).Path.TrimEnd('\') + '\'
    foreach ($file in Get-ChildItem $stage -Recurse -File) {
        $entry = $file.FullName.Substring($root.Length).Replace('\', '/')
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file.FullName, $entry, [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
    }
}
finally { $archive.Dispose() }
$hash = (Get-FileHash $zip -Algorithm SHA256).Hash
Write-Host "Release: $zip"
Write-Host "SHA-256: $hash"
