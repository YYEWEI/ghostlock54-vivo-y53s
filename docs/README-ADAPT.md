# GhostLock54 移植说明 — vivo Y53s (PD2111 / V2111A)

## 一、目标设备

| 项目 | 值 |
|---|---|
| 机型 | vivo Y53s，型号 PD2111 / V2111A |
| SoC | 骁龙 480（sm4350） |
| 内核 | `5.4.210-qgki-g00584b632cf5-dirty` |
| 内核编译时间 | `#1 SMP PREEMPT Wed Dec 31 18:37:42 CST 2025` |
| 编译器 | `Android (6573524 based on r383902b) clang version 11.0.2`，LLD 11.0.2 |
| Android | 11（SDK 30） |
| ROM | PD2111_A_5.11.18 OriginOS Ocean，指纹 `vivo/PD2111/PD2111:11/RP1A.200720.012/compiler1231173755:user/release-keys` |
| 补丁级别 | 2024-02-01 |
| 构建类型 | `user`（`ro.debuggable=0`，`ro.secure=1`，verifiedbootstate=green） |

## 二、产物

| 文件 | 大小 | 说明 |
|---|---|---|
| `ghostlock54` | 545688 B | 静态链接 aarch64 可执行文件，**已内嵌 kernelsu.ko** |
| `kernelsu.ko` | 7705328 B | 独立的内核模块（未 strip），已按设备 CRC 打补丁，可直接 `-m` 指定使用 |

两个文件都放到 `/data/local/tmp/`：

```
/data/local/tmp/ghostlock54
/data/local/tmp/kernelsu.ko     ← 可选；ghostlock54 会自己释放内嵌副本
```

`ghostlock54` 运行时会把内嵌的（已 strip，378120 B）ko 释放到 `/data/local/tmp/kernelsu.ko`；
若该文件已存在则跳过，加 `-f` 强制覆盖。

## 三、用法

```sh
# 标准用法：提权 + 加载 KernelSU-Next
/data/local/tmp/ghostlock54

# 只验证泄漏（只读，不改内核状态）——建议第一次先跑这个
/data/local/tmp/ghostlock54 --leak-only

# 只要临时 root shell，不加载 KernelSU
/data/local/tmp/ghostlock54 -s

# 用外部 ko
/data/local/tmp/ghostlock54 -m /data/local/tmp/kernelsu.ko -f
```

执行成功后打开 **KernelSU-Next**（包名 `com.rifsxd.ksunext`）即可看到已安装并授权 app。

> ⚠️ 只能用 uid 0 或 uid 2000（shell）运行。普通 app 无法拿到 perf 权限。

## 四、本次适配做了什么

### 1. 内核偏移（`src/kernel_offsets.h`）

所有偏移都从**本机实际运行的 kernel** 反推得到，来源是 OTA 包里的 `boot.img`：

- OTA：`202512312032459fd531fc6bf2904b4fb3e9326d00647b.zip`（4954437637 B）
- 其中的 `boot.img` 解出内核（41912832 B，未压缩 ARM64 Image，`text_offset 0x80000`）
- 用 `vmlinux-to-elf` 恢复成带符号的 ELF，再反汇编定位各函数的寄存器窗口

关键偏移：

```
LINK_TEXT                 0xffffffc010080000
OFF_INIT_TASK             0x2602540     → init_task      0xffffffc012682540
OFF_INIT_CRED             0x2611668     → init_cred      0xffffffc012691668
OFF_SELINUX_STATE         0x27f9000     → selinux_state  0xffffffc012879000
OFF_LOG_BUF               0x280b10c     → __log_buf      0xffffffc01288b10c
OFF_TASK_STATE            0x52a768      → proc_pid_status
OFF_FUTEX_WAIT_REQUEUE_PI 0x31e004      → futex_wait_queue_me
OFF_SEL_READ_ENFORCE      0x6932e8      → sel_read_enforce
OFF_KALLSYMS_LOOKUP_NAME  0x32b31c      → kallsyms_lookup_name
TASK_CRED_OFF             0x838
TASK_REAL_CRED_OFF        0x840
CRED_UID_OFF              0x04
```

`TASK_CRED_OFF = 0x838` 通过三条独立证据交叉确认：`__arm64_sys_getuid`、`__arm64_sys_geteuid`、`proc_pid_status` 的反汇编。

### 2. 泄漏窗口（最容易出错的地方）

上游用的是 `LEAK_TASK_REG_SPLIT 0x24` 这种「按寄存器序号切分」的启发式，**在本机内核上是错的**。
本机改为显式的**指令地址窗口**：只有当采样到的 `ip` 落在某个函数体内特定区间时，才去读对应寄存器。

逐个函数反汇编后确定的窗口：

| 用途 | 窗口 | 取的寄存器 |
|---|---|---|
| task_struct | `proc_pid_status + 0x38 .. + 0xa8c` | x20（`mov x20,x3` @+0x34 之后一直持有 task） |
| cred | `proc_pid_status + 0xd4 .. + 0x494` | x22（`get_task_cred` 返回值，`mov x22,x0` @+0xd0） |
| waiter SP | `futex_wait_queue_me + 0x24 .. + 0x270` | SP |
| selinux_state | `sel_read_enforce + 0x58 .. + 0x5c` | x8 |

cred 窗口的上界 `0x494` 特别关键：`proc_pid_status+0x494` 处有 `ldr w22,[x8,#0x8]`，会把 x22 覆盖掉，所以窗口必须止于该指令之前。

### 3. 内核模块（`kernelsu.ko`）

这是本次适配工作量最大的部分。上游 vendored 的模块是给 **OPPO 5.4.254（Android 13）** 编的，
而本机是 **5.4.210（Android 11）**，不能直接用。

采用的方案是「**用 OPPO 的源码树编译 + 按设备实测值打补丁**」：

#### (a) 编译

用仓库自带的 OPPO 5.4.254 源码树作为 out-of-tree 构建环境，工具链用 **LLVM 11.1.0**
（最接近设备内核的 clang 11.0.2；不能用 clang 18，CFI/LTO 输出会不一致）：

```sh
make -C kernel M=$PWD/kernelsu/src/kernel src=$PWD/kernelsu/src/kernel \
  ARCH=arm64 CC=clang LD=ld.lld AR=llvm-ar NM=llvm-nm \
  OBJCOPY=llvm-objcopy OBJDUMP=llvm-objdump STRIP=llvm-strip \
  KSU54_KSU_VERSION=32767 \
  KSU_PACKAGE_NAME=com.rifsxd.ksunext \
  KSU_EXPECTED_SIZE=0x3e6 \
  KSU_EXPECTED_HASH=79e590113c4c4c0c222978e413a5faa801666957b1212a328e46c00c69821bf7 \
  modules
```

注意**不要**传 `-mstack-protector-guard=sysreg ...`：这些参数 clang 12+ 才有，clang 11 直接报
`unknown argument`。本机内核的 `.config` 里 `CONFIG_STACKPROTECTOR_PER_TASK` 未开启，
用的是全局 `__stack_chk_guard`（`0xffffffc0120ed000 + 0x168`，全内核 14025 处引用），
所以省略这些参数恰好是正确的。`kernelsu/build.sh` 已按此修正。

#### (b) 去掉 OPPO 独有符号

第一次编译出来的 ko 引用了 `kmalloc_debug_caches` / `kmalloc_debug_enable`，
这两个符号只在 OPPO 树里存在（`CONFIG_KMALLOC_DEBUG=y` + `OPLUS_FEATURE_MEMLEAK_DETECT`），
本机内核里根本没有。不处理的话加载会直接 `Unknown symbol` 失败。

处理办法：在源码树里把 `CONFIG_KMALLOC_DEBUG` 关掉（`.config`、`include/config/auto.conf`、
`include/generated/autoconf.h` 三处），重新编译。

结果：**156 个未定义符号，全部存在于设备的 13112 个导出符号中，缺失 0 个。**

#### (c) 重写 `__versions` CRC

`CONFIG_MODVERSIONS=y`，内核的 `check_version()` 会逐个比对模块 `__versions` 段里的 CRC。
OPPO 树算出的 CRC 与本机不同，必须换成设备实测值：

- 直接从设备内核镜像里读出 `__kcrctab` / `__kcrctab_gpl`（每个条目 **4 字节**）
- 与 `__ksymtab` 符号地址按 24 字节步长配对，得到 13112 个符号的 CRC
- 写入 ko 的 157 个 `__versions` 条目：**89 个本来就一致，68 个已改写，0 个未知**

其中最关键的是 `module_layout`：

```
OPPO 树: 0x108a7d04
本机:    0x872e15a7   ← 已写入
```

`module_layout` 的 CRC 覆盖 `struct module`、`struct module_layout`、`struct kernel_param`、
`struct kernel_symbol`、`struct tracepoint` 的布局。为确认改这个值不会导致结构体错位，
额外做了布局比对：

- 从 ko 的 DWARF 里提取 OPPO 的 `struct module`：`sizeof = 0x3c0`，
  `init @0x180`、`core_layout @0x1c0`、`init_layout @0x210`、`arch @0x260`
- 从设备内核反汇编 `__module_address` / `load_module` / `do_init_module` / `free_module`
  提取同一批字段：`core_layout.base @0x1c0`、`init_layout.base @0x210`、
  `str x8,[x21,#0x180]`（设 `mod->init`）、`arch @0x260`

**完全一致**，且 `0x1c0+0x50=0x210`、`0x210+0x50=0x260` 的递推关系也对得上，
所以布局相同，CRC 差异只来自嵌套类型细节，改 CRC 是安全的。

#### (d) vermagic

ko 的 vermagic 是 `5.4.254-qgki-gaa96eae94d32 SMP preempt mod_unload modversions aarch64`，
设备是 `5.4.210-qgki-g00584b632cf5-dirty SMP preempt mod_unload modversions aarch64`。

看似不匹配，但 5.4 的 `same_magic()` 在 `has_crcs=true`（模块带 `__versions`）时是这样比较的：

```c
amagic += strcspn(amagic, " ");   // 跳过第一个空格前的版本号
bmagic += strcspn(bmagic, " ");
return strcmp(amagic, bmagic) == 0;
```

也就是说**只比较第一个空格之后的部分**。两边的尾部 ` SMP preempt mod_unload modversions aarch64`
**逐字节相同**，所以能通过校验，无需改 vermagic。

#### (e) 管理器签名

KernelSU 模块会校验管理器的 APK 签名，签名不匹配就拒绝工作。上游用的是
`me.weishu.kernelsu`（32767 版），而你装的是 **KernelSU-Next `com.rifsxd.ksunext`**。

直接从你手机上已安装的 APK 里读出了 v2 签名的真实参数：

```
证书 DER 长度: 998  = 0x3e6
证书 sha256:   79e590113c4c4c0c222978e413a5faa801666957b1212a328e46c00c69821bf7
```

与 KernelSU-Next 上游常量完全吻合，已编进模块。同时把源码里的包名全部替换
（`Kbuild`、`ksu54_ksudpath.c`、`src/main.c` 的成功提示），ko 里已无 `me.weishu` 残留。

#### (f) CFI

设备 `CONFIG_CFI_CLANG=y` 且 `CONFIG_CFI_PERMISSIVE` 未开，CFI 校验失败会直接
`panic("CFI failure")`，而设备又开了 `CONFIG_PANIC_ON_OOPS=y` + `PANIC_TIMEOUT=5`
——出错就是 5 秒后重启。

模块已导出页对齐的 `__cfi_check`（在 ko 内偏移 0），满足 `add_module_to_shadow()`
对 `mod->cfi_check` 页对齐的要求。模块内部对未导出符号的调用走 `ksu54_blr()`
内联汇编蹦床（`ksu54_syms.c`），绕过 CFI 类型 ID 检查。

### 4. 主程序

- 用 `aarch64-linux-musl-gcc -O2 -pthread -static -no-pie` 静态编译（容器里 NDK 是 x86-64 的，
  跑不起来；bionic 头文件在 clang 11 下也编不过）
- 成功提示改为 `Now open KernelSU Manager (com.rifsxd.ksunext)`

## 五、已知风险 / 注意事项

1. **首次运行建议先跑 `--leak-only`**。这一步只读，不写内核，可以验证 KASLR 泄漏、
   task/cred/selinux 窗口是否都对得上。如果窗口不对，程序会自己 `exit` 而不是硬写。
2. **UAPI 版本差异**：模块声明 `KERNEL_SU_UAPI_VERSION = 7`，你装的 Manager v3.4.2 声明 5。
   两者的 `KSU_INSTALL_MAGIC1/2` 和 `struct ksu_get_info_cmd` 布局相同，
   版本号只用于信息展示/前向兼容，理论上不影响。若 Manager 显示异常，这是第一个要排查的点。
3. **不要 `kill -9` 挂起的 ghostlock54 主进程**。exploit 成功后主进程进入 `pause()` 死循环
   保活，因为内核 PI 引用指向存活线程的内核栈；强杀会导致 fake waiter 被其他进程取到 → Panic。
4. **恢复原状只能重启**（SELinux 回 enforcing、清内核残留 PI 引用）。
5. 本机 `perf_event_paranoid = -1`，perf 可用；但容器内 `CapEff=0` 会 EACCES，
   **必须在设备上跑**，不能在容器里跑。
6. 设备 `CONFIG_PANIC_ON_OOPS=y`，任何 oops 都是 5 秒重启，测试时注意。

## 六、复现构建

```sh
# 主程序（容器内）
aarch64-linux-musl-gcc -O2 -pthread -static -no-pie -idirafter /tmp/kinc \
  -o ghostlock54 src/*.c

# 模块（见上文 (a)）
sh kernelsu/build.sh
```

源码树位置：`/tmp/glsrc/ghostlock54-OPPO-Reno7-5G-main/`（含 `kernel/` OPPO 5.4.254 树）。
