param(
    [ValidateSet("Release", "Debug", "RelWithDebInfo")]
    [string]$BuildType = "Release",
    [string]$BuildDir = "build",
    [string]$ReferenceRepo = ""
)

$ErrorActionPreference = "Stop"

$cmakeArgs = @(
    "-B", $BuildDir,
    "-G", "Ninja",
    "-DCMAKE_BUILD_TYPE=$BuildType",
    "-DTHREADFORGE_BUILD_TESTS=ON",
    "-DTHREADFORGE_BUILD_EXAMPLES=ON",
    "-DTHREADFORGE_BUILD_BENCHMARKS=ON"
)

if ($ReferenceRepo -ne "") {
    $cmakeArgs += "-DTHREADFORGE_REFERENCE_REPO=$ReferenceRepo"
}

cmake @cmakeArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

cmake --build $BuildDir --parallel
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

ctest --test-dir $BuildDir --output-on-failure
exit $LASTEXITCODE
