# experimental/nova15 (WIP)

Y53s 5.4.210 的 SukiSU Nova 5.4 模块适配实验版 nova15。**尚未真机验证，不是稳定版。**

- 背景：nova14 实跑在 init step25 track_throne（progress 270）后黑屏重启。
- nova15（仅 lite=1）：跳过 track_throne(false)，直接 ksu_set_manager_appid(10588)，并用当前 APK 路径设置 ksud path；新增进度 269/278/279；之后继续 feature_apply_forced 与 hooks 安装。
- 产物：ghostlock54.nova15（562200 B，md5 021175eec73d0f9965d367d7daafd010）、kernelsu.nova15.ko（394040 B，md5 9b76dda4e2c5763529e867bbd0f917c7）、run_nova15.sh
- CRC 157/157，this_module init reloc 0x188
- 文档：docs/NOVA15-NOTES.md、docs/HANDOVER-2026-12-27-2156.md、docs/PROGRESS-NOVA.md

设备 /data/local/tmp 放入后，Termux 执行：
    sh /data/local/tmp/run_nova15.sh
