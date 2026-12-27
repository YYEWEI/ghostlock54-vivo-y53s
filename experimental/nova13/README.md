# experimental/nova13 (WIP)

Y53s 5.4.210 临时 root 的 SukiSU Nova 5.4 模块适配实验版（nova13）。**尚未真机验证完成，不是稳定版。**

- 改动与构建命令见 `docs/NOVA13-NOTES.md`
- 当前进度见 `docs/PROGRESS-NOVA.md`
- Aisupass GhostLock profile 见 `profiles/aisupass/`
- 产物：`ghostlock54.nova13`（561464 B）、`kernelsu.nova13.ko`（393312 B）、`run_nova13.sh`
- 校验：157/157 CRC，this_module init reloc 0x188

在设备 /data/local/tmp 中放入三个文件后，Termux 执行：
```sh
sh /data/local/tmp/run_nova13.sh
```
