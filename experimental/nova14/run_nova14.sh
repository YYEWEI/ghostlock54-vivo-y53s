#!/system/bin/sh
# nova14: staged 5.4 hook set
#   - init tail: execve/execveat + setresuid only (lite=1 skips newfstatat/faccessat)
#   - execve hook: current_is_init() is only evaluated for euid==0
chmod 755 /data/local/tmp/ghostlock54.nova14
/data/local/tmp/ghostlock54.nova14 -s /data/local/tmp/sud -m /data/local/tmp/kernelsu.nova14.ko > /data/local/tmp/nova14.log 2>&1 &
sleep 5
echo "---- id ----"
/data/local/tmp/su2 -c id
echo "---- nova14.log tail ----"
tail -25 /data/local/tmp/nova14.log
echo "---- ksu-progress ----"
cat /data/local/tmp/ksu-progress.log 2>/dev/null
echo "---- ksu-live ----"
tail -200 /data/local/tmp/ksu-live.log 2>/dev/null
echo "---- iomem (root) ----"
/data/local/tmp/su2 -c "grep -E 'Kernel code|Kernel data|System RAM' /proc/iomem" 2>&1 | head -20
echo "---- cmdline (root) ----"
/data/local/tmp/su2 -c "cat /proc/cmdline" 2>&1 | head -5
