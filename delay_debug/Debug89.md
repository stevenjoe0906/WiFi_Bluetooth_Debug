# Debug89: deferred WiFi recovery with the interface down

Preserves Debug88 automatic Bluetooth recovery. After its firmware reset returns,
restore host IPC buffers with aicwf_sw_resume(), submit the cached firmware
restore request with no active VIF, wait the existing vendor 200 ms settling
interval, clear pci_suspending, and permit normal WiFi operations.

This stage requires all VIFs down, no pending TX data, and an empty command queue.
It refuses recovery with -EBUSY if those conditions do not hold. It does not
restore a WiFi connection that was active before suspend.

IRQ delivery is disabled and tasklets drained while IPC buffers are republished.
The extra IRQ disable is balanced on both the success and failure paths. VIF
state is protected by RTNL during this down-interface recovery. No firmware
reload or additional reset occurs in the WiFi stage.

The vendor restore request is sent without waiting for a confirmation. ret=0
means submission, not verified firmware readiness: scan/connect/traffic tests
determine success.

## Ordered test (continue on this boot)

1. Disconnect the Bluetooth headphones before replacing the module. Pull dev
   and rebuild against the running kernel:
```bash
bluetoothctl disconnect 38:18:4C:4B:E2:E2
cd ~/dev/WiFi_Bluetooth_Debug
git pull --ff-only origin dev
cd aic8800_linux_drvier/drivers
make clean
make -j"$(nproc)" KDIR="/usr/lib/modules/$(uname -r)/build"
cd ../../scripts
./run.sh
```

2. Keep WiFi unmanaged and down. Keep Ethernet connected for netconsole:
```bash
sudo nmcli device set wlp5s0 managed no
sudo ip link set wlp5s0 down
ip link show wlp5s0
bluetoothctl list
sudo systemctl suspend
```

3. Wake, wait five seconds, then inspect the markers and Bluetooth:
```bash
sudo journalctl -k -b --no-pager | grep -E 'AICPM DEBUG(88|89)|Bluetooth: hci|WARNING:|BUG:|Oops:'
lsusb | grep -i a69c
bluetoothctl list
```
Require DEBUG89 deferred WiFi restore EXIT ret=0 before proceeding.
If recovery is skipped or errors appear, stop and save the kernel journal.

4. Bring the unmanaged interface up and scan:
```bash
sudo ip link set wlp5s0 up
sudo iw dev wlp5s0 scan > ~/dev/WiFi_Bluetooth_Debug/delay_debug/debug89-scan.log
```

5. If scan succeeds, enable management and connect to your saved WiFi profile:
```bash
sudo nmcli device set wlp5s0 managed yes
nmcli device connect wlp5s0
nmcli device status
ip -4 address show dev wlp5s0
ping -I wlp5s0 -c 3 -W 3 1.1.1.1
bluetoothctl connect 38:18:4C:4B:E2:E2
bluetoothctl info 38:18:4C:4B:E2:E2
```
If NetworkManager has no suitable saved profile, select an SSID with
`nmcli device wifi list ifname wlp5s0`, then use
`nmcli --ask device wifi connect 'YOUR_SSID' ifname wlp5s0`.
Verify headphone audio manually.

6. Save and push the journal and scan file (if created):
```bash
cd ~/dev/WiFi_Bluetooth_Debug
sudo journalctl -k -b --no-pager > delay_debug/debug89-kernel.log
git add delay_debug/debug89-kernel.log
if [ -f delay_debug/debug89-scan.log ]; then git add delay_debug/debug89-scan.log; fi
git commit -m "Debug89 deferred WiFi scan and connection test"
git push origin dev
git rev-parse HEAD
```

Do not perform another suspend while WiFi is up in this stage. Bring WiFi down
and unmanaged first if another Debug89 cycle is needed. No cold reboot is
required for installing or testing this change when the current host is healthy.

## Validation

Source review and git diff --check passed. Kernel headers and hardware are
unavailable in the authoring environment; compilation and runtime behavior
require verification on the Arch host.
