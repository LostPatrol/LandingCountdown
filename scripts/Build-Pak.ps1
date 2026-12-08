# Generate, cook, and verify the standalone Blueprint prototype.
#Requires -Version 7.4
[CmdletBinding()]
param(
    [string]$EngineRoot = (Join-Path $env:ProgramFiles 'Epic Games\UE_4.27'),
    [string]$BuildRoot,
    [ValidatePattern('^\d+\.\d+\.\d+$')][string]$ReleaseVersion,
    [switch]$VerifyHologram,
    [switch]$BuildFixture,
    [switch]$FixtureHost
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = Split-Path $PSScriptRoot -Parent
$sourceProject = Join-Path $root 'engine\FSD'
$evidenceRoot = Join-Path $root 'agent\codex'
if ($BuildRoot) {
    # Keep Unreal's large compiler intermediates on the selected scratch drive.
    $null = New-Item -ItemType Directory -Path $BuildRoot -Force
    $projectInputs = 'FSD.uproject','Source','Config' | ForEach-Object { Join-Path $sourceProject $_ }
    Copy-Item -LiteralPath $projectInputs -Destination $BuildRoot -Recurse -Force
    $evidenceRoot = Join-Path $BuildRoot 'BuildEvidence'
} else {
    $BuildRoot = $sourceProject
}
$project = Join-Path $BuildRoot 'FSD.uproject'
$engine = Join-Path $EngineRoot 'Engine'
$editor = Join-Path $engine 'Binaries\Win64\UE4Editor-Cmd.exe'
$unrealPak = Join-Path $engine 'Binaries\Win64\UnrealPak.exe'
$build = Join-Path $engine 'Build\BatchFiles\Build.bat'
$run = Join-Path $evidenceRoot ('build-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
$dist = Join-Path $root 'dist'
$null = New-Item -ItemType Directory -Path $run,$dist -Force
Write-Host "Build evidence: $run"

# Run a tool and preserve the exact console output for diagnosis.
function Invoke-LandingBuild {
    param([string]$Tool, [string]$Step, [string[]]$Arguments)
    $log = Join-Path $run "$Step.log"
    & $Tool @Arguments *> $log
    if ($LASTEXITCODE -ne 0) {
        Get-Content -LiteralPath $log -Tail 35 | Write-Host
        throw "$Step failed. See $log"
    }
}

# Write and inspect the exact root entries before placing the ZIP in dist.
function Write-LandingRelease {
    param([string]$SourcePak, [string]$Version)
    $zipName = "$name-v$Version.zip"
    $tempZip = Join-Path $run $zipName
    $payloads = [ordered]@{
        (Split-Path $SourcePak -Leaf) = $SourcePak
        'LICENSES.txt' = (Join-Path $root 'LICENSE')
    }
    $archive = [IO.Compression.ZipFile]::Open($tempZip, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($entry in $payloads.GetEnumerator()) {
            $null = [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $entry.Value, $entry.Key)
        }
    } finally {
        $archive.Dispose()
    }
    $archive = [IO.Compression.ZipFile]::OpenRead($tempZip)
    try {
        if ($archive.Entries.Count -ne $payloads.Count -or
            (Compare-Object @($payloads.Keys) @($archive.Entries.FullName) -CaseSensitive)) {
            throw "Unexpected entries in $tempZip"
        }
        foreach ($entry in $archive.Entries) {
            $stream = $entry.Open()
            try {
                $hash = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash
                if ($hash -cne (Get-FileHash -LiteralPath $payloads[$entry.FullName] -Algorithm SHA256).Hash) {
                    throw "ZIP payload differs from the input: $($entry.FullName)"
                }
            } finally {
                $stream.Dispose()
            }
        }
    } finally {
        $archive.Dispose()
    }
    $zip = Join-Path $dist $zipName
    Copy-Item -LiteralPath $tempZip -Destination $zip -Force
    Get-FileHash -LiteralPath $zip -Algorithm SHA256
}

Invoke-LandingBuild $build 'build' @('FSDEditor', 'Win64', 'Development', "-Project=$project",
    '-WaitMutex', '-NoHotReloadFromIDE')
$common = @($project, '-unattended', '-nullrhi', '-nosplash', '-nosound', '-nocrashreports')
$generatedLog = Join-Path $run 'generate-editor.log'
$generateArgs = $common + @('-run=LandingAuthor', "-abslog=$generatedLog")
if ($BuildFixture) { $generateArgs += '-Fixture' }
if ($FixtureHost) { $generateArgs += '-FixtureHost' }
if ($VerifyHologram) { $generateArgs += '-VerifyHologram' }
Invoke-LandingBuild $editor 'generate' $generateArgs
if (!(Select-String -LiteralPath $generatedLog -SimpleMatch 'PLC_GENERATED' -Quiet)) {
    throw "Blueprint generation did not finish. See $generatedLog"
}
if ($VerifyHologram -and !(Select-String -LiteralPath $generatedLog -SimpleMatch 'PLC_HOLOGRAM_VERIFIED' -Quiet)) {
    throw "Hologram verification did not finish. See $generatedLog"
}

$name = 'LandingCountdown'
$content = Join-Path (Split-Path $project) "Content\$name"
$cooked = Join-Path $run 'Cooked'
$cookArgs = $common + @('-run=Cook', '-TargetPlatform=WindowsNoEditor',
    "-CookDir=$content", "-OutputDir=$cooked", '-NoDefaultMaps', '-NoGameAlwaysCook', '-unversioned',
    "-abslog=$(Join-Path $run 'cook-editor.log')")
if ($BuildFixture) { $cookArgs += '-Map=/Game/PodLandingFixture/PLC_TestMap' }
Invoke-LandingBuild $editor 'cook' $cookArgs
$cookedRoot = Join-Path $cooked 'FSD'
# A failed material compile can leave a fallback material in an otherwise valid Pak.
if (Select-String -LiteralPath (Join-Path $run 'cook-editor.log') -SimpleMatch 'Failed to compile Material /Game/LandingCountdown/' -Quiet) {
    throw "A Landing Countdown material failed to compile. See $run\cook-editor.log"
}
# The installable Pak cannot resolve a material shader from the editor project's separate library.
if (Get-ChildItem -LiteralPath (Join-Path $cookedRoot 'Content') -File -Filter 'ShaderArchive-FSD-*.ushaderbytecode') {
    throw 'The cook wrote a shared material shader library. Disable Share Material Shader Code in Config/DefaultGame.ini.'
}
$registry = Join-Path $run 'AssetRegistry.bin'
Invoke-LandingBuild $editor 'registry' ($common + @('-run=LandingAuthor',
    "-RegistryInput=$(Join-Path $cookedRoot 'AssetRegistry.bin')", "-RegistryOutput=$registry",
    "-abslog=$(Join-Path $run 'registry-editor.log')"))

# Exclude the cooked stock-path beacon fixture and all authoring tools.
$files = [ordered]@{ 'AssetRegistry.bin' = $registry }
foreach ($asset in 'InitCave','SG_LandingTrace','BP_LandingMarker','M_LandingHologram','M_AmmoBloomWindow') {
    foreach ($extension in 'uasset','uexp') {
        $relative = "Content/$name/$asset.$extension"
        $files[$relative] = Join-Path $cookedRoot $relative
    }
}
$response = Join-Path $run 'pak-response.txt'
$files.GetEnumerator() | ForEach-Object {
    if (!(Test-Path -LiteralPath $_.Value -PathType Leaf)) { throw "Missing cooked file $($_.Value)" }
    '"{0}" "../../../FSD/{1}"' -f $_.Value, $_.Key
} | Set-Content -LiteralPath $response -Encoding utf8NoBOM
$candidate = Join-Path $run "${name}_P.pak"
Invoke-LandingBuild $unrealPak 'pack' @($candidate, "-Create=$response", '-abslog=NUL')
Invoke-LandingBuild $unrealPak 'verify' @($candidate, '-Verify', '-abslog=NUL')
$verify = Get-Content -LiteralPath (Join-Path $run 'verify.log') -Raw
if ($verify -notmatch "\bhealthy, $($files.Count) files checked\.") {
    throw "Pak verification failed. See $run\verify.log"
}
Invoke-LandingBuild $unrealPak 'list' @($candidate, '-List', '-abslog=NUL')
$listing = Get-Content -LiteralPath (Join-Path $run 'list.log') -Raw
$entries = @([regex]::Matches($listing, '"([^"\r\n]+)" offset: \d+, size: \d+ bytes, sha1: [\da-fA-F]{40}') |
    ForEach-Object { $_.Groups[1].Value })
if ($listing -notmatch '(?m)\bMount point \.\./\.\./\.\./FSD/\r?$' -or
    $entries.Count -ne $files.Count -or (Compare-Object @($files.Keys) $entries -CaseSensitive)) {
    throw "Unexpected Pak mount or contents. See $run\list.log"
}
$pak = Join-Path $dist (Split-Path $candidate -Leaf)
if (!$FixtureHost) {
    Copy-Item -LiteralPath $candidate -Destination $pak -Force
    Get-FileHash -LiteralPath $pak -Algorithm SHA256
    if ($ReleaseVersion) { Write-LandingRelease $pak $ReleaseVersion }
}

if ($BuildFixture) {
    # The test map and trigger actors are mounted only in the isolated Shipping fixture.
    $fixtureRoot = Join-Path $cookedRoot 'Content/PodLandingFixture'
    $fixtures = @(Get-ChildItem -LiteralPath $fixtureRoot -File)
    $fixtureResponse = Join-Path $run 'fixture-response.txt'
    $fixture = Join-Path $run 'PodLandingFixture_P.pak'
    $fixtures | ForEach-Object { '"{0}" "../../../FSD/Content/PodLandingFixture/{1}"' -f $_.FullName, $_.Name } |
        Set-Content -LiteralPath $fixtureResponse -Encoding utf8NoBOM
    Invoke-LandingBuild $unrealPak 'fixture-pack' @($fixture, "-Create=$fixtureResponse", '-abslog=NUL')
    Invoke-LandingBuild $unrealPak 'fixture-verify' @($fixture, '-Verify', '-abslog=NUL')
    Get-FileHash -LiteralPath $fixture -Algorithm SHA256
}
