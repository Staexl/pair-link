# Pair Link

Pair Link is a Nintendo Switch homebrew utility for a console whose left Joy-Con works over Bluetooth but doesn't register on its rail. It pairs the wireless left with input from the attached right Joy-Con. The real wireless pair takes over when you detach the right Joy-Con, and the link resumes after you reattach it or wake the console.

![Pair Link icon](assets/pair-link.jpg)

## Install and run

1. Download `Pair-Link-1.2.2.zip` from [GitHub Releases](../../releases/tag/v1.2.2).
2. Extract the two included files to the root of the microSD card on a Switch already running Atmosphère. Keep the paths from the ZIP.
3. Open **Album → Pair Link** with both Joy-Cons attached and press a direction on the left. Tap **Start link**, then **Join pair** if offered. Hold **L + R** when prompted and tap **Exit** to play.
4. To stop, open Pair Link again, tap **Stop link**, and slide off the right Joy-Con until **Link Off** appears.

To add a HOME shortcut in Sphaira, highlight **Pair Link** in Homebrew and choose **X → Install Forwarder**. A fresh shortcut install was tested with Sphaira 1.0.0. See the [setup and troubleshooting notes](PAIR-LINK.md) for details.

## Build on Windows

Use PowerShell 7, Python with Pillow, and a Windows devkitPro toolchain with libnx and GCC 15 or later. Place the toolchain under `build/opt/devkitpro`.

```powershell
./build.ps1 -Pair
./bridge/build-helper.ps1 -Pair
```

The scripts verify the launcher and helper and place both files under `pair-manual/` with their SD card paths.
