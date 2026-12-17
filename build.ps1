# Configures and builds CrossGhost.dll. Without -NoPublish the DLL is
# copied to dist/. Run scripts/fetch-deps.ps1 once before the first build.
param(
    [ValidateSet('Release', 'Debug')]
    [string]$Config = 'Release',
    # Default (EU) CrossGhost server compiled into the DLL (game backend and room
    # service). Players can switch servers in the panel's Settings.
    [string]$PublicOrigin = 'https://hitmanghost.ramon.cc',
    # Release tag compiled into the DLL for the update check (vX.Y or vX.Y.Z).
    # Defaults to the release tag on the checked-out commit; a build of an
    # untagged commit gets none and never checks for updates.
    [string]$Version,
    [switch]$NoPublish,
    # Lets GHOST_SERVICE_URL override the room service at runtime (testing only).
    [switch]$DevelopmentServiceOverride
)

$ErrorActionPreference = 'Stop'
$build = Join-Path $PSScriptRoot 'build'
$dist = Join-Path $PSScriptRoot 'dist'

if (!$PSBoundParameters.ContainsKey('Version')) {
    $Version = ''
    try {
        $tag = git -C $PSScriptRoot describe --tags --exact-match --match 'v*' HEAD 2>$null
        if ($LASTEXITCODE -eq 0 -and $tag -match '^v\d+\.\d+(\.\d+)?$') { $Version = $tag }
    } catch {}
}
Write-Host "Version: $(if ($Version) { $Version } else { 'none (no update check)' })"

cmake -S $PSScriptRoot -B $build -G 'Visual Studio 17 2022' -A x64 `
    "-DGHOST_PUBLIC_ORIGIN=$PublicOrigin" `
    "-DGHOST_VERSION=$Version" `
    "-DGHOST_DEVELOPMENT_SERVICE_OVERRIDE=$($DevelopmentServiceOverride.IsPresent.ToString().ToUpperInvariant())"
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed with exit code $LASTEXITCODE" }
cmake --build $build --config $Config --parallel
if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE" }

$dll = Join-Path $build "$Config\CrossGhost.dll"
if (!(Test-Path -LiteralPath $dll)) { throw "Build did not produce $dll" }
if (!$NoPublish) {
    if (!$PublicOrigin) { throw 'Publishing requires -PublicOrigin. Use -NoPublish for local development.' }
    New-Item -ItemType Directory -Force -Path $dist | Out-Null
    Copy-Item -LiteralPath $dll -Destination (Join-Path $dist 'CrossGhost.dll') -Force
    $dll = Join-Path $dist 'CrossGhost.dll'
    Write-Host "Universal DLL ready: $dll"
}
Get-FileHash -LiteralPath $dll -Algorithm SHA256 | Format-List Path, Hash
