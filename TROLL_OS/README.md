# TROLL OS — LilyGO T-Embed CC1101 Plus

Custom PlatformIO firmware project for the LilyGO T-Embed CC1101 Plus (ESP32-S3, ST7789 170x320, 16 MB flash). Pin definitions are based on the BMoceli Launcher `boards/lilygo-t-embed-cc1101` board configuration.

## Features in this source build
- Main sections: USB Playground, BLE Playground, Activity Log, Card Manager, Settings.
- Rotary encoder navigation and select/back buttons.
- Four themes (dark terminal, cyber neon, minimal, retro) and four accent colors.
- First-boot four-digit PIN setup and session-based Advanced Mode.
- Passive BLE advertisement discovery (names when broadcast and RSSI); no connections, pairing, advertising, or interference.
- SD card browser rooted at `/TROLL`, remembers last folder.
- Card Manager: browse, search, create folders, view file sizes and SD storage totals.
- Activity log at `/TROLL_OS/Logs/activity.txt`, with export and clear options.
- Brightness control and saved preferences.
- Harmless on-device terminal animation; no USB HID keystrokes or host commands.

## Known limitations / safety
- This project has not been compiled or tested on the physical device in this environment. Do not flash it until it compiles and the display, controls, SD and power behavior have been checked on hardware.
- Battery percentage and date/time are not yet integrated. The T-Embed CC1101 board's BQ27220 gauge needs a validated driver; this build does not guess battery readings.
- File modification timestamps are not shown because the current FAT/SD implementation does not retrieve them.
- File rename/delete and arbitrary script execution are intentionally not enabled. USB demos are on-device simulations only; SD text files can be browsed and previewed but are never executed.
- Advanced Mode unlocks additional diagnostics/settings in this build; it does not disable the safe behavior limits.

## Build
1. Install VS Code and the PlatformIO IDE extension (or PlatformIO Core).
2. Open this project folder in PlatformIO.
3. Select environment `t-embed-cc1101` and run **Build**.
4. Expected output after a successful build: `.pio/build/t-embed-cc1101/firmware.bin`.
5. Keep a known-good BMoceli Launcher/Bruce recovery route available. Install as a separate Launcher app slot only after verifying the binary and board behavior.

## SD card layout
```text
/TROLL/
/TROLL_OS/Logs/activity.txt
/TROLL_OS/Logs/activity_export.txt
```

## Optional cloud build
The included `.github/workflows/build.yml` builds the firmware on GitHub Actions after this project is pushed to a GitHub repository. Open the repository's **Actions** tab, run **Build TROLL OS**, and download the `TROLL-OS-T-Embed-CC1101` artifact if the workflow succeeds. A successful cloud build is still not a substitute for testing on the physical board.
