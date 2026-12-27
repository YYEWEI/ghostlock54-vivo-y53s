# nova13 构建说明（2026-12-27）

## 基线
- 从 `/tmp/nova12` 复制为 `/tmp/nova13`（源码树 `/tmp/nova13/kernelsu/src/kernel`）。
- 工具链：`/tmp/llvm11/clang+llvm-11.1.0-aarch64-linux-gnu/bin` + `LD_LIBRARY_PATH=/tmp/llvm11lib`；KernelSU 版本 35000，包名 `com.sukisu.nova`。

## 改动（带注释）
1. `core/init.c`
   - lite=1 时跳过 `ksu54_patch_vendor_root_check()`（OPPO 专用）。
   - step20 的 `ksu_syscall_hook_manager_init()` 不再安装 table hooks；在 step25/feature_apply 后新增：
     `KSUINIT: 27 install_syscall_hooks (deferred)` → `ksu54_install_table_hooks()`。
   - 增加进度点：
     - 20: step21 结束
     - 201/220/230: step22/23/24 入口
     - 240/250/260: track_throne / feature_apply / install hooks 入口
     - 261: init 末尾完成
     - 99: init done（原有）
2. `hook/syscall_hook_manager.c`
   - KSU_54 分支只做 `ksu_setuid_hook_init()` / `ksu_sucompat_init()`，打印 `ksu54: syscall hooks deferred to init tail`。
3. `hook/ksu54_hooks.c`
   - `ksu54_install_table_hooks()` 内每个 hook 安装前后写进度：262(开始) 263(execve前) 264(execveat前) 265(newfstatat前) 266(faccessat前) 267(setresuid前) 268(全部完成)。
4. `manager/throne_tracker.c`
   - `track_throne` 进度点：270(入口) 271(读完 packages.list) 272(决定 rescan) 273(search 前) 274(search 后) 275(prune 前) 276(prune 后) 277(退出)。
5. `infra/file_wrapper.c`
   - `ksu_file_wrapper_init`：280(入口) 281(完成)。
6. `policy/feature.c`
   - `ksu_feature_apply_forced`：290(入口) 291(完成)。
7. `include/compat54.h`
   - 声明 `void ksu54_progress_mark(int value);`（非 5.4 构建自动 no-op）。
8. `gl/src/main.c`（ghostlock54）
   - monitor 每批 /dev/kmsg 立即 `fsync(out)`，并将进度轮询从每 20 次改为每 4 次（约 2ms 级）。

## 构建命令

```sh
export PATH=/tmp/llvm11/clang+llvm-11.1.0-aarch64-linux-gnu/bin:$PATH
export LD_LIBRARY_PATH=/tmp/llvm11lib:$LD_LIBRARY_PATH
make -C /tmp/glsrc/ghostlock54-OPPO-Reno7-5G-main/kernel \
  M=/tmp/nova13/kernelsu/src/kernel src=/tmp/nova13/kernelsu/src/kernel \
  ARCH=arm64 CC=clang LD=ld.lld AR=llvm-ar NM=llvm-nm OBJCOPY=llvm-objcopy \
  OBJDUMP=llvm-objdump STRIP=llvm-strip \
  KSU54_KSU_VERSION=35000 KSU_PACKAGE_NAME=com.sukisu.nova KSU_EXPECTED_SIZE=0x35c \
  KSU_EXPECTED_HASH=947ae944f3de4ed4c21a7e4f7953ecf351bfa2b36239da37a34111ad29993eef modules
cd /tmp/nova54
python3 patch_crc.py  /tmp/nova13/kernelsu/src/kernel/kernelsu.ko /tmp/nova13/kernelsu.crc.ko
python3 patch_reloc.py /tmp/nova13/kernelsu.crc.ko /tmp/nova13/kernelsu.fixed.ko
python3 check_crc.py  /tmp/nova13/kernelsu.fixed.ko   # 157/157
llvm-strip --strip-debug -o /tmp/nova13/kernelsu.nova13.ko /tmp/nova13/kernelsu.fixed.ko
mkdir -p /tmp/nova13/embed && cp /tmp/nova13/kernelsu.nova13.ko /tmp/nova13/embed/kernelsu.ko
(cd /tmp/nova13/embed && llvm-objcopy -I binary -O elf64-littleaarch64 -B aarch64 kernelsu.ko kernelsu_ko.o)
cd /tmp/nova13/gl/src
aarch64-linux-musl-gcc -O2 -pthread -static -no-pie -idirafter /tmp/kinc \
  -o /tmp/nova13/ghostlock54.nova13 *.c /tmp/nova13/embed/kernelsu_ko.o
```

## 产物
- `/tmp/nova13/kernelsu.nova13.ko`：393312 B，md5 `fa74234fdf18599cbc634ccbd897a096`
- `/tmp/nova13/ghostlock54.nova13`：561464 B，md5 `eb3f2221dfed99e4449783f673feaac3`
- CRC：157/157 与设备一致；this_module init reloc 0x188 ✔
- 设备部署：`/data/local/tmp/{ghostlock54.nova13,kernelsu.nova13.ko,run_nova13.sh}`

## 设备端运行
```sh
# 在手机 Termux（经 rish 进入 uid 2000 shell）：
sh /data/local/tmp/run_nova13.sh
```
脚本会输出：id、nova13.log tail、ksu-progress.log、ksu-live.log tail、root 视角的 /proc/iomem（Kernel code/System RAM）、/proc/cmdline。

## 预期输出现场判读
- 进展到 `KSUINIT: 22 throne_tracker_init`：进度 21 或 201/220 出现。
- 进展到 `KSUINIT: 25 track_throne`：进度 240；search 见 273/274；prune 见 275/276。
- 进展到 `KSUINIT: 27 install_syscall_hooks (deferred)`：进度 260；每个 hook 见 263~268；完成 261。
- 最后 `KSUINIT: 99 init done` / 进度 99：init 完整结束，下一步重启 Nova 验证 fd。
- 若停在某个进度值：对应函数见上表；watchdog 20s 黑屏重启属预期失败表现。

## 风险 / 注意
- kernel 有 QCOM watchdog 20s，init 卡住就会重启；每次开机只能跑一次 exploit。
- 不要 `kill -9` 保活的 ghostlock54；不要 `rmmod kernelsu`（sys_call_table 钩子未恢复）。
- 当前 ksu-live 的 `KSUINIT: 27` 是 nova13 新编号；原 step 21~26 仍保留日志序号，便于与旧版本对比。
