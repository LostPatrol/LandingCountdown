<!-- User-facing overview and build entry point. -->
# Landing Countdown

Landing Countdown adds a holographic numeral above the destination of falling resupply pods, hacking pods, pumpjacks, and Salvage fuel pods in Deep Rock Galactic. The numeral appears once the pod's descent rate is measurable and disappears on landing. When a stock beacon is present, its projection controls the numeral's rotation and color.

Import the release ZIP through a DRG mod loader that supports `InitCave`, such as MINT. Enable one version in the loader profile. The test build writes `PLC_LandingTrace.sav` in the game's SaveGames directory for timing checks.

Build with Unreal Engine 4.27.2, the engine's supported MSVC toolchain, and PowerShell 7.4 or newer by running `scripts/Build-Pak.ps1`. Pass `-ReleaseVersion 0.2.1` to create the installable ZIP, `-VerifyHologram` to check attachment and tint in the editor, and `-BuildRoot` to put Unreal's intermediate files on a scratch drive. The generator supplies editor fixtures. Use `scripts/Read-LandingTrace.ps1` to read a timing capture.
