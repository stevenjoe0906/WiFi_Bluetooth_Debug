# Check the status of various kernel modules and system parameters

lsmod | grep -E '^(aic8800D80_fdrv|aic_btusb|nvidia)'

lspci -nnk -s 05:00.0

ip link show wlp5s0

cat /sys/module/printk/parameters/console_suspend
cat /sys/power/pm_test
cat /sys/power/pm_debug_messages
cat /sys/power/pm_print_times
cat /proc/sys/kernel/sysrq

echo '<6>NETCONSOLE_INFO_TEST' | sudo tee /dev/kmsg

echo '<0>NETCONSOLE_EMERG_TEST' | sudo tee /dev/kmsg
