#!/system/bin/sh
# nova15: lite=1 直接 Crown manager uid=10588（跳过 track_throne 的 packages.list 扫描）
chmod 755 /data/local/tmp/ghostlock54.nova15
/data/local/tmp/ghostlock54.nova15 -s /data/local/tmp/sud -m /data/local/tmp/kernelsu.nova15.ko > /data/local/tmp/nova15.log 2>&1 &
sleep 5
echo "---- id ----"
/data/local/tmp/su2 -c id
echo "---- nova15.log tail ----"
tail -30 /data/local/tmp/nova15.log
echo "---- ksu-progress ----"
cat /data/local/tmp/ksu-progress.log 2>/dev/null
echo "---- ksu-live ----"
tail -250 /data/local/tmp/ksu-live.log 2>/dev/null
echo "---- iomem (root) ----"
/data/local/tmp/su2 -c "grep -E 'Kernel code|Kernel data|System RAM' /proc/iomem" 2>&1 | head -20
echo "---- cmdline (root) ----"
/data/local/tmp/su2 -c "cat /proc/cmdline" 2>&1 | head -5
