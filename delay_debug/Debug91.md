# Debug91: connected-at-suspend station close/reopen

Headphone automatic reconnection is deferred. This stage tests WiFi that is
connected when the user requests suspend; the association is deliberately torn
down and NetworkManager must reassociate. It does not preserve firmware keys,
the old AP association, active transfers, or TCP sessions across sleep.

Debug90's individual confirmed stack/RF/channel restore and Debug88 USB recovery
remain unchanged. In PM.prepare, Debug91 accepts at most one up station on the
tested D80 single-BAR card in normal mode. It refuses unsupported active VIFs,
active scans/ROC, unavailable firmware and a busy/crashed command manager.
It stops station TX queues and waits at most 500 ms for outstanding TX.
It retains a netdevice reference and calls the regular dev_close while firmware
and IRQ processing are still live. This clears host VIF-started state through
the normal close lifecycle. It verifies all VIFs are down, command state is
healthy and no TX remains before permitting PCI suspend.

After confirmed Debug90 recovery, the existing delayed worker calls dev_open
under rtnl, using the normal MM_START/MM_ADD_IF flow. It then drops the retained
device reference. A removed netdevice is not reopened. NetworkManager decides
when to associate and obtain IPv4; reopen ret=0 alone is not a connection pass.

If suspend is aborted before the PCI callback blocks firmware access, PM.complete
reopens the saved station on the original firmware. Firmware failure, USB wait
timeout/ambiguity, cancellation and removal release the saved reference without
accessing freed devices; a failed recovery leaves the station down. The manual
debug85_reset endpoint is not part of this test.

NetworkManager may bring the station down before PM.prepare. The marker
"prepare has no up station; using Debug90 path" means the new close/reopen branch
was not exercised. Do not label such a run a pass for that branch. Collect it
as evidence about the normal managed suspend sequence.

## Loading a changed module

The currently loaded Debug90 module cannot become Debug91 by rebuilding its
file. Live unload remains unverified and previously caused a panic with the
older module. Keep run.sh's guard; never use rmmod to work around it.
Build first, then perform one normal reboot to clear the loaded module. A cold
power cycle is not required. Keep Ethernet for netconsole.

1. Pull and build; stop on compilation failure:
   ```bash
   cd ~/dev/WiFi_Bluetooth_Debug
   git pull --ff-only origin dev
   cd aic8800_linux_drvier/drivers
   make clean
   make -j"$(nproc)" KDIR="/usr/lib/modules/$(uname -r)/build"
   ```

2. After successful build, reboot normally:
   ```bash
   sudo systemctl reboot
   ```

3. After login, confirm no PCIe module is loaded:
   ```bash
   lsmod | grep -E 'aic8800D80_fdrv|aic_btusb'
   ```
   If aic8800D80_fdrv appears, stop and report it; do not unload it.

4. Load once and activate the saved profile:
   ```bash
   cd ~/dev/WiFi_Bluetooth_Debug/scripts
   ./run.sh
   sudo nmcli device set wlp5s0 managed yes
   sudo nmcli connection up id "WiFi-Home" ifname wlp5s0
   nmcli device status
   ip -4 addr show dev wlp5s0
   ping -I wlp5s0 -c 3 -W 3 1.1.1.1
   ```
   Require connection, WiFi IPv4 and successful interface-bound ping. Leave
   NetworkManager running and managing WiFi. Stop scans/downloads for this first
   cycle. Do not manually disconnect or bring WiFi down before suspend.

## One connected-at-request suspend cycle

5. Record time and suspend:
   ```bash
   debug91_since=$(date '+%Y-%m-%d %H:%M:%S')
   sudo systemctl suspend
   ```
   Wake after about five seconds. If suspend is refused, stop and collect logs;
   do not immediately issue another suspend.

6. Check recovery, then wait about 15 seconds and inspect association:
   ```bash
   sudo journalctl -k -b --since "$debug91_since" --no-pager | grep -E 'AICPM DEBUG(88|90|91)|WARNING:|BUG:|Oops:|ASSERT_ERR|rejecting|timed-out|refused'
   nmcli device status
   ip -4 addr show dev wlp5s0
   bluetoothctl list
   ```
   Require no driver errors, confirmed configuration, and successful station
   reopen when Debug91 closed a station. Report automatic association separately.
   If WiFi is connected with IPv4, test ping before any manual activation:
   ```bash
   ping -I wlp5s0 -c 3 -W 3 1.1.1.1
   ```
   If restore/reopen passed but WiFi is disconnected, test the saved profile:
   ```bash
   sudo nmcli connection up id "WiFi-Home" ifname wlp5s0
   ip -4 addr show dev wlp5s0
   ping -I wlp5s0 -c 3 -W 3 1.1.1.1
   ```
   Stop dependent steps if activation fails. No headphone reconnection/audio
   testing is required for this stage.

7. Save and push only the kernel log; scans stay private:
   ```bash
   cd ~/dev/WiFi_Bluetooth_Debug
   sudo journalctl -k -b --no-pager > delay_debug/debug24-connected-kernel.log
   git add delay_debug/debug24-connected-kernel.log
   git commit -m "Debug91 connected-at-suspend test"
   git push origin dev
   git rev-parse HEAD
   ```
   Send the command outcomes plus commit. Do not repeat suspend, unload or reload
   until this first cycle is reviewed.

## Validation

Source review checks normal dev_close/dev_open lifecycle, command/TX guards,
rtnl/mutex ordering, abort handling, and retained netdevice ownership. Diff
whitespace and Bash command-block syntax checks are required before publication.
No matching Arch kernel headers are present in the execution workspace, so
compilation and hardware validation remain pending on the host.

