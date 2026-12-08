<!-- User-facing overview and build entry point. -->
# Landing Countdown

![Resupply beacon with a legible landing countdown above the hologram](docs/media/landing-countdown-cover.png)

Landing Countdown adds a holographic numeral above the landing beacon of incoming pods in Deep Rock Galactic. The numeral appears once the pod's descent rate is measurable and follows the stock projection's rotation and color until landing.

It covers resupply pods, hacking pods, pumpjacks, Salvage fuel pods, Resonance Scanner pods, late-join personal drop pods, Lift Rocket pods, Rock Crackers, both Cleansing Pod variants, the Core Stone sample extraction pod, the Tritilyte Nanite Bomb Dispenser, and the Deep Dive Morkite Extraction Pod.

## Countdown previews

![Animated gallery of twelve landing countdowns](docs/media/landing-countdown-gallery.gif)

Import the release ZIP through a DRG mod loader that supports `InitCave`, such as MINT. Enable one version in the loader profile. The mod writes `PLC_LandingTrace.sav` in the game's SaveGames directory for timing checks.

Build with Unreal Engine 4.27.2, the engine's supported MSVC toolchain, and PowerShell 7.4 or newer by running `scripts/Build-Pak.ps1`. Pass `-ReleaseVersion 1.2.0` to create the installable ZIP, `-VerifyHologram` to check attachment, tint, and fuel label placement in the editor, and `-BuildRoot` to put Unreal's intermediate files on a scratch drive. The generator supplies editor fixtures. Use `scripts/Read-LandingTrace.ps1` to read a timing capture.
