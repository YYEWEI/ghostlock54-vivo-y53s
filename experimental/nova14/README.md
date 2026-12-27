# experimental/nova14 (WIP)

Y53s 5.4.210 的 SukiSU Nova 5.4 模块适配实验版 nova14（在 nova13 上降风险）。**尚未真机验证完成，不是稳定版。**

- nova14 改动：lite=1 只安装 execve/execveat/setresuid（暂缓 newfstatat/faccessat）；execve hook 的 current_is_init 加 euid==0 门控
- 文档：`docs/NOVA14-NOTES.md`、`docs/PROGRESS-NOVA.md`
- 产物：`ghostlock54.nova14`（561672 B）、`kernelsu.nova14.ko`（393520 B）、`run_nova14.sh`
- CRC 157/157，this_module init reloc 0x188

设备 /data/local/tmp 放入后，Termux 执行：
```sh
sh /data/local/tmp/run_nova14.sh
```
