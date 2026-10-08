# WiFi and Bluetooth command-line manual

For Steven's Arch Linux setup: AIC8800D80, NetworkManager, BlueZ, PipeWire and WirePlumber. No GUI is required. Commands below are independent operations unless a section explicitly gives an ordered procedure.

## Your device names

| Item | Value |
| --- | --- |
| WiFi interface | `wlp5s0` |
| Saved WiFi profile | `WiFi-Home` |
| Ethernet interface | `enp0s31f6` |
| PCI WiFi device | `0000:05:00.0` |
| Headphones | Sony WH-1000XM3 |
| Headphone address | `38:18:4C:4B:E2:E2` |

Set these variables in each new terminal where you use them:

```bash
WIFI_IF=wlp5s0
WIFI_PROFILE=WiFi-Home
BT_DEVICE=38:18:4C:4B:E2:E2
```

Run `wpctl`, `pactl` and `systemctl --user` as your normal desktop user, without sudo.

## WiFi: status and connections

Check service, devices, saved profiles and IPv4:

```bash
systemctl is-active NetworkManager
nmcli device status
nmcli connection show
ip -4 addr show dev "$WIFI_IF"
```

If the debug script left WiFi unmanaged, return it to NetworkManager:

```bash
sudo nmcli device set "$WIFI_IF" managed yes
```

Reconnect the saved profile. The profile name may differ from its SSID:

```bash
sudo nmcli --ask connection up id "$WIFI_PROFILE" ifname "$WIFI_IF"
```

For a new network, list nearby networks, enter its SSID, and let nmcli prompt for the password:

```bash
nmcli device wifi list ifname "$WIFI_IF" --rescan yes
read -r -p 'WiFi SSID: ' WIFI_SSID
sudo nmcli --ask device wifi connect "$WIFI_SSID" ifname "$WIFI_IF"
```

This creates or activates a profile. Use `nmcli connection show` to find its name. Avoid placing passwords directly in shell commands. Scan output contains nearby SSIDs; keep it private.

Manage the saved profile:

```bash
# Enable automatic connection
sudo nmcli connection modify "$WIFI_PROFILE" connection.autoconnect yes

# Disconnect this WiFi interface
sudo nmcli device disconnect "$WIFI_IF"

# Reconnect explicitly
sudo nmcli --ask connection up id "$WIFI_PROFILE" ifname "$WIFI_IF"

# Disable future automatic connection for this profile
sudo nmcli connection modify "$WIFI_PROFILE" connection.autoconnect no
```

Turn WiFi radio off/on only when wanted; this affects all WiFi interfaces:

```bash
nmcli radio wifi off
nmcli radio wifi on
```

Forget a saved profile only when you intend to remove its configuration and stored credentials:

```bash
sudo nmcli connection delete id "$WIFI_PROFILE"
```

## WiFi: temporarily disconnect and reconnect

Disconnect WiFi for the current session without deleting its saved profile:

```bash
sudo nmcli device disconnect wlp5s0
```

NetworkManager blocks automatic reconnection on this device until explicitly re-enabled. Ethernet carries traffic if its connection and default route remain available. This is a temporary device state; do not rely on it surviving a reboot.

Reconnect the saved WiFi profile:

```bash
sudo nmcli --ask connection up id "WiFi-Home" ifname wlp5s0
nmcli device status
ip route get 1.1.1.1
```

Reconnecting WiFi does not itself guarantee that traffic switches to it. See the route priorities and connectivity-check fix below.

## WiFi: verify traffic without disconnecting Ethernet

```bash
ip -4 addr show dev "$WIFI_IF"
ping -I "$WIFI_IF" -c 3 -W 3 1.1.1.1
ip route show default
```

The interface-bound ping checks WiFi even when Ethernet has the preferred default route. It tests IP reachability, not DNS. `UP` without `LOWER_UP` or IPv4 is not proof of a working connection.

## Switch between Ethernet and WiFi

Both connections can be active at once. Normal traffic follows routing rules; being connected to WiFi does not mean it is the preferred Internet route. Use the procedures below from your local terminal. Disconnecting Ethernet also stops wired netconsole and any connection that depends on it.

### Use WiFi only

First activate WiFi and verify it works:

```bash
sudo nmcli device set wlp5s0 managed yes
sudo nmcli --ask connection up id "WiFi-Home" ifname wlp5s0
ping -I wlp5s0 -c 3 -W 3 1.1.1.1
```

Stop if activation or ping fails. Once WiFi works, disconnect Ethernet:

```bash
sudo nmcli device disconnect enp0s31f6
nmcli device status
ip route get 1.1.1.1
ip -6 route show default
```

Expect Ethernet to be disconnected and WiFi connected. With no VPN or other routing override, the IPv4 route lookup should show `dev wlp5s0`. This deactivates the Ethernet connection without deleting its saved profile or requiring you to unplug the cable. NetworkManager prevents automatic activation on that device until it is explicitly re-enabled; do not rely on this runtime choice surviving a reboot.

### Use Ethernet only

First activate and verify Ethernet:

```bash
sudo nmcli connection up id "Wired connection 1" ifname enp0s31f6
ping -I enp0s31f6 -c 3 -W 3 1.1.1.1
```

Stop if activation or ping fails. Then disconnect WiFi:

```bash
sudo nmcli device disconnect wlp5s0
nmcli device status
ip route get 1.1.1.1
```

Expect `dev enp0s31f6` in the IPv4 route lookup unless another routing policy overrides it. WiFi's saved profile remains available.

### Restore both connections

```bash
sudo nmcli connection up id "Wired connection 1" ifname enp0s31f6
sudo nmcli --ask connection up id "WiFi-Home" ifname wlp5s0
nmcli device status
```

To restore only Ethernet while keeping the current WiFi connection, run just the first command. Substitute the actual wired profile name from `nmcli connection show` if it differs.

### Prefer WiFi while keeping Ethernet for Wake-on-LAN

Keep both connections active and the Ethernet cable plugged in. Set WiFi's route metric lower than Ethernet's to prefer WiFi for ordinary Internet traffic:

```bash
sudo nmcli connection modify "WiFi-Home" \
  ipv4.route-metric 100 ipv6.route-metric 100
sudo nmcli connection modify "Wired connection 1" \
  ipv4.route-metric 600 ipv6.route-metric 600
sudo nmcli device reapply wlp5s0
sudo nmcli device reapply enp0s31f6
```

These profile settings persist across reboot. `device reapply` updates active connections; if a device is disconnected, activate its saved profile using the commands in the preceding section. If reapply fails, reactivate that profile; doing so may briefly interrupt its traffic.

| Connection | Route metric | Role |
| --- | ---: | --- |
| WiFi | 100 | Preferred Internet route |
| Ethernet | 600 | Fallback route; remains available for Wake-on-LAN |

Route metrics are priority numbers: for equally specific routes in the same routing table, lower wins. They are not speeds, percentages or delays. The values are arbitrary; `100` and `200` would also establish the same preference. If WiFi disconnects, Ethernet's default route remains available. A WiFi connection that stays active but loses Internet access does not necessarily trigger fallback.

Verify the selected IPv4 route and available IPv6 default routes:

```bash
ip route get 1.1.1.1
ip -6 route show default
nmcli device status
```

Expect `dev wlp5s0` in the IPv4 lookup when both connections supply comparable default routes. If both supply IPv6 default routes, WiFi should have the lower metric. If only Ethernet supplies IPv6 connectivity, IPv6 traffic may still use Ethernet. VPNs, policy routing and more specific routes can override this default preference.

This does not enable Wake-on-LAN by itself. Keep the previously configured Ethernet magic-packet wake setting enabled; no Ethernet down/up step is needed around suspend. Do not use the WiFi-only disconnect procedure when you want to keep Ethernet available for wake packets.

To return to NetworkManager's automatic route metrics:

```bash
sudo nmcli connection modify "WiFi-Home" \
  ipv4.route-metric -1 ipv6.route-metric -1
sudo nmcli connection modify "Wired connection 1" \
  ipv4.route-metric -1 ipv6.route-metric -1
sudo nmcli device reapply wlp5s0
sudo nmcli device reapply enp0s31f6
```

### WiFi works but Ethernet remains the default: connectivity-check penalty

On this setup, WiFi passed 3/3 interface-bound pings, but its IPv4 default route had metric `20100` while Ethernet had `600`. NetworkManager adds a `+20000` penalty when its connectivity check does not detect Internet access: WiFi's configured `100` became `20100`, so Ethernet won. Successful pings do not guarantee that the separate connectivity-check endpoint succeeds. The exact reason the check failed was not established.

Inspect the actual routes rather than only the saved profile metrics:

```bash
ip -4 route show default
ip route get 1.1.1.1
ip -6 route show default
ping -I wlp5s0 -c 3 -W 3 1.1.1.1
```

**Tested fix:** disable NetworkManager's connectivity check so the configured route priorities control selection:

```bash
sudo mkdir -p /etc/NetworkManager/conf.d
printf '[connectivity]\nenabled=false\n' \
  | sudo tee /etc/NetworkManager/conf.d/90-disable-connectivity-check.conf
sudo nmcli general reload
```

Keep WiFi's IPv4/IPv6 metrics at `100` and Ethernet's at `600`, as configured above. Verify:

```bash
ip -4 route show default
ip route get 1.1.1.1
ip -6 route show default
```

Expect WiFi's IPv4 metric to be `100` and the lookup to show `dev wlp5s0`. This fix was confirmed working. It persists across reboot, keeps Ethernet active for Wake-on-LAN, and preserves fallback when WiFi disconnects and its routes are removed. NetworkManager will no longer use Internet connectivity or captive-portal checks to adjust priorities; an active connection that loses Internet access may remain preferred.

During diagnosis, an extra static default route was added. It did not bypass the penalty and is unnecessary once the DHCP default route is present. **Only if you added that exact route**, remove it:

```bash
sudo nmcli connection modify "WiFi-Home" \
  -ipv4.routes "0.0.0.0/0 192.168.50.1 100"
sudo nmcli device reapply wlp5s0
```

Do not set `ipv4.gateway` alone on this DHCP-only profile: NetworkManager rejected it because no static address was configured. Keep `ipv4.method auto`.

To undo the connectivity-check change:

```bash
sudo rm /etc/NetworkManager/conf.d/90-disable-connectivity-check.conf
sudo nmcli general reload
```

### Enable Wake-on-LAN through Ethernet

Your phone can send a magic packet over home WiFi to the computer's wired Ethernet adapter. Keep the computer's Ethernet cable connected and its Ethernet connection active. WiFi can remain the preferred Internet connection using the metrics above.

First check hardware support:

```bash
sudo ethtool enp0s31f6 | grep -E 'Supports Wake-on|Wake-on'
```

`Supports Wake-on` must include `g`, meaning magic-packet wake. Stop if it does not, or if the command fails. If `ethtool` is missing, install the `ethtool` package using your normal Arch package-management procedure.

Save the wake setting in the Ethernet profile, activate it, and apply magic-packet wake immediately:

```bash
sudo nmcli connection modify "Wired connection 1" \
  802-3-ethernet.wake-on-lan magic
sudo nmcli connection up id "Wired connection 1" ifname enp0s31f6
sudo ethtool -s enp0s31f6 wol g
sudo ethtool enp0s31f6 | grep -E 'Supports Wake-on|Wake-on'
```

Expect `Wake-on: g`. The NetworkManager profile setting persists for future activations; the `ethtool` command changes the current adapter setting. Verify again after reboot or profile changes if wake stops working. `Wake-on: g` confirms configuration, but successful wake from suspend must still be tested.

Get the Ethernet MAC address and the network broadcast address:

```bash
cat /sys/class/net/enp0s31f6/address
ip -4 addr show dev enp0s31f6
```

Configure a Wake-on-LAN app on your phone:

| App field | Value |
| --- | --- |
| MAC address | Ethernet address printed above; not the WiFi address |
| Destination/broadcast address | Address following `brd` in the Ethernet IPv4 output |
| UDP port | `9` |

Keep the phone on the same home network, rather than mobile data or isolated guest WiFi. Local-network permissions must be allowed if the phone requests them. A router or access point that blocks broadcasts between WiFi and Ethernet can prevent delivery.

Test once:

```bash
sudo systemctl suspend
```

After the computer suspends, send the wake packet from the phone. Once it resumes and networking returns, SSH can connect; SSH itself does not perform this wake operation. If the packet fails to wake it, use a brief power-button press and check the motherboard's UEFI LAN/PCIe wake settings. No cold reboot is needed for the Linux configuration above.

To disable magic-packet wake intentionally:

```bash
sudo nmcli connection modify "Wired connection 1" \
  802-3-ethernet.wake-on-lan 0
sudo ethtool -s enp0s31f6 wol d
```

### Keep Ethernet from automatically connecting after reboot

Optional: disable autoconnect for the saved wired profile, then disconnect it now:

```bash
sudo nmcli connection modify "Wired connection 1" connection.autoconnect no
sudo nmcli device disconnect enp0s31f6
```

This persists for that profile. If you have other Ethernet profiles for this device, they can still autoconnect; review them with `nmcli -f NAME,TYPE,AUTOCONNECT connection show`.

To restore automatic Ethernet connection and connect now:

```bash
sudo nmcli connection modify "Wired connection 1" connection.autoconnect yes
sudo nmcli connection up id "Wired connection 1" ifname enp0s31f6
```

## Bluetooth: daily operation

```bash
systemctl is-active bluetooth
bluetoothctl list
bluetoothctl show
bluetoothctl devices
bluetoothctl info "$BT_DEVICE"
bluetoothctl connect "$BT_DEVICE"
bluetoothctl disconnect "$BT_DEVICE"
```

Power the Bluetooth controller on/off as needed:

```bash
bluetoothctl power on
bluetoothctl power off
```

`Connected: yes` checks the device connection. `Trusted: yes` allows trusted-device behavior; it does not alone guarantee automatic reconnection.

## Bluetooth: pair a new device once

Put the device into pairing mode. Start an interactive session:

```bash
bluetoothctl
```

Inside bluetoothctl, run these commands. Replace `AA:BB:CC:DD:EE:FF` with the address found during scanning. Wait until the device appears before pairing, and answer any confirmation prompt:

```text
power on
agent on
default-agent
pairable on
scan on
pair AA:BB:CC:DD:EE:FF
trust AA:BB:CC:DD:EE:FF
connect AA:BB:CC:DD:EE:FF
scan off
pairable off
quit
```

Use `connect` for an already paired device; do not repeatedly pair it. To intentionally forget a device and its pairing keys:

```bash
bluetoothctl remove "$BT_DEVICE"
```

## Audio: choose output and control volume

```bash
wpctl status
```

Under **Audio → Sinks**, find the current headphone sink ID. IDs change after reconnect or restart. Enter that ID, then select it:

```bash
read -r -p 'Headphone sink ID: ' AUDIO_SINK_ID
wpctl set-default "$AUDIO_SINK_ID"
wpctl set-volume @DEFAULT_SINK@ 25%
wpctl set-mute @DEFAULT_SINK@ 0
```

Other useful controls:

```bash
wpctl get-volume @DEFAULT_SINK@
wpctl set-volume @DEFAULT_SINK@ 5%+
wpctl set-volume @DEFAULT_SINK@ 5%-
wpctl set-mute @DEFAULT_SINK@ toggle
```

To return to speakers, use their current sink ID with `wpctl set-default`. The default selection is remembered. Existing application streams may retain their own routing; if one stays on the wrong output, inspect and move that stream:

```bash
pactl list short sinks
pactl list short sink-inputs
read -r -p 'Application sink-input ID: ' AUDIO_STREAM_ID
read -r -p 'Destination sink name: ' AUDIO_SINK_NAME
pactl move-sink-input "$AUDIO_STREAM_ID" "$AUDIO_SINK_NAME"
```

Choose IDs/names from the current lists. `pactl` works through the existing pipewire-pulse service.

## Headphones: automatic reconnection after wake

Your tested fix is already installed at:

`~/.config/wireplumber/wireplumber.conf.d/90-sony-autoconnect.conf`

Keep it. To recreate it only if missing, use:

```bash
mkdir -p ~/.config/wireplumber/wireplumber.conf.d
cat > ~/.config/wireplumber/wireplumber.conf.d/90-sony-autoconnect.conf <<'EOF'
monitor.bluez.rules = [
  {
    matches = [
      { device.name = "bluez_card.38_18_4C_4B_E2_E2" }
    ]
    actions = {
      update-props = {
        bluez5.auto-connect = [ a2dp_sink ]
      }
    }
  }
]
EOF
systemctl --user restart wireplumber
systemctl --user is-active wireplumber
```

Restarting WirePlumber briefly interrupts audio. This rule requests automatic playback-profile connection for this headphone; it does not configure automatic microphone-profile reconnection.

## Suspend and troubleshooting

Normal sleep:

```bash
sudo systemctl suspend
```

After wake, allow recovery and reassociation to finish. WiFi and the headphones should reconnect automatically on the tested setup. No manual firmware-reset command is needed.

If something fails, collect state before restarting services:

```bash
nmcli device status
rfkill list
lspci -nnk -s 05:00.0
lsusb | grep -i a69c
bluetoothctl show
bluetoothctl info "$BT_DEVICE"
wpctl status
sudo journalctl -k -b -n 150 --no-pager
sudo journalctl -b -u bluetooth -n 80 --no-pager
journalctl --user -b -u wireplumber -n 80 --no-pager
```

| Symptom | Next action |
| --- | --- |
| WiFi says unmanaged | Set `managed yes`, then activate the saved profile. |
| WiFi is connected but ordinary traffic uses Ethernet | Inspect actual default routes and metrics; see the connectivity-check penalty fix above. Use `ping -I wlp5s0` to verify WiFi separately. |
| Headphones disconnected, controller powered | Check trust and the auto-connect rule; try `bluetoothctl connect`. |
| Headphones connected but no sound | Check default sink, mute, volume and application routing. |
| USB stays at `a69c:8d84` | Firmware recovery has not reached runtime Bluetooth; collect logs. |
| No WiFi interface or Bluetooth controller | Check driver binding and firmware logs before changing audio settings. |

Automatic WiFi and Bluetooth module loading has been verified after reboot for the installed Linux 7.2.6-arch2-1 kernel. You do not need `insmod` or `run.sh` after normal boot. DKMS is not configured, so kernel updates require rebuilding and installing the modules for the new kernel. `scripts/run.sh` remains a debug setup script: it requires the PCIe module to be absent and deliberately sets WiFi unmanaged. After using it, restore `managed yes` and activate your saved profile. Do not hot-unload the module to bypass its guard; teardown remains unverified.

## References

- [NetworkManager nmcli reference](https://networkmanager.pages.freedesktop.org/NetworkManager/NetworkManager/nmcli.html) and [examples](https://networkmanager.pages.freedesktop.org/NetworkManager/NetworkManager/nmcli-examples.html).
- [NetworkManager connection settings, including route metrics](https://networkmanager.pages.freedesktop.org/NetworkManager/NetworkManager/nm-settings-nmcli.html).
- [NetworkManager configuration: connectivity checking and the +20000 route penalty](https://networkmanager.pages.freedesktop.org/NetworkManager/NetworkManager/NetworkManager.conf.html).
- [ethtool reference, including Wake-on-LAN flags](https://man.archlinux.org/man/ethtool.8.en).
- [BlueZ bluetoothctl reference](https://github.com/bluez/bluez/blob/master/doc/bluetoothctl.rst).
- [WirePlumber wpctl reference](https://pipewire.pages.freedesktop.org/wireplumber/man/wpctl.html) and [Bluetooth configuration](https://pipewire.pages.freedesktop.org/wireplumber/daemon/configuration/bluetooth.html).
