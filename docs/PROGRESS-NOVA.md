# Y53s 临时 root × SukiSU Nova 进度表

> 更新时间：2026-12-27 22:06（Asia/Shanghai）
> 目标：用 CVE-2026-43499 拿到临时 root（仅本次开机有效）→ `finit_module` 加载 5.4.210 专用 KernelSU 模块 → 重启 SukiSU Nova 管理器让它拿到 `ksu_driver` fd 并显示已安装。
> 说明：所有结果均为真机（vivo Y53s 5G / PD2111 / SM4350 / 5.4.210）实测；未实跑的项目明确标注“待运行”。

## 总进度

| # | 阶段 | 状态 | 最新证据 / 备注 |
|---|---|---|---|
| 1 | CVE-2026-43499 exploit：uid=0、CapEff=3fffffffff、u:r:kernel:s0 | ✅ | nova5~nova12 均成功；约 1.4s |
| 2 | `sud` / `su2` root 通道 | ✅ | `su2 -c id` → uid=0(root) |
| 3 | 自定义 KernelSU 5.4 模块：157/157 符号 CRC、this_module reloc 0x188 | ✅ | nova13：`versions entries 157 same 157 diff 0`；reloc 0x180→0x188 |
| 4 | 模块 `init` 真正执行（不再被 do_init_module 跳过） | ✅ | ksu-live.log 出现 KSUINIT 01~20 日志 |
| 5 | lite 模式跳过风险步骤 | ✅ | nova10 跳过 step09 selinux_hide；nova12 跳过 step11 supercalls_init |
| 6 | step 20 安装直接 sys_call_table hooks | ✅ | nova12：`patch syscall 221/281/79/48/147` + `direct syscall-table hooks installed` |
| 7 | init 走完 step 21~26、返回 `KSUINIT: 99 init done` | ⏳ | nova14 实跑：init 到 `KSUINIT: 25 track_throne`、进度 270 后黑屏重启；nova15（跳过 track_throne，直接 Crown uid=10588）已部署待跑 |
| 8 | 重启 SukiSU Nova，zygote setresuid hook 安装 `ksu_driver` fd | ⏳ | 需第 7 步完成后才能验证；预期日志 `ksu fd installed`、`Crowning manager: uid=10588` |
| 9 | Aisupass GhostLock Y53s profile（HOCON，带注释） | ✅ | 已写并做结构/数值校验；路由按本机 5.4 `rt_mutex_waiter` 布局修正为 `compact_waiter=1` + `waiter_shift=3`；见 `AISUPASS-PROFILE-Y53S.md` 3.5 |
| 10 | Aisupass app 内 W1→W2→W3 真机跑通 | ❌/待验证 | app 1.0.1 内置 payload 以 5.10+/6.x 为基线；且预检需要 ADB shell uid 2000 + Seccomp 0 |

## nova10 ~ nova14 版本记录

| 版本 | 改动 | 实跑结果 |
|---|---|---|
| nova10（390168 B ko / 558240 B bin） | lite=1 时跳过 `ksu_selinux_hide_init()`（step09） | 已部署；曾跑到 step20 附近，后续被 nova11/12 覆盖 |
| nova11（391424 B ko / 559576 B bin） | 新增 sysfs 参数 `ksu54_progress`，init 每步写进度；monitor 读进度落盘 | 已部署；ksu-live 抓到 step 20 日志 |
| nova12（391544 B ko / 559704 B bin） | lite=1 再跳过 `ksu_supercalls_init()`（step11） | **关键进展**：ksu-progress 到 19，ksu-live 到 `direct syscall-table hooks installed`；随后黑屏重启（finit_module 未返回）。定位到 step20 之后仍有问题 |
| **nova13**（393312 B ko / 561464 B bin） | ① lite=1 跳过 OPPO 专用 step21 `ksu54_patch_vendor_root_check()`；② 将直接 table hooks 从 step20 推迟到 init 末尾（step25 之后），避免其它进程在 init 未结束时触发 hook；③ 在 step21~末尾、throne_tracker、file_wrapper、feature_apply、每个 hook 安装点加 `ksu54_progress` 进度点；④ monitor 每批 /dev/kmsg 立即 fsync，避免 panic 丢最后几行 | **已构建并部署到 /data/local/tmp；待 Termux 实跑**。CRC 157/157、reloc 0x188 ✔ |

| **nova14**（393520 B ko / 561672 B bin） | nova13 + ① lite=1 只装 execve/execveat/setresuid，暂缓 newfstatat/faccessat（su 兼容用）② execve hook 的 `current_is_init` 加 euid==0 门控，避免普通 app exec 走 SELinux SID→context 慢路径 | **已实跑（20:42）**：root exploit 成功，init 到 `KSUINIT: 25 track_throne`，ksu-progress=2/4/270，随后黑屏硬重启（bootreason HARD/PS_HOLD/NONE）；未到 hooks 安装与 99 |
| **nova15**（394040 B ko / 562200 B bin） | nova14 + lite=1 跳过 `track_throne(false)`，直接 `ksu_set_manager_appid(10588)` 并用当前 APK 路径设置 ksud path；新增进度 269/278/279；非 lite 保留 track_throne | **已构建并部署到 /data/local/tmp；待实跑**。CRC 157/157、reloc 0x188 ✔ |

### nova12 的关键结论（为什么需要 nova13）

- nova12 的 ksu-live.log 最后一行是 `ksu54: direct syscall-table hooks installed`，ksu-progress.log 最后一个值是 `19`（step 20 返回后的进度点）。
- 之后进程未从 `finit_module` 返回、设备重启；日志里缺少 step21 之后的 KSUINIT 行，原因是 monitor 的 ksu-live 写入每 16 条才 fsync，panic 把最后几行丢了；而进度文件每条 fsync，所以进度 19 保留了下来。
- 结论：init 已经到达 step20；问题集中在 step20 之后（OPPO 专用 vendor patch、active hooks 干扰、或 throne_tracker 等）。nova13 用“跳过 + 延后 hooks + 细粒度进度 + 即时 fsync”把范围切到单步可定位。

## 当前文件 / 部署位置

工作区 `/sdcard/dsh/ghostlock54-vivo-y53s/`：
- `ghostlock54.nova13`、`kernelsu.nova13.ko`、`run_nova13.sh`
- `ghostlock54.nova14`、`kernelsu.nova14.ko`、`run_nova14.sh`
- `ghostlock54.nova15`、`kernelsu.nova15.ko`、`run_nova15.sh`
- `PROGRESS-NOVA.md`（本文件）、`NOVA13-NOTES.md`、`NOVA14-NOTES.md`、`NOVA15-NOTES.md`
- `aisupass/5.4.210-qgki-g00584b632cf5-dirty.conf`（带注释的 GhostLock profile）
- `AISUPASS-PROFILE-Y53S.md`（profile 字段推导与限制说明）
- 另复制一份到 `/sdcard/Download/Y53s-5.4.210-ghostlock.conf` 便于 Aisupass 选文件导入

设备 `/data/local/tmp/`（已通过 adb-shell 部署）：
- `ghostlock54.nova13`、`kernelsu.nova13.ko`、`run_nova13.sh`
- `ghostlock54.nova14`、`kernelsu.nova14.ko`、`run_nova14.sh`
- `ghostlock54.nova15`、`kernelsu.nova15.ko`、`run_nova15.sh`
- 运行时会生成：`nova13.log` / `nova14.log` / `nova15.log`、`ksu-live.log`、`ksu-progress.log`

## 下一步（按顺序）

1. **需要用户在手机 Termux 执行：**
   ```sh
   sh /data/local/tmp/run_nova15.sh
   ```
   nova15 在 lite 模式跳过 track_throne，直接用已确认的 uid=10588 和当前 APK 路径完成 manager Crown，目标是先让 init 走到 99 并验证 ksu_driver fd。
2. 随后读取 `/data/local/tmp/nova15.log`、`ksu-live.log`、`ksu-progress.log`。
3. 若 nova15 走完 `KSUINIT: 99 init done`：
   - `adb-shell am force-stop com.sukisu.nova`
   - 用 `/app/launch?pkg=com.sukisu.nova` 启动 Nova
   - 检查 ksu-live.log 是否出现 `ksu54: setresuid ... mgr_appid=10588`、`manager uid matched, install fd`、`ksu fd installed`、`Crowning manager: uid=10588`
4. 若仍重启：用 `ksu-progress.log` 最后一个值定位所在函数（nova15 进度点 269/278/279、24、250、260~268、261、99；见 `NOVA15-NOTES.md`）。
5. Aisupass 路线：先完成 ADB shell（uid 2000，Seccomp=0）预检，再导入 profile 实跑 W1/W2/W3；详见 `AISUPASS-PROFILE-Y53S.md`。

## 关键坑（累计）

1. **`patch_reloc.py` 必须每次跑**：本内核 `struct module.init` 在 0x188（不是 0x180），否则 `do_init_module` 直接跳过 init，`initstate` 仍是 live。
2. **模块参数名**：必须 `module_param_named(lite, ...)`；否则 ghostlock 传 `lite=1` 会被内核忽略。
3. **step09 selinux_hide_init 卡死**：5.4 路径在 `security_read_policy/policydb_read` 卡住 → lite 跳过。
4. **step11 supercalls_init**：OPPO/旧内核相关 kprobe 逻辑，lite 跳过。
5. **step20 hooks 装得太早**：任何进程在 init 未完成时触发 exec/stat/faccessat/setresuid 都可能进未初始化路径 → nova13 延后到 tail。
6. **step21 patch_vendor_root_check 是 OPPO ColorOS 专用**（`oplus_root_check_succ` / `oplus_invoke_syscall`），vivo 不应执行 → lite 跳过。
7. **监控日志要即时 fsync**：否则硬重启会丢最后几行，误判卡点。
8. **task_struct/cred 有 `__randomize_layout`**：不能从其他 5.4 构建的源码推算字段偏移，必须从设备 vmlinux 反汇编逐字段确认。

## 补充（19:55）：Aisupass profile 路由修正

- 通过设备反汇编确认 Y53s 5.4 的 `rt_mutex_waiter` 为老布局：tree_entry@0x00、pi_tree_entry@0x18、task@0x30、lock@0x38、prio@0x40、deadline@0x48（无 wake_state/ww_ctx）。
- Aisupass select 路由 non-compact 分支按 6.6 布局写 task@0x50，与本机不符；compact 分支的 task@0x30/lock@0x38 对齐，因此 profile 改为 `route { select_stack { compact_waiter = 1; waiter_shift = 3 } }`。
- `waiter_shift=3` 来自本机栈帧：futex stale waiter = P-0x238；pselect stack_fds = P-0x260；差 0x28 = 5 long；路由 compact 表从 word2 对应 waiter+0x00 → waiter 基址=stack_fds+0x10+8*shift，解得 shift=3。
- 已知残余偏差：compact 分支在 0x40 写 (prio<<32|3)，本机读成 prio=3（非 140）；5.4 无 wake_state，W1/W2 是否因此失败需真机日志。

## 补充（22:06）：nova14 真机结果与 nova15

- 2026-12-27 20:42 用户实跑 nova14：nova14.log 证明 exploit 成功（uid=0、init_cred、SELinux permissive）；ksu-live.log 最后一行 `KSUINIT: 25 track_throne`；ksu-progress.log 为 `2 / 4 / 270`；随后黑屏硬重启（bootreason HARD/PS_HOLD/NONE）。没有 KSUINIT: 26 / 99。
- 定位：崩溃/卡死发生在 `track_throne()` 阶段（270 入口之后）。nova14 的 hook 最小化与 euid 门控尚未执行到，未获验证。
- nova15：lite=1 时跳过 `track_throne(false)`，直接 `ksu_set_manager_appid(10588)`，并用当前 APK 路径 `/data/app/~~YXk7sUZ_EDu-Gn5G3i_nLA==/com.sukisu.nova-nrRImnwAWFLDbySjlmKGFA==/base.apk` 调用 `ksu54_set_ksud_path_from_apk`；新增进度 269/278/279。
- nova15 产物：ghostlock54.nova15（562200 B，md5 021175eec73d0f9965d367d7daafd010）、kernelsu.nova15.ko（394040 B，md5 9b76dda4e2c5763529e867bbd0f917c7）、run_nova15.sh；CRC 157/157、reloc 0x188；已部署 /data/local/tmp。
- 已知限制：uid=10588 与 APK 路径是当前安装值；管理器更新/重装后需调整。track_throne 根因（packages.list 读取/扫描）尚未完全查清，先绕开验证主链路。
