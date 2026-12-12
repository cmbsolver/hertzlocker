$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$buildDir = if ($env:BUILD_DIR) { $env:BUILD_DIR } else { Join-Path $repoRoot "build\release-windows" }
$stageDir = Join-Path $buildDir "stage"

cmake -S $repoRoot -B $buildDir -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_INSTALL_PREFIX="$stageDir"
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed." }
cmake --build $buildDir --parallel
if ($LASTEXITCODE -ne 0) { throw "Build failed." }
cmake --install $buildDir --prefix "$stageDir"
if ($LASTEXITCODE -ne 0) { throw "Install staging failed." }

$executable = Join-Path $stageDir "bin\hertzlocker.exe"
if (-not (Get-Command windeployqt -ErrorAction SilentlyContinue)) {
    throw "windeployqt from the matching Qt installation is required to bundle Qt."
}
windeployqt --compiler-runtime $executable
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed." }

$archive = Join-Path $repoRoot "hertzlocker-windows-x64.zip"
Compress-Archive -Path (Join-Path $stageDir "*") -DestinationPath $archive -Force
Write-Output "Created $archive"