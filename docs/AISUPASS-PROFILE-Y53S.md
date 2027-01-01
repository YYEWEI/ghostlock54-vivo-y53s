# Aisupass GhostLock profile 工程说明（vivo Y53s / 5.4.210）

> 对应文件：`aisupass/5.4.210-qgki-g00584b632cf5-dirty.conf`
> 副本：`/sdcard/Download/Y53s-5.4.210-ghostlock.conf`
> 更新：2026-12-27 19:35

## 1. 它是什么 / 不是什么

- **是**：Aisupass（`org.supass.ai_su_pass` v1.0.1）→ 越狱（GhostLock）读取的 HOCON/JSON **内核画像**，字段包括内核 release、路由几何、KernelSnitch 参数、`task_struct`/`cred` 偏移、内核符号偏移等。
- **不是**：本仓库 `ghostlock54` 可执行文件的配置文件。`ghostlock54` 的偏移写死在 `src/kernel_offsets.h`；本仓库 `release/` 里的 `ghostlock54`/`kernelsu.ko` 也不会被 Aisupass 的 GhostLock 加载（app 运行的是它自带的 `libghostlock.so` payload）。
- **用途边界**：本 profile 让 Aisupass 的 profile catalog 能按 release 匹配到 Y53s，并把“设备实测”的偏移喂给 app 的 payload；它不保证 app 的 payload 能在 5.4 上完成 W1/W2/W3（见第 6 节风险）。

## 2. 为什么照 5.10 模板而不是直接写 5.4 模板

Aisupass 自带的 `kernel_profiles/ghostlock/` 只有 5.10/5.15/6.1/6.6/6.12，但 schema 本身允许 `kernel_major = 5`，且 5.10 的 Sony 已验证 profile 与 Y53s 同为 Qualcomm、5.x、39-bit VA：

- 默认 `kernel_phys_load = 0xA8000000`、`kernel_phys_offset = 0x80000000`（app `target.h` 的 P0 默认；Sony 5.10 profile 也显式写相同值）。
- 路由不用 Sony 5.10 的 `waiter_shift = -2`（那是 5.10 的栈布局）；Y53s 5.4 经本机反汇编推导为 `route { select_stack { compact_waiter = 1; waiter_shift = 3 } }`（推导见 3.5）。
- `kernelsnitch.collisions = 4`（Sony 5.10 值）。
- `cred` 采用“5 个 cap 集 + 3 个引用指针（user/user_ns/group_info），security 保持 NULL”的上游 5.10 策略；5.10 profile 注释明确写 `(security stays NULL)`，说明上游已验证该策略在 5.x 上可用（由 payload 的 W2 写入流程决定，不是本 profile 遗漏）。
- 注意：Aisupass 1.0.1 的 select 路由 non-compact 分支按 6.6 `rt_mutex_waiter` 布局（task@0x50）写字段，而本机 5.4 的 task@0x30，所以必须切到 compact 分支（见 3.5）。
- `offset.*` 均为相对 `_text` 的偏移；app 的 `data_alias()` 用 `image - KIMAGE_TEXT_BASE` 抵消编译期基址差异，因此从 `_text = 0xffffffc010080000` 反推的偏移可直接填入。

## 3. 设备实测字段（逐项证据）

设备内核：`5.4.210-qgki-g00584b632cf5-dirty`；符号表 `/tmp/syms.txt`；反汇编 `/tmp/vmlinux.dis`（由 boot.img 恢复符号的 vmlinux.elf 反汇编）。

### 3.1 task_struct（__randomize_layout，逐字段反汇编确认，不能照源码）

| 字段 | 值 | 反汇编证据（函数 / 指令） |
|---|---:|---|
| prio | 0x0b4 (180) | `task_prio()`: `ldr w8,[x0,#0xb4]; sub w0,w8,#0x64` |
| normal_prio | 0x0bc (188) | `set_user_nice()`: effective_prio 计算后 `str w10,[x19,#0xbc]` |
| sched_task_group | 0x410 (1040) | `sched_move_task()`: `str x8,[x22,#0x410]`（sched_change_group 赋值） |
| pi_lock | 0x914 (2324) | `set_user_nice()`: `add x20,x19,#0x914` 后 `_raw_spin_lock_irqsave` |
| pi_waiters | 0x920 (2336) | `rt_mutex_adjust_prio_chain()`: rb_root 起点 `[x19,#0x920]`，leftmost `#0x928` |
| pi_top_task | 0x930 (2352) | pi_waiters(rb_root_cached=16B) 后紧邻字段；pi_blocked_on 在 0x938 |
| pi_blocked_on | 0x938 (2360) | `rt_mutex_adjust_prio_chain()`: `ldr x25,[x19,#0x938]` |
| pid | 0x688 (1672) | `sched_show_task()`: `ldr w2,[x19,#0x688]`；父进程 pid 同样 0x688 |
| tgid | 0x68c (1676) | pid 紧邻的 pid_t（与 5.10 模板同序） |
| atomic_flags | 0x650 (1616) | `proc_pid_status()`: 打印 NoNewPrivs 前 `ldr x8,[x20,#0x650]; and x2,x8,#1` |
| real_cred | 0x840 (2112) | `__arm64_sys_getuid()`: `ldr x8,[SP_EL0,#0x840]` 后取 uid |
| cred | 0x838 (2104) | `get_task_cred()`: `ldr x20,[x19,#0x838]`；`prepare_creds()` 同样读 0x838 |
| comm | 0x850 (2128) | `__set_task_comm()`: `strlcpy([task,#0x850], ..., 16)` |
| tasks | 0x588 (1416) | `show_state_filter()`: for_each_process 从 `init_task+0x588` 遍历 |
| seccomp | 0x8f0 (2288) | `__secure_computing()`: `ldr w9,[current,#0x8f0]`（mode @0） |

> 为什么不用 OPPO 5.4.254 源码编译出来的偏移：编译探针显示 OPPO 构建的 task_struct(0x1280 B) 与本设备字段位置不同（prio 0x8c vs 0xb4、cred 0x808 vs 0x838），本内核启用了 randstruct；必须用设备 vmlinux 反汇编。

### 3.2 cred

| 字段 | 值 | 证据 |
|---|---:|---|
| copy_size | 176 (0xb0) | `cred_init()`: `kmem_cache_create_usercopy(..., 0xb0)`；`prepare_creds()` memcpy 0xb0 |
| usage_offset | 0 | `atomic_t usage` 在对象首部；`get_task_cred()` 对 [cred,#0] 做 refcount |
| usage_value | 256 | 避免伪造 cred 被提前释放（上游 5.15 用 256） |
| caps_offset | 40 (0x28) | cred->cap_inheritable 起点；cap_capable 读 cap_effective @0x38 |
| caps_count | 5 | 5 个 kernel_cap_t（inheritable/permitted/effective/bset/ambient），5×8=40 字节到 0x50 |
| caps_value | -1 | 全 1，等价 CAP_FULL_SET |
| ref_count | 3 | CONFIG_USER_NS=n；上游 5.10 注释: user/user_ns/group_info，security stays NULL |
| ref0_offset / image | 128 / 0xffffffc082610700 | user @0x80 ← root_user（设备 0xffffffc012690700，offset 0x2610700） |
| ref1_offset / image | 136 / 0xffffffc0826104c0 | user_ns @0x88 ← init_user_ns（0xffffffc0126904c0，offset 0x26104c0） |
| ref2_offset / image | 144 / 0xffffffc082611660 | group_info @0x90 ← init_groups（0xffffffc012691660，offset 0x2611660） |

**ref_image 为什么写成 0xffffffc08xxxxxxx 而不是设备真实地址 0xffffffc012xxxxxx：**
app 的 `data_alias()` 源码（shipped lib 反汇编同样确认）先做 `image - KIMAGE_TEXT_BASE`，而 `KIMAGE_TEXT_BASE = 0xffffffc080000000`；若写设备真实 link 地址（小于该基址）会被判为非法并返回 0。因此写成 `0xffffffc080000000 + (symbol - _text)`，相减后正好得到该符号相对 _text 的真实偏移，再由 `data_alias` 转成 direct-map 别名。HOCON 数值有符号，故用负十进制表示（0xffffffc082610700 = -272690510080 等）。

### 3.3 offset（相对 _text = 0xffffffc010080000）

| 字段 | 值 | 符号地址 | 备注 |
|---|---:|---|---|
| init_task | 39855424 (0x2602540) | 0xffffffc012682540 | 设备 syms |
| init_cred | 39917160 (0x2611668) | 0xffffffc012691668 | 设备 syms |
| empty_zero_page | 41918464 (0x27fa000) | 0xffffffc01287a000 | 设备 syms |
| root_task_group | 41980792 (0x2809378) | 0xffffffc012889378 | 设备 syms |
| selinux_enforcing | 41914369 (0x27f9001) | selinux_state + 1 | `sel_read_enforce` 反汇编 `ldrb w3,[x8,#0x1]`；state=0xffffffc012879000 |
| selinux_blob_sizes | 34005156 (0x206e0a4) | 0xffffffc0120ee0a4 | 设备 syms |
| security_hook_heads | 34003504 (0x206da30) | 0xffffffc0120eda30 | 设备 syms |
| slide_nfulnl_logger | 39496272 (0x25aaa50) | 0xffffffc01262aa50 | 设备 syms |
| slide_loggers_0_1 | 39528856 (0x25b2998) | 0xffffffc012632998 | 设备 syms |
| slide_boot_id | 43131985 (0x2922451) | 0xffffffc0129a2451 (sysctl_bootid) | 设备 syms |

### 3.4 其他

| 项 | 值 | 依据 / 备注 |
|---|---|---|
| kernel_phys_load | 2818572288 (0xA8000000) | P0 默认；Qualcomm 5.10 Sony 模板同值；**待 root 后 /proc/iomem 复核** |
| kernel_phys_offset | 2147483648 (0x80000000) | DRAM 基址 / PHYS_OFFSET；P0 默认 |
| route | select_stack, compact_waiter = 1, waiter_shift = 3 | 由本机 pselect/futex 栈帧与 5.4 rt_mutex_waiter 布局推导（见 3.5）；待真机 W1/W2 验证 |
| fallback.to | none | 不启用回退，避免 W1 后走不确定分支 |
| kernelsnitch.collisions | 4 | Sony 5.10 模板 |
| kernelsnitch.mm_struct_sz | 928 (0x3a0) | `proc_caches_init()` 的 kmem_cache_create_usercopy 尺寸 immediate 0x3a0（=sizeof(mm_struct)+cpumask_size）；注意不是 sizeof(mm_struct) 本身 |


### 3.5 rt_mutex_waiter 布局与 select_stack 栈位移（5.4 关键修正）

**本机 waiter 布局（反汇编 `rt_mutex_adjust_prio_chain`，函数地址 0xffffffc01033812c）：**

| 字段 | 偏移 | 证据 |
|---|---:|---|
| tree_entry (rb_node 24B) | 0x00 | rb 树操作 |
| pi_tree_entry (rb_node 24B) | 0x18 | rb 树操作 |
| task | 0x30 | `rt_mutex_adjust_prio_chain` 读取 waiter->task |
| lock | 0x38 | `ldr x8,[x25,#0x38]` 与传入 lock 比较 |
| prio | 0x40 | `ldr w9,[x25,#0x40]` 与 owner task->prio 比较 |
| deadline | 0x48 | `ldr x9,[x25,#0x48]` 与 task deadline 比较 |

**Aisupass select 路由的两支：**
- `compact_waiter = 0`（non-compact）：按 6.6 布局写字段，task 在 0x50、lock 在 0x58、wake_state 在 0x60，**与 Y53s 5.4 不一致**。
- `compact_waiter = 1`：按 6.1 布局写字段，tree/pi_tree 与 task@0x30、lock@0x38 相同；5.4 唯一偏差是 0x40 处的 u64 `(FAKE_WAITER_PRIO << 32) | 3` 在本机被读成 prio=3（wake_state/ww_ctx 字段在 5.4 不存在）。这是当前可用的最接近映射。

**waiter_shift 推导（单位 long = 8B，P = pt_regs 地址）：**

1. 入口帧：`el0_svc_handler` 0x10 + `el0_svc_common` 0x40 = 0x50。
2. futex 路径留下的 stale waiter：`0x50 + __arm64_sys_futex(0xc0) + do_futex 帧(0x60) + (x29-0xc8) = P - 0x238`。
   其中 `sub x2,x29,#0xc8` 是 do_futex 传给 `rt_mutex_wait_proxy_lock` 的 waiter 指针（设备反汇编 0xffffffc010399bb8）。
3. pselect 路径的 stack_fds：`0x50 + __arm64_sys_pselect6(0x10) + __do_sys_pselect6(0x90) + core_sys_select 帧(0x1c0) - stack_fds 偏移(0x50) = P - 0x260`。
   其中 `add x22, sp, #0x50` 把 `bits` 指向 stack_fds（设备反汇编 0xffffffc01051e924）。
4. 两者相差 `0x28 = 5 long`。
5. 路由 compact 字段表：word 2 表示 waiter+0x00；写入地址 = `stack_fds + 8*(waiter_shift + w->word)`，所以 waiter 基址 = `stack_fds + 0x10 + 8*waiter_shift`。令其等于 `stack_fds + 0x28` 得 **waiter_shift = 3**。
6. 验证：w->word 2..11 映射到 global word 5..14（in/out/ex 共 5×3=15 个 long，全部用户可控）；ww_ctx 的 w12 映射到 global 15，kernel 的 result 区域 memset 为 0，5.4 不需要它。

> 如果 Aisupass 后续版本改了 select 路由的字段表或 kernel 5.4 的实际栈帧（不同 ROM 补丁），此值需按同样方法重算。

## 4. 结构校验

写了一个与 `ProfileResolver.validateMerged` 同规则的校验脚本（本地 Python 实现）：顶层键白名单、必需键、route 只允许 RouteNames、task_struct 15 个必填数字、cred copy_size/caps_count 非零且 caps/ref 不越界、offset 4 个必填非零，并核对上表所有值。校验结果：**OK**。

## 5. 如何导入（给用户的操作）

1. profile 已复制到手机下载目录：`/sdcard/Download/Y53s-5.4.210-ghostlock.conf`。
2. 手机打开 **Aisupass** → 越狱/ GhostLock → 内核 Profile / 导入（不同版本入口可能是“导入 profile / 选择文件”）；选择该文件即可。app 会校验 HOCON 语法并按 `release` 匹配 `uname -r`。
3. 也可把文件内容整段发给 Aisupass 的 AI 对话，它会调用 `ghost_lock_import_profile_text`。
4. 导入后在 GhostLock 预检看：`profileRelease = 5.4.210-qgki-g00584b632cf5-dirty`、`route = select_stack`、`profileMatched = true`。

## 6. 已知限制与风险（必须如实告知）

1. **Aisupass 1.0.1 的 GhostLock 预检需要 ADB shell 通道**：`channel.uid == 2000` 且 `Seccomp: 0`；当前这台机器 DSHA 的 `adb-shell` 走 Shizuku，Aisupass 自己的 libadb 需要无线调试配对，之前预检为 ADB 未连接。没有这个通道，profile 匹配也无法 `ghost_lock_start`。
2. **payload 5.4 兼容性未验证**：app 的 payload 常量按 5.10+ 写死（如 `SKB_DATA_DELTA=-0xe80`、`STRUCT_PAGE_*`、`TIF_SECCOMP_BIT=11`、select 栈布局、`PFA_NO_NEW_PRIVS_BIT=0` 等）。5.4 的 pselect/栈帧、struct page、sk_buff、SELinux cred 布局是否完全一致，需要真机 W1/W2/W3 日志才能下结论。
3. **select_stack 的 compact 分支与 5.4 waiter 布局**：route 已改为 compact_waiter=1、waiter_shift=3，使 tree/pi_tree/task/lock/deadline 落在 5.4 `rt_mutex_waiter` 的正确偏移；但 compact 分支在 0x40 写入 (prio<<32|3)，5.4 会把该处读成 prio=3（不是 140），且 5.4 没有 wake_state/ww_ctx。若 W1 成功但 W2/W3 失败或直接重启，优先怀疑这个 prio 偏差、`kernel_phys_load`、以及 payload 其余 5.10+ 常量。
4. **kernel_phys_load 需 root 后 /proc/iomem 确认**：如果实际不是 0xA8000000，所有 direct-map 地址会整体偏移，W1 会写错地址导致内核 hang。`run_nova13.sh` 已加入 root 视角的 `/proc/iomem` 输出，跑完后拿结果复核并把该值改成实际物理基址。
5. **W1 写 selinux_state.enforcing 后，8 字节写会覆盖 checkreqprot/initialized**：app 的 `payload_write_layout_accepts_page` 用“byte2（initialized）为奇数”保护，若 payload 版本或页面选择不同可能把 initialized 清零，导致 SID 查找崩溃。这是 app 内部逻辑，不在 profile 可调范围。

## 7. 证据文件索引

- 设备符号：`/tmp/syms.txt`、`/tmp/vmlinux.dis`、`/tmp/vmlinux.elf`
- 设备配置：`/tmp/device.config`（CONFIG_USER_NS=n、CONFIG_DEBUG_CREDENTIALS=n、THREAD_INFO_IN_TASK=y 等）
- Aisupass 源码/样本：`/tmp/Aisupass-src/`（profile/model.h、ProfileResolver.kt、主 profile 模板、5.10/5.15 样例）
- shipped APK 反汇编：`libghostlock.so` 中 `data_alias_checked` 的 `KIMAGE_TEXT_BASE` 立即数（+0x3f80000000，即 -0xffffffc080000000）
