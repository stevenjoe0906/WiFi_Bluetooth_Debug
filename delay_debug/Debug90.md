# Debug90: individual confirmed WiFi configuration and earlier teardown

Debug89's MM_SET_RESUME_RESTORE_REQ exceeded the PCIe shared message capacity
in debug17-kernel.log. The assertion only logged; copying continued and returned
zero. Bluetooth returned, but WiFi scan results were not demonstrated.

Debug90 retains Debug88 automatic USB 8d84 recovery and Debug87 firmware
uploads. After republishing host IPC buffers with IRQ processing stopped, it
enables message processing while holding rtnl and requires every VIF to be down.
It sends stack-start, optional TX power settings, RF calibration, MM_RESET,
ME_CONFIG and ME_CHAN_CONFIG separately, matching the core fresh-probe order.
Normal interface-up sends MM_START and adds the interface later. Enabled
configuration requests wait for firmware confirmations. Disabled optional power
settings return without a request and are logged as setup results. On an error,
pci_suspending is restored and the worker logs the failing stage.
This stage does not restore an active WiFi connection or every optional vendor
setting. Scan, association and interface-bound traffic remain required evidence.

The request gateway checks the complete transport length (including its eight
extra framing bytes) before queuing or copying. The PCIe copy routine rejects
oversized messages and the bus does not ring the doorbell on failure. Suspended
or down PCIe requests return an error instead of a false success.

Teardown now marks the PCIe device stopping, stops IRQ delivery, drains tasklets,
frees the IRQ, stops the RX replenishment thread and drains/destroys the command
worker before WiFi/IPC memory is freed. The IRQ handler and IRQ tasklet honor the
stopping flag. RX allocation retries honor stop requests. Removal avoids double
IRQ release and command manager destruction.

## Ordered test on the current boot

Keep wired Ethernet connected for netconsole. No cold reboot is required to
start this test. Do not suspend with WiFi up. If an operation hangs or a check
fails, stop and save the kernel log rather than continuing dependent steps.

1. Pull and build, then load Debug90:
   ```bash
   cd ~/dev/WiFi_Bluetooth_Debug
   git pull --ff-only origin dev
   bluetoothctl disconnect 38:18:4C:4B:E2:E2
   cd aic8800_linux_drvier/drivers
   make clean
   make -j"$(nproc)" KDIR="/usr/lib/modules/$(uname -r)/build"
   cd ../../scripts
   ./run.sh
   ```
   Build must succeed before run.sh. The first unload still executes the old
   module's teardown and may show the known old warning.

2. Reload the newly built module to test its teardown:
   ```bash
   debug90_since=$(date '+%Y-%m-%d %H:%M:%S')
   ./run.sh
   sudo journalctl -k -b --since "$debug90_since" --no-pager > ../delay_debug/debug90-reload-kernel.log
   sudo journalctl -k -b --since "$debug90_since" --no-pager | grep -E 'AICPM DEBUG90|WARNING:|BUG:|Oops:|ASSERT_ERR'
   ```
   Require the Debug90 teardown message and no new warnings/assertions.

3. Leave WiFi down, suspend, then wake after about five seconds:
   ```bash
   sudo nmcli device set wlp5s0 managed no
   sudo ip link set wlp5s0 down
   ip link show wlp5s0
   sudo systemctl suspend
   ```

4. After waking:
   ```bash
   sudo journalctl -k -b --since "$debug90_since" --no-pager | grep -E 'AICPM DEBUG(88|90)|Bluetooth: hci|WARNING:|BUG:|Oops:|ASSERT_ERR|rejecting|timed-out'
   lsusb | grep -i a69c
   bluetoothctl list
   ```
   Require USB8d85, a Bluetooth controller, confirmed configuration restored and
   deferred WiFi restore EXIT ret=0 before continuing.

5. Bring WiFi up and collect a bounded scan:
   ```bash
   sudo ip link set wlp5s0 up
   sudo timeout 30s iw dev wlp5s0 scan > ../delay_debug/debug90-scan.log 2>&1
   debug90_scan_status=$?
   printf 'scan exit=%s\n' "$debug90_scan_status"
   cat ../delay_debug/debug90-scan.log
   ```
   Require real BSS results. Exit124 means timeout. An empty successful scan is
   not a pass for this test.

6. Connect using the saved WiFi profile and test interface-bound traffic:
   ```bash
   sudo nmcli device set wlp5s0 managed yes
   nmcli device connect wlp5s0
   nmcli device status
   ip -4 addr show dev wlp5s0
   ping -I wlp5s0 -c 3 -W 3 1.1.1.1
   bluetoothctl connect 38:18:4C:4B:E2:E2
   ```
   Verify headphone audio too. Keep Ethernet connected. Do not suspend again
   with WiFi connected during this stage.

7. Save/push logs, including when a prior step fails:
   ```bash
   cd ~/dev/WiFi_Bluetooth_Debug
   sudo journalctl -k -b --no-pager > delay_debug/debug90-kernel.log
   git add delay_debug/debug90-*.log
   git commit -m "Debug90 reload and interface-down resume test"
   git push origin dev
   git rev-parse HEAD
   ```

## Validation before hardware testing

Source/diff review and whitespace checks only. The execution workspace has no
matching Arch kernel build tree, so module compilation and runtime behavior must
be checked on the host.
