# Handheld Link 1.0.0

Use **Album → Handheld Link** for the manual workaround. Leave both Joy-Cons fully seated. The left Joy-Con must already be paired wirelessly and have battery power. The right Joy-Con uses its working rail.

1. Wake the left Joy-Con with a direction button. Leave other controllers disconnected.
2. Tap **Start link**. Wait until both cards say **Handheld**.
3. Release L and R, then hold them together for two seconds. Tap **Exit**. Return to HOME and try the left stick and A.
4. To stop, detach the right Joy-Con. A second stop control is to hold **Minus + L + ZL** for about two seconds. Start the link again after a restart or a lost connection.

The helper forwards the left stick, stick click, directions, Minus, L and ZL. It does not emulate motion sensors, rumble, or charging. The left controller still needs a working charger. The helper exits if an input disappears, the controller identities change, or another controller enters the session.

## Backup

`submission/Handheld-Link-1.0.0.zip` contains the two files below. The SD card uses the same relative paths. The helper loads on demand. The archive has no boot flag.

- `switch/HandheldLink.nro`
- `atmosphere/contents/00FF5241494C4247/exefs.nsp`

To remove the workaround, stop it first and remove only these two files. Preserve the other contents of the switch and atmosphere folders. A short numbered `HandheldLink-###.txt` file records launcher status in the switch folder on exit.

## Development notes

Run `./build.ps1 -Launcher` and `./bridge/build-helper.ps1` from this directory in PowerShell. The local toolchain lives under `build/opt/devkitpro`. Use `python tests/verify_nro.py --launcher` and `python tests/verify_helper.py` to verify the packages.

Rail Check, Rail Trace and Rail Bridge are earlier diagnostics. The Rail Bridge trial runs for 45 seconds. Rail Trace 1.1.0 reversed the two physical connection labels. The corrected file is `data/RailTrace-001-corrected.csv`. It changes only those two label columns. The original is preserved under `build/switch-readback`. Rail Trace 1.1.1 distinguishes the [UniquePad interface](https://switchbrew.org/wiki/HID_services#UniquePadInterface) from the [Npad interface](https://switchbrew.org/wiki/HID_services#NpadInterfaceType).
