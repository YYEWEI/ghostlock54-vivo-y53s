【vivo Y53s 5G 临时 root × SukiSU Nova 实验记录（未完成，非教程）】

⚠️ 实验性记录，未测试完，不是成品教程，也不代表成功。SukiSU Nova 还没确认识别，Aisupass GhostLock 也没跑通；不要照抄，仅限自己的设备，失败可能黑屏重启。每次开机只能试一次。

设备：vivo Y53s 5G / PD2111，SM4350，Android 11，内核 5.4.210-qgki-g00584b632cf5-dirty，BL 已锁，不能刷 boot。

思路：
1）CVE-2026-43499 拿临时 root：泄漏 text base、task/cred、selinux_state；把 SELinux 设 permissive，把子进程 cred 指向 init_cred，得到 uid=0、u:r:kernel:s0；sud/su2 通过 Unix socket 保活。这部分真机验证过；每次开机只能成功一次，不要 kill -9，不要 rmmod kernelsu，重启恢复。
2）自定义 KernelSU 5.4 模块 late-load：本内核无 BTF，kallsyms_lookup_name 地址由 ghostlock54 通过 kln= 传入，内联汇编 trampoline 调用；不能走 5.10+ dispatcher，改成直接改 sys_call_table 的 execve/execveat/newfstatat/faccessat/setresuid。
关键坑：每次编 ko 必须把 struct module.init 重定位从 0x180 改到 0x188；模块参数要用 module_param_named(lite,...)；lite=1 跳过 selinux_hide、supercalls_init 和 OPPO 专用 vendor patch；hooks 不能 step20 就装，nova12 装完就黑屏重启（progress=19）；nova13 推迟到 init 末尾并加进度点+fsync；nova14 进一步只装 execve/execveat/setresuid，execve hook 的 current_is_init 只对 euid==0 检查。当前 nova13/nova14 还没真机日志，不能说 init 成功。
3）SukiSU Nova 识别：APK 是 com.sukisu.nova，uid 10588；模块写死的签名校验 size 0x35c、sha256 947ae944...93eef，和已安装 APK 的 v2 证书一致。预期 track_throne Crown 10588，zygote setresuid hook 安装 ksu_driver fd，但尚未验证。
4）Aisupass GhostLock profile：写了一份带注释的 5.4.210 画像（不是 ghostlock54 的配置；Aisupass 用自带 payload）。字段来自设备反汇编：task/cred 有 randstruct，不能照源码推。重要修正：本机 rt_mutex_waiter 是老布局（task@0x30/lock@0x38/prio@0x40/deadline@0x48），select_stack 用 compact_waiter=1 + waiter_shift=3。已知偏差：0x40 被读成 prio=3（不是 140）；Aisupass 预检还要 ADB shell（uid2000/Seccomp0），本机未配对无线调试；app 内 W1/W2/W3 未验证，payload 对 5.4 兼容性未知。
5）未验证/风险：nova13/14 能否到 KSUINIT:99；Nova 能否识别；Aisupass 能否跑通；kernel_phys_load 0xA8000000 未用 /proc/iomem 复核。

工程/进度：有 PROGRESS-NOVA.md、NOVA13/NOVA14-NOTES.md、AISUPASS-PROFILE-Y53S.md、profile、产物和脚本；GitHub 实验分支 YYEWEI/ghostlock54-vivo-y53s（experimental/nova13-aisupass，commit 60064d79/34d1ad7b）。真机最后一步还没跑，所以没有成功日志。

给机友：实验性、未测试，不要当成品；有 Y53s/5.4.210 机友欢迎一起验证，后续有进展再更新。

#y53s #临时root #KernelSU #SukiSU #Aisupass