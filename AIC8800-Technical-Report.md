# AIC8800 WiFi/Bluetooth: repair report

**Tested system:** Arch Linux 7.2.6-arch2-1, AIC8800D80 PCIe WiFi + USB Bluetooth, NetworkManager, PipeWire and WirePlumber. **Outcome:** WiFi reconnects after suspend; Bluetooth audio and automatic headphone reconnection work on the tested setup.

## 1. Linux 7.x compatibility

The older vendor driver needed kernel compatibility work before use on this system. Kernel-facing interfaces were adapted, including cfg80211 callback signatures and wireless connection reporting, with version checks around changed APIs. The working driver builds and operates on the tested Linux 7.2.6 kernel; this is not a claim of support for every 7.x release or every AIC card.

**Comparison caveat:** the supplied `aic8800_linux_drvier_original` snapshot already contains Linux 7.x branches and timer compatibility changes. Its `rwnx_main.c`, `rwnx_pci.c` and `rwnx_compat.h` match the current files exactly. It is useful for comparing power-management changes, but cannot independently establish which compatibility edits were absent from the untouched vendor distribution.

## 2. WiFi suspend/resume

Restoring PCI registers alone did not recreate a working firmware/host state. Recovery now restores host IPC and performs separate, confirmed firmware commands for stack startup, RF calibration, reset and channel configuration. WiFi operations resume only after these steps succeed.

For a connected station, Debug91 drains TX and closes the interface while firmware is still accessible. After recovery, it reopens the interface through the normal driver lifecycle and NetworkManager reassociates. This restores connectivity; it does not preserve the old association or guarantee uninterrupted TCP sessions.

## 3. Approximately 65-second wake delay

The delay was a USB recovery stall, not a deliberate 65-second sleep. Logs recorded repeated USB descriptor timeouts (`-110`) and device resume durations around **65.4 seconds**. Isolation tests implicated resetting the shared firmware during PCI resume while the Bluetooth USB function was still transitioning.

The fix separates firmware upload from reset. PCI resume completes first; a delayed worker waits for a stable USB **a69c:8d84** state, then resets firmware once. USB can subsequently enumerate as runtime device **a69c:8d85**. The fixed tests reported roughly **two-second wake delays**. Firmware recovery and network/headphone reassociation remain separate steps.

## 4. Bluetooth recovery and headphone reconnection

Two fixes addressed different failures:

- **Controller recovery:** resume loads the same Bluetooth-enabled FMAC image as fresh probe (`fmacfwbt_8800D80_pcie.bin`) and restores the BT extension patch as well as ADID, patch data and patch table. Together with the deferred reset, this brings back `8d85`, `aic_btusb` and the Bluetooth controller.
- **Headphone reconnect policy:** the Sony WH-1000XM3 remained paired, bonded and trusted, and manual connection played audio correctly. A per-device WirePlumber rule enabling `bluez5.auto-connect = [ a2dp_sink ]` restored automatic reconnection after controller recreation. This was an audio-session configuration fix, requiring no further driver changes.

## 5. Automatic driver loading at boot

During development, `insmod` loaded a local WiFi module for the current boot only. We installed the tested `aic8800D80_fdrv.ko` under `/usr/lib/modules/$(uname -r)/updates/aic8800/`, ran `depmod -a` to index it, and listed the WiFi and Bluetooth modules in `/etc/modules-load.d/aic8800.conf`.

Bluetooth's earlier `make install` already performed equivalent steps: installing `aic_btusb.ko`, running `depmod`, and adding it to `/etc/modules-load.d/aic_bt.conf`. Listing Bluetooth in both files is redundant but does not load it twice.

A normal reboot confirmed both modules loaded without `insmod` or `run.sh`; WiFi connected automatically and passed 2/2 interface-bound pings, and the Bluetooth controller was available. This installation covers the current kernel. DKMS is not configured, so a kernel update requires rebuilding and installing the modules for that kernel.

## 6. Additional reliability work and validation

Firmware-message bounds now include transport framing; oversized requests are rejected rather than copied after an assertion. Unavailable PCIe transport returns an error instead of false success. Deferred recovery is cancelled during teardown, and `run.sh` refuses to replace a loaded driver after an earlier unload panic.

**Verified:** three connected WiFi suspend/wake cycles, automatic reassociation, IPv4 and interface-bound ping with 3/3 replies per reported test; Bluetooth controller recovery; headphone automatic reconnection and audio routing. **Not verified:** active-traffic suspend, hot module unload, AP/P2P or multiple active interfaces. No additional tests are needed for the completed scope.

## Evidence

- Delay isolation: repository logs `delay_debug/debug3-journal.log`, `debug5-journal.log`, `debug6-journal.log`, `debug7-journal.log` and `debug11-B-kernel.log`.
- [Debug91 implementation](https://github.com/stevenjoe0906/WiFi_Bluetooth_Debug/commit/4491b5720368b7a6e739bff828a72ffefabda50c).
- [Three-cycle WiFi evidence](https://github.com/stevenjoe0906/WiFi_Bluetooth_Debug/commit/9e99f923ef037b00617f9363c8d437f0f276ef94).
- [Bluetooth diagnosis](https://github.com/stevenjoe0906/WiFi_Bluetooth_Debug/commit/176a109fbe2e50b6690aa57f2e2cbe6e18d4dcb7) and [automatic reconnect result](https://github.com/stevenjoe0906/WiFi_Bluetooth_Debug/commit/0dd8b12ddd4914e60110c69dc528e4533004b038).
- [WirePlumber Bluetooth configuration](https://pipewire.pages.freedesktop.org/wireplumber/daemon/configuration/bluetooth.html).
