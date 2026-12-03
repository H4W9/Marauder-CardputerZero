# Marauder for Cardputer Zero

Marauder is a keyboard-driven Wi-Fi, Bluetooth, GPS, and wardriving app for the ARM64 Linux-based Cardputer Zero. It is developed by JustCallMeKoko LLC with a C++17/LVGL interface for the 320×170 display.

The [wiki](https://github.com/justcallmekoko/Marauder-CardputerZero/wiki) provides screen-by-screen instructions, screenshots, hardware notes, and troubleshooting.

## Features

### Wi-Fi

- Select an internal or USB adapter and inspect its driver, connection state, supported channels, and monitor-mode capability. Raw 802.11 collection requires monitor mode; the app warns before using an adapter with a live connection or hotspot.
- Discover access points, stations, probe requests, and Wi-Fi Pineapple candidates from raw frames parsed in C++. AP and station details include signal, frame counts, vendor when known, and observed relationship evidence. AP details also interpret advertised security and EAPOL/PMKID sightings. These observations do not prove identity, association, or a usable handshake.
- **Monitor → Raw Frames** shows a live frame feed with channel tuning or optional hopping, frame-type display filters, and an AP/station/probe list builder. **Traffic Graph** shows packet rate and available busy-airtime data for the selected channel; its Adapter source uses interface counters without monitor mode.
- **Monitor → Channel Analyzer** sweeps the selected adapter's supported channels and shows the most recent per-channel packet rate. **Channel Summary** shows cumulative frame, beacon, probe, and data counts. Press `M` to switch views, `Enter` to pause or resume, and `D` to start a fresh sweep. Rates are from time spent tuned to each channel, not simultaneous all-channel reception.
- **Discover → Pwnagotchi** lists matching beacons and their advertised name, version, pwnd count, uptime, and deauth policy. Device actions include an information panel and a name-matched signal view. The beacon MAC is shared, and advertised names and status fields are claims, not proof of device identity. Press `D` to rescan and Space to pause or resume.
- AP and station actions include information, observed clients where available, a channel-pinned traffic filter, passive Fox hunt, and target PCAP recording. On supported screens, `P` starts or stops all-frame Wi-Fi PCAP recording. The status bar distinguishes all-frame, AP, and station recording. Display filters do not change an all-frame PCAP.
- **Deauth** and **Channel Switch** require target selection and confirmation, then use bounded transmission. A successful local send does not establish over-air delivery or client behavior. Features marked **Soon** are unavailable.

### Bluetooth

- Select an internal or USB controller. **Discover** includes Nearby Devices and filtered Find My, iBeacon, Flipper, Flock, Meta, and serial-module views.
- **Monitor → Raw Advertisements** shows received LE advertising reports, available field bytes, RSSI, display filters, and an optional device-list builder. Device actions include information and passive Fox hunt.
- **Monitor → Activity Analyzer** graphs the selected controller's received advertisement reports per second, with a live rate, peak, and most recent device. Press `Enter` to pause or resume and `D` to restart.
- Device-type labels are candidate classifications based on received evidence. Bluetooth PCAP recording and arbitrary Bluetooth packet transmission are not available.

### Location, recordings, and files

- **Location** provides GPS status and track recording, Wi-Fi and Bluetooth Remote ID detection, and an aircraft map. Optional offline map packs can also be used in the wardrive map.
- Wi-Fi Remote ID listens on channel 6 and, when supported by the selected adapter, channel 149. Beacon transmitters on other channels are outside this focused scan; Bluetooth detection runs separately.
- Collection checks for a selected, available radio before starting. Wi-Fi capture requires monitor mode; Bluetooth collection requires a selected, enabled controller. Remote ID and wardriving can continue with one transport after an on-screen warning when the other is unavailable.
- **Wardrive** logs Wi-Fi AP and Bluetooth observations only when a valid GPS fix is held. It offers feed, map, channel-distribution, and radio-block views. Settings control channel dwell, priority channels, whether one or all idle Wi-Fi adapters participate, and up to ten named circular geofences. Open **Location → Wardrive Settings → Geofences** to enter a center and radius or mark the current GPS location. Press **S** while editing latitude or longitude to change its sign. Inside an enabled fence, wardrive logging and unique counts pause; the wardrive header shows the nearest fence and distance to its center in feet or miles. A device seen without a fix or inside a fence can be recorded if it is observed again after collection resumes.
- Save observed inventories as recon sessions. **Device → Files & Storage** can reopen them, import classic Wi-Fi `.pcap` files from USB into read-only AP/station/probe lists, browse and export saved captures, and browse wardrive CSV logs. The importer does not accept PCAPng or Bluetooth captures.
- **Device → Accounts & Uploads** stores WiGLE and WDGWars credentials, checks them, and controls manual wardrive-log uploads. File and batch progress, plus separate service results, appear on screen. **Device → Activity** shows background upload, export, and map-download progress.

**Device → Radio Setup** lists detected Wi-Fi, Bluetooth, and GPS hardware and controls enabled state. Wi-Fi and Bluetooth collection-adapter choices are saved. A remembered monitor-mode preference is reapplied to an idle adapter at launch; the app restores the adapter's original mode on exit. Display settings include brightness, battery icon/percentage choice, idle dimming, and **Censor display**. Censoring masks identifiers and coordinates on screen only: PCAPs and wardrive logs retain their original data.

## Keyboard basics

Use `F`/`X` for up/down and `Z`/`C` for left/right. `Enter` selects and `Esc` goes back; at the launcher, `Esc` asks for confirmation before exit. Menus wrap at their edges. The bottom strip shows screen-specific shortcuts; `I` or the printed **HELP** key opens a scrolling guide on collection screens.

A populated AP, station, probe-request, Pineapple, Bluetooth-device, or Remote ID list opens without starting a new scan. Press `D` there to clear it and start fresh collection. On supported live lists, `S` searches, `O` changes sort order, and `V` saves a recon session. `P` controls Wi-Fi PCAP recording on supported screens. See the [keyboard reference](https://github.com/justcallmekoko/Marauder-CardputerZero/wiki/Keyboard-Reference) for each screen's controls.

## Install and update

Download a successful **arm64-package** artifact from [GitHub Actions](https://github.com/justcallmekoko/Marauder-CardputerZero/actions/workflows/ci.yml). Extract the `Marauder_<version>_rev1_arm64.deb` and adjacent `.sha256` file, compare the package digest with the checksum, and copy the package to the Cardputer using USB or SSH. From the directory containing it, run:

```sh
sudo apt install ./Marauder_*_arm64.deb
```

Open **APPLaunch → Marauder**. The package declares its runtime dependencies so `apt` can install any that are missing. The local user must be in the `sudo` group for the restricted Wi-Fi monitor and passive Bluetooth helpers.

For published releases, open **Device → App Updates**. The screen checks the latest release, shows its notes, and offers a confirmed install when the version is newer. Keep the Cardputer connected to the internet and powered during installation, then exit and reopen Marauder. Press `D` to check again. This uses the versioned ARM64 package attached to a GitHub Release; short-lived CI test artifacts do not appear as updates. If no release is published yet, use the manual package method above. User settings, captures, GPS logs, and maps in the home directory are outside the application package. See the [installation guide](https://github.com/justcallmekoko/Marauder-CardputerZero/wiki/Install-and-Update) for details.

## Build from source

The CMake presets require **CMake 3.31 or newer** and Ninja. For the Linux desktop simulator, install a C++ compiler and the SDL2, PNG, JPEG, FreeType, fmt, and zlib development libraries, then run:

```sh
cmake --preset linux-x86-64
cmake --build --preset linux-x86-64-dbg
ctest --test-dir build/linux-x86-64 -C Debug --output-on-failure
./build/linux-x86-64/Debug/marauder_cardputerzero
```

For an ARM64 Cardputer package, install the `aarch64-linux-gnu` GCC/G++ cross-compilers and run:

```sh
cmake --workflow --preset cp0-cross-package
```

The cross preset downloads and verifies the pinned Cardputer Zero BSP sysroot when absent. The Debian package is written to `dist/`. The [CI workflow](https://github.com/justcallmekoko/Marauder-CardputerZero/blob/main/.github/workflows/ci.yml) shows a working Ubuntu dependency setup.

## Use and license

Use radio tools only on systems and networks you are authorized to test. The source is licensed under [AGPL-3.0](LICENSE); retained template code, the Remote ID adaptation, fonts, and icons carry their own notices in the repository.
