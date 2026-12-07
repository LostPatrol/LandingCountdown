<!-- User-facing overview and build entry point. -->
# Landing Countdown

Landing Countdown adds a timer above the destination of falling resupply pods, hacking pods, pumpjacks, and Salvage fuel cells in Deep Rock Galactic. The display shows `--` while it measures the pod's descent rate and disappears on landing.

Import the release ZIP through a DRG mod loader that supports `InitCave`, such as MINT. For the v0.1.0 test build, remove any earlier `PodLandingCountdown_P.pak` from the loader profile before installing. The build writes `PLC_LandingTrace.sav` in the game's SaveGames directory for timing checks.

Build with Unreal Engine 4.27.2, the engine's supported MSVC toolchain, and PowerShell 7.4 or newer by running `scripts/Build-Pak.ps1`. Pass `-ReleaseVersion 0.1.0` to also create the installable ZIP and `-BuildRoot` to put Unreal's intermediate files on a scratch drive. The generator supplies editor fixtures. The mod refers to stock assets from the installed game when it runs. Use `scripts/Read-LandingTrace.ps1` to read a timing capture.
