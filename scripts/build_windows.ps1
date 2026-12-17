param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',
    [switch]$Package
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake -and (Test-Path -LiteralPath $vswhere)) {
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($vs) {
        $candidate = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
        if (Test-Path -LiteralPath $candidate) { $cmake = $candidate }
    }
}
if (-not $cmake) { throw '未找到 CMake。请安装 CMake 或带 C++ CMake 工具的 Visual Studio 2022。' }
$ctest = Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
$cpack = Join-Path (Split-Path -Parent $cmake) 'cpack.exe'

& $cmake -S $root -B (Join-Path $root 'build') -G 'Visual Studio 17 2022' -A x64 -DMD_FETCH_WXWIDGETS=ON -DMD_BUILD_TESTS=ON
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $cmake --build (Join-Path $root 'build') --config $Configuration --parallel
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $ctest --test-dir (Join-Path $root 'build') -C $Configuration --output-on-failure
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($Package) {
    & $cpack --config (Join-Path $root 'build\CPackConfig.cmake') -C $Configuration -B (Join-Path $root 'dist')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
