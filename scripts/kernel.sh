# Set kernel parameters for debugging suspend/resume issues 

echo devices | sudo tee /sys/power/pm_test
echo 1 | sudo tee /sys/power/pm_debug_messages
echo 1 | sudo tee /sys/power/pm_print_times
echo 1 | sudo tee /proc/sys/kernel/sysrq
