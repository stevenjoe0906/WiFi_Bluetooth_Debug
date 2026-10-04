#!/usr/bin/env bash

# Print and verify the final Debug53 suspend/resume test state.

echo '=== Modules ==='
# lsmod | grep -E '^(aic8800D80_fdrv|aic_btusb|nvidia|netconsole)' || true
lsmod | grep -E '^(aic8800D80_fdrv|aic_btusb|netconsole)' || true

echo
echo '=== AIC8800 PCI device ==='
lspci -nnk -s 05:00.0

echo
echo '=== AIC8800 WiFi interface ==='
ip link show wlp5s0

echo
echo '=== Wired netconsole interface ==='
ip -6 addr show dev enp0s31f6

echo
echo '=== Kernel suspend/debug state ==='
printf 'console_suspend: '
cat /sys/module/printk/parameters/console_suspend
printf 'pm_test: '
cat /sys/power/pm_test
printf 'mem_sleep: '
cat /sys/power/mem_sleep
printf 'pm_debug_messages: '
cat /sys/power/pm_debug_messages
printf 'pm_print_times: '
cat /sys/power/pm_print_times
printf 'sysrq: '
cat /proc/sys/kernel/sysrq

echo
echo '=== Kernel command line ==='
cat /proc/cmdline

echo
echo '=== Netconsole test ==='
echo '<6>NETCONSOLE_INFO_TEST' | sudo tee /dev/kmsg >/dev/null
echo '<0>NETCONSOLE_EMERG_TEST' | sudo tee /dev/kmsg >/dev/null
echo 'Sent NETCONSOLE_INFO_TEST and NETCONSOLE_EMERG_TEST.'
