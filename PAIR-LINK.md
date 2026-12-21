# Pair Link 1.2.2

Pair Link presents the two Joy-Cons to games as one pair. The left connects by Bluetooth. The right stays on its working rail, and the helper forwards its buttons and stick to a virtual right Joy-Con. Both can remain clicked into the console.

## Start a session

1. Click both Joy-Cons into the console and switch off any other controllers. After upgrading from 1.1.0, stop the old running session once before you start the new one.
2. Open **Album → Pair Link**. Press a direction on the left. When the left shows a player number and the right shows Handheld, tap **Start link**.
3. If the app offers **Join pair**, tap it once. Look for the same player number on both cards.
4. Release the shoulder buttons, then hold **L + R** together until **Player controls verified** appears. Tap **Exit** and open or resume the game.

## Switch between attached and wireless play

Slide off the right Joy-Con. Pair Link releases all forwarded buttons, removes its virtual right controller and waits. Press A if the real right needs waking. The two real Joy-Cons can now play wirelessly. You can detach the left too.

Click the right Joy-Con back in and leave the left awake. Pair Link looks for the same two inputs for about 0.4 seconds, then creates a new virtual right and resumes forwarding. If the Switch asks for a grip, press L and R together. If the game still assigns different player numbers, open Pair Link and tap **Join pair** if offered.

## Sleep and wake

Leave **Link On** and tap **Exit** to keep the session active. After waking the console, press a direction on the left Joy-Con if it is asleep. With the right attached, Pair Link resumes forwarding once both sides reconnect. If the right is still detached, the real wireless pair remains in use.

Eight seconds without the left Joy-Con puts the helper into standby. It releases the virtual controller and checks for the left four times per second. It can wait indefinitely. It also retries short controller service interruptions, up to 20 consecutive failed reads. A full restart, an unexpected extra controller or a persistent service failure can end the session. Open Pair Link and check the Link indicator if controls do not return.

## Stop a session

Open Pair Link and tap **Stop link**. Slide off the right Joy-Con within 15 seconds and keep it detached until **Pair Link stopped** appears. If the right is already off, leave it off for the check. The launcher waits for one full second of detached readings, rechecks the running helper and confirms its exit. You can tap **Cancel** before it sends the request. When **Link Off** appears, reattaching the right or waking the console will leave the session off. Tap **Start link** to resume.

The original **Minus + L + ZL** shortcut on the left remains available. Hold all three buttons for about two seconds. Sleeping the left alone now puts the session in standby.

## HOME icon

The owner confirmed that the named **Pair Link** icon appeared on HOME and launched version 1.2.2 after a fresh install. Open that icon to reach the controller screen. Keep the launcher at `/switch/PairLink.nro` so the shortcut can find it.

In Pair Link, tap **HOME tile** at the top to check the expected shortcut. **Check again** repeats the check. **Back** returns to the controller view. The check looks up the expected ID, counts its content records and reads the label if available. It cannot install or delete a title. An error or missing label is inconclusive. Leave any unidentified software alone.

The launcher embeds a 256 × 256 icon with the name **Pair Link**. The separate HOME shortcut points to `/switch/PairLink.nro`. For this exact path with no extra arguments, Sphaira 1.0.0 generates the shortcut ID `05815FE720A7C000`. A blank label or a size of 0.0 alone cannot identify it. The [Sphaira launcher](https://github.com/NaGaa95/sphaira/blob/1.0.0/sphaira/source/app.cpp#L1004-L1009) normalizes the path and converts the artwork before [assigning the shortcut ID](https://github.com/NaGaa95/sphaira/blob/1.0.0/sphaira/source/owo.cpp#L861-L872).

During the first attempt to replace the existing HOME tile, the console logged a crash in the HOME process `qlaunch` (`0100000000001000`, error `2162-0002`). The report did not identify the cause. Both Pair Link files on the SD card remained intact. Version 1.2.1 adopted the original working icon's JFIF settings for the new artwork. After removing the broken shortcut and confirming its absence, the owner used **Album → Homebrew → Pair Link → X → Install Forwarder** on version 1.2.2. That fresh install worked. The successful test does not establish which change resolved the problem. Album remains available as a second way to open Pair Link.

## Console test

The console reported **Shortcut label unavailable** with error `0x00006410` for the expected ID. This branch requires an exact record match and a positive content count. The control data read failed. The result confirms that a registered shortcut lacks readable control data. It does not identify the original crash cause. The owner reported removing the broken shortcut manually. No automatic removal was added.

For manual verification in Sphaira 1.0.0, open Album and press **Minus → Games**, or use **Y → Menus → Games**. The [Games menu](https://github.com/NaGaa95/sphaira/blob/1.0.0/sphaira/source/ui/menus/game_menu.cpp#L556-L567) displays the selected title ID. Verify the entire ID before acting on a tile. Keep the Pair Link entry in Homebrew. After removal, the **HOME tile** check should show **No Pair Link shortcut found**.

The owner confirmed in Zelda that version 1.1.0 switched to the real wireless pair when the right Joy-Con was detached and resumed automatically when it was reattached. Both installed 1.2.2 files matched the release archive byte for byte. The four retired diagnostics and the old Handheld Link helper were absent from the SD card after cleanup.

The owner confirmed **Pair Link stopped** and **Link Off** on version 1.2.0. Both 30-second sleep and wake tests with the Joy-Cons attached succeeded without reopening the app. Version 1.2.1 changed the icon encoding and display version. Version 1.2.2 added the read-only shortcut check, which passed 11 host tests. The controller helper remained byte-for-byte identical across all three versions. Longer sleeps on hardware remain untested.

All 54 simulated helper tests passed, including 15 minutes with both sides missing, 100 consecutive reconnect cycles, delayed wireless reconnection, removal of a virtual controller by the system, transient service failures and the stop shortcut. Separate Stop link tests covered cancellation, connection changes, timing, helper identity and exit confirmation.

## Limits

The helper forwards A, B, X, Y, the right stick and its click, R, ZR and Plus. It does not forward motion data, rumble, NFC, HOME or Capture. The physical rail and charging circuit are unchanged. Charge the left Joy-Con separately if the console does not charge it. Keep the original controllers paired and avoid running two helpers at once.

## Files

The [Pair Link 1.2.2 release](../../releases/tag/v1.2.2) contains the following two files, relative to the SD card root.

- `switch/PairLink.nro`
- `atmosphere/contents/00FF5241494C5047/exefs.nsp`

The helper starts only on request. To uninstall, stop the session and remove only those two files. Leave other Atmosphère folders intact. The launcher attempts to write a numbered PairLink CSV to the switch folder on exit. Only the player check is available to the launcher. The game must be tested separately.

To rebuild from this project directory, run `./build.ps1 -Pair` and `./bridge/build-helper.ps1 -Pair`. Verify the launcher using `python tests/verify_nro.py --pair` and the helper using `python tests/verify_helper.py --pair` in PowerShell.
