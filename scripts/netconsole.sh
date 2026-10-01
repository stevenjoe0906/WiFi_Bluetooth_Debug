# Set up netconsole to send kernel messages to a remote host

echo N | sudo tee /sys/module/printk/parameters/console_suspend

sudo modprobe netconsole netconsole=@192.168.50.105/enp0s31f6,6666@192.168.50.67/d4:61:9d:1f:8a:24 

sudo dmesg -n 8

echo '<6>NETCONSOLE_INFO_TEST' | sudo tee /dev/kmsg

echo '<0>NETCONSOLE_EMERG_TEST' | sudo tee /dev/kmsg
