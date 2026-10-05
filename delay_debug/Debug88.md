# Debug88: automatic Bluetooth reset after USB resume

Keeps the successful Debug87 firmware sequence: BT extension patch, BT patch
table, Bluetooth FMAC image, and patch_config(). PCI resume still skips the
firmware reset and WiFi recovery.

At PM completion, queue a per-device delayed worker. It checks USB every 250 ms
for a single a69c:8d84 device in USB_STATE_CONFIGURED. Two observations of the
same bus/device number are required before executing pcie_reset_firmware() once.
The USB device lock is released before the firmware reset; no USB pointer is
retained between checks. Multiple matching AIC USB devices cause automatic
recovery to be skipped. This debug experiment assumes one AIC combo card.

After 40 unsuccessful checks (about 10 seconds plus scheduling/lock delays),
the worker logs a timeout and stops. Reset return code alone does not establish
Bluetooth recovery; verify 8d85, aic_btusb, and a controller.

Pending/running work is canceled before a new suspend cycle, before platform
deinitialization, and at PCI removal. Cancellation is outside the reset mutex.
The previous debug85_reset attribute remains available, but do not trigger it
during this experiment: Bluetooth recovery must happen automatically.

## Test

Start with a fresh boot, pull dev, rebuild, and run the existing setup:

```bash
cd ~/dev/WiFi_Bluetooth_Debug
git pull --ff-only origin dev
cd aic8800_linux_drvier/drivers
make clean
make -j"$(nproc)" KDIR="/usr/lib/modules/$(uname -r)/build"
cd ../../scripts
./run.sh
sudo systemctl suspend
```

Wake the host, note the desktop/TTY resume time, and wait five seconds.
Run these checks without writing to debug85_reset:

```bash
lsusb | grep -i a69c
lsusb -t
bluetoothctl list
sudo journalctl -k -b --no-pager | grep -E 'AICPM DEBUG(85|86|87|88)|Bluetooth: hci'
sudo journalctl -k -b --no-pager > ~/dev/WiFi_Bluetooth_Debug/delay_debug/debug88-kernel.log
```

Expected markers:

- DEBUG87: BT extension patch load ret=0
- DEBUG86: uploading FMAC fmacfwbt_8800D80_pcie.bin
- DEBUG88: automatic recovery queued; waiting for USB 8d84
- DEBUG88: stable USB 8d84; automatic firmware reset ENTER
- DEBUG88: automatic firmware reset EXIT ret=0

Success requires automatic transition to 8d85, aic_btusb binding, a controller
in bluetoothctl list, and no HCI Reset timeout. WiFi remains unrecovered.
Record the log even if automatic recovery fails; do not mix a manual reset or
driver reload into this run.

## Validation

Source review and git diff --check performed. No kernel build headers or
AIC8800 hardware are available in the authoring environment. Compilation and
automatic recovery/cancellation behavior must be verified on the Arch host.
