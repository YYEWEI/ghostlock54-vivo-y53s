【vivo Y53s 5G 临时 root × SukiSU Nova 折腾记录（纯实验，未完成）】

⚠️ 先提醒：这是实验性记录，不是教程，也不是成品，更不是“已成功”。目前 nova13/nova14 还没在真机上做最终验证，SukiSU Nova 管理器还没确认显示已安装，Aisupass 里的 GhostLock 也还没跑通。不要照抄，不要用于主力机；只在自己的设备上测试，失败可能黑屏/重启。每台机器内核、ROM、补丁都可能不同，仅供参考。

设备：vivo Y53s 5G / PD2111，SM4350，Android 11，内核 5.4.210-qgki-g00584b632cf5-dirty，bootloader 已锁，不能刷 boot。

目标：不刷 boot，用内存态临时 root 把自定义 KernelSU 5.4 模块 late-load 进去，让 SukiSU Nova 识别；同时给 Aisupass GhostLock 做一份 Y53s 可读的 profile。

一、总体思路
1）用 CVE-2026-43499 拿临时 root。
2）准备一个适配 5.4.210 的自定义 KernelSU 内核模块，用 finit_module 加载。
3）模块初始化完成后，让 SukiSU Nova 通过 ksu_driver fd 被识别。
4）给 Aisupass 的 GhostLock 做 profile（内核画像），不是给独立可执行文件做配置。

二、临时 root（已验证）
- 基于 CVE-2026-43499（futex PI）的独立可执行文件 ghostlock54。
- 泄漏 text base、task_struct/cred、selinux_state 后，把 SELinux 设 permissive，把子进程的 cred 指到 init_cred，得到 uid=0、全 capability、u:r:kernel:s0。
- 再用 Unix socket 的 sud/su2 保活临时 root 通道。
- 这部分在真机 nova5~nova12 都验证过；每次开机只能跑一次，重复跑可能 panic 重启，不要 kill -9 保活进程，不要 rmmod kernelsu，重启后状态清空。

三、5.4 非 GKI 内核模块的坑（重点）
- 这个内核没有 BTF，也没法常规拿到 kallsyms_lookup_name；由 ghostlock54 把 kallsyms_lookup_name 地址通过 kln= 模块参数传进来，模块再用内联汇编 trampoline 调用。
- 不能用 5.10+ 的 tracepoint/ni-slot dispatcher，改成直接改 sys_call_table：execve、execveat、newfstatat、faccessat、setresuid 这 5 个 syscall。
- 每次编完 ko 都要跑 patch_reloc.py：本内核 struct module.init 重定位是 0x188，不是 0x180。漏跑的话 do_init_module 会跳过 init，但 /sys/module/kernelsu/initstate 还是 live，管理器就一直显示未安装。
- 模块参数名必须是 module_param_named(lite, ...)，否则 ghostlock54 传 lite=1 不会生效。
- lite 模式要跳过会卡死或不适配的步骤：
  · selinux_hide_init：会卡在 security_read_policy/policydb_read；
  · supercalls_init：旧内核 kprobe 路径；
  · OPPO/ ColorOS 专用的 oplus_root_check/vendor patch：vivo 内核里没有对应符号，直接跳过。
- 关键发现：sys_call_table hooks 不能在 step20 就装。nova12 日志已经到 direct syscall-table hooks installed、ksu-progress=19，但之后设备黑屏重启，finit_module 没返回。
- nova13 改动：把 hooks 安装推迟到 init 末尾（track_throne/feature_apply 之后）；在每个步骤写 ksu54_progress 进度点；monitor 每条 /dev/kmsg 立即 fsync，避免重启丢最后日志。
- nova14 进一步降风险：lite 模式只装 execve/execveat/setresuid，暂缓 newfstatat/faccessat（最热 syscall，只给 su 兼容用）；execve hook 里 current_is_init 只对 euid==0 检查，避免普通 app 的每次 exec 都走 SELinux SID->context 慢路径。
- 当前状态：尚未看到 KSUINIT: 99 init done；nova14 还没跑。请不要当成“已经成功”。

四、SukiSU Nova 管理器侧
- 管理器 APK：sukisu_nova_v300_release.apk，包名 com.sukisu.nova，uid 10588。
- 模块里烧入的管理器签名校验：证书大小 0x35c，sha256 947ae944f3de4ed4c21a7e4f7953ecf351bfa2b36239da37a34111ad29993eef；已核对 APK 的 v2 签名证书完全一致。
- 预期流程：模块 track_throne 读 /data/system/packages.list，找到 com.sukisu.nova，Crown manager uid=10588；管理器启动时 zygote setresuid 到 10588，hook 命中 is_uid_manager，调用 ksu_install_fd() 安装 ksu_driver fd，管理器显示已安装。
- 这一步目前还没有实机日志验证，所以不敢说已经识别。

五、Aisupass GhostLock profile
- 先说明：Aisupass 用的是 HOCON/JSON 内核画像 profile，不是 ghostlock54 可执行文件的配置；Aisupass 运行的是它自带的 libghostlock.so payload，不是本仓库里的 ghostlock54。
- 已写一份带逐字段注释的 5.4.210 profile，结构校验通过。字段来源不是抄源码，而是设备 vmlinux 反汇编；这内核 task_struct/cred 启用了 __randomize_layout，照其他 5.4 源码编译结果推会错。
- 已确认的 task_struct 偏移（十进制在 profile 里注释）：
  prio 0xb4、normal_prio 0xbc、sched_task_group 0x410、pi_lock 0x914、pi_waiters 0x920、pi_top_task 0x930、pi_blocked_on 0x938、pid 0x688、tgid 0x68c、atomic_flags 0x650、real_cred 0x840、cred 0x838、comm 0x850、tasks 0x588、seccomp 0x8f0。
- cred：copy_size=0xb0(176)，caps_offset=40，caps_count=5，引用 user/user_ns/group_info；security 按上游 5.x 策略保持 NULL。
- 内核符号偏移（相对 _text=0xffffffc010080000）：init_task 0x2602540、init_cred 0x2611668、selinux_enforcing 0x27f9001（selinux_state+1）、root_task_group 0x2809378、empty_zero_page 0x27fa000、selinux_blob_sizes 0x206e0a4、security_hook_heads 0x206da30。
- kernelsnitch.mm_struct_sz=928（设备 proc_caches_init 的 mm_cache 大小 0x3a0）。
- 重要修正：本机 5.4 的 rt_mutex_waiter 是老布局：tree_entry@0x00、pi_tree_entry@0x18、task@0x30、lock@0x38、prio@0x40、deadline@0x48（没有 wake_state/ww_ctx）。Aisupass 的 select_stack 非 compact 分支按 6.6 布局写 task@0x50，和本机不合；所以 profile 用 compact_waiter=1 + waiter_shift=3。
- waiter_shift=3 的来历：futex 留下的 stale waiter 在 P-0x238，pselect 的 stack_fds 在 P-0x260，差 0x28=5 个 long；路由 compact 表从 word2 对应 waiter+0x00，所以 waiter 基址=stack_fds+0x10+8*shift，解出 shift=3。
- 但仍有已知风险：compact 分支在 0x40 写 (prio<<32)|3，本机读成 prio=3（不是 140）；5.4 又没有 wake_state/ww_ctx。所以 profile 只是“结构对齐 + 最接近的映射”，不代表 app 内一定跑通。
- 另外 Aisupass 的 GhostLock 预检要求 ADB shell（uid 2000、Seccomp=0），当前手机还没完成无线调试配对；app 内置 payload 很多 5.10+/6.x 常量对 5.4 的兼容也未知。Aisupass 内 W1/W2/W3 没验证。

六、工程化与进度
- 工作区有：PROGRESS-NOVA.md（进度表）、NOVA13-NOTES.md、NOVA14-NOTES.md、AISUPASS-PROFILE-Y53S.md、aisupass 下的 profile、nova13/nova14 产物和 run 脚本。
- GitHub 实验分支：YYEWEI/ghostlock54-vivo-y53s，分支 experimental/nova13-aisupass（最新 commit 60064d79）。master 没动。
- 设备 /data/local/tmp 里已放的 nova14 文件，因为手机屏授权没开，最后一步 sh /data/local/tmp/run_nova14.sh 还没执行，所以现在没有任何 nova13/nova14 的实机日志。

七、还没验证 / 未完成
1）nova13/nova14 能否走到 KSUINIT: 99 init done：未验证。
2）SukiSU Nova 能否 Crown uid=10588、setresuid hook 是否安装 ksu_driver fd：未验证。
3）Aisupass profile 能否过预检、W1/W2/W3 能否在 5.4 上跑通：未验证；payload 的 5.10+ 硬编码（skb、struct page、路由等）对 5.4 兼容性未知。
4）kernel_phys_load=0xA8000000 还没用 root 读 /proc/iomem 复核。
5）没有成功截图/成功日志，因为最后一步还没跑。

八、给 Y53s 机友的提醒
- 这是实验性记录，未测试完，不要当成品教程；不建议在不清楚风险时操作，自己承担风险。
- 每次开机一次；失败可能黑屏重启；不要 kill -9 保活进程；不要 rmmod kernelsu；重启恢复。
- 如果有 Y53s / 5.4.210 机友愿意一起验证，欢迎交流；后续有进展再更新。

#y53s #vivoY53s #临时root #KernelSU #SukiSU #Aisupass