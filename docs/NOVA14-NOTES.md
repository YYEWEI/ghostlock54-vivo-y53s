# nova14 构建说明（2026-12-27 20:06）

## 定位
nova13 已解决“init 尾部流程 + 延后 hooks”；nova14 在此基础上做**最小 hook 集**与**减少热路径 SELinux 慢检查**，提高 init 完成后不立即被 hook 调用拖崩的概率，优先用于“让 SukiSU Nova 先识别为已安装”。

## 相对 nova13 的改动（带注释）
1. `core/init.c`
   - `ksu54_lite` 去掉 static，供 `ksu54_hooks.c` 读取；参数名仍为 `lite`。
2. `include/compat54.h`
   - 在 KSU_54 区声明 `extern int ksu54_lite;`。
3. `hook/ksu54_hooks.c`（lite=1 时）
   - 只安装：`__NR_execve`、`__NR_execveat`、`__NR_setresuid`
   - 暂缓：`__NR_newfstatat`、`__NR_faccessat`
   - 原因：stat/faccessat 是系统最热 syscall，只用于 app 的 `su` 兼容；管理器拿 `ksu_driver` fd 依赖 setresuid hook，启动自带 ksud 依赖 execve/execveat hook，先保证这两条。
4. `hook/syscall_event_bridge.c`
   - execve hook 中 `current_is_init(current_cred())` 前增加 `current_euid().val == 0`。
   - 原因：lite 模式跳过了 `cache_sid()`，`cached_init_sid=0`，`current_is_init()` 会走 `security_secid_to_secctx()` 字符串慢路径；普通 app exec 不可能持有 init_cred，加 euid==0 门控避免每次 exec 都走该慢路径。

## 构建命令（同 nova13，仅路径改写）
```sh
export PATH=/tmp/llvm11/clang+llvm-11.1.0-aarch64-linux-gnu/bin:$PATH
export LD_LIBRARY_PATH=/tmp/llvm11lib:$LD_LIBRARY_PATH
make -C /tmp/glsrc/ghostlock54-OPPO-Reno7-5G-main/kernel \
  M=/tmp/nova14/kernelsu/src/kernel src=/tmp/nova14/kernelsu/src/kernel \
  ARCH=arm64 CC=clang LD=ld.lld AR=llvm-ar NM=llvm-nm OBJCOPY=llvm-objcopy \
  OBJDUMP=llvm-objdump STRIP=llvm-strip \
  KSU54_KSU_VERSION=35000 KSU_PACKAGE_NAME=com.sukisu.nova KSU_EXPECTED_SIZE=0x35c \
  KSU_EXPECTED_HASH=947ae944f3de4ed4c21a7e4f7953ecf351bfa2b36239da37a34111ad29993eef modules
cd /tmp/nova54
python3 patch_crc.py  /tmp/nova14/kernelsu/src/kernel/kernelsu.ko /tmp/nova14/kernelsu.crc.ko
python3 patch_reloc.py /tmp/nova14/kernelsu.crc.ko /tmp/nova14/kernelsu.fixed.ko
python3 check_crc.py  /tmp/nova14/kernelsu.fixed.ko   # 157/157
llvm-strip --strip-debug -o /tmp/nova14/kernelsu.nova14.ko /tmp/nova14/kernelsu.fixed.ko
mkdir -p /tmp/nova14/embed && cp /tmp/nova14/kernelsu.nova14.ko /tmp/nova14/embed/kernelsu.ko
(cd /tmp/nova14/embed && llvm-objcopy -I binary -O elf64-littleaarch64 -B aarch64 kernelsu.ko kernelsu_ko.o)
cd /tmp/nova14/gl/src
aarch64-linux-musl-gcc -O2 -pthread -static -no-pie -idirafter /tmp/kinc \
  -o /tmp/nova14/ghostlock54.nova14 *.c /tmp/nova14/embed/kernelsu_ko.o
```

## 产物
- `kernelsu.nova14.ko`：393520 B，md5 `184988ca1efc7a3af3514403450625b4`
- `ghostlock54.nova14`：561672 B，md5 `3ef07dcff95abd4124b0dc1c85cee9d5`
- CRC：157/157 ✔；this_module init reloc 0x188 ✔
- 设备部署：`/data/local/tmp/{ghostlock54.nova14,kernelsu.nova14.ko,run_nova14.sh}`

## 运行
```sh
sh /data/local/tmp/run_nova14.sh
```

## 预期输出与判读
- 进度 260/262/263/264/265→267/268/261：说明 hook 安装流程；lite=1 时不会有 `patch syscall 79/48`，应看到 `ksu54: lite=1, skip newfstatat/faccessat hooks`。
- `KSUINIT: 99 init done` + 进度 99：init 完整结束。
- 重启 Nova 后看 `ksu-live.log`：`Crowning manager: uid=10588`、`ksu54: setresuid old=... new=10588 mgr_appid=10588`、`manager uid matched, install fd`、`ksu fd installed`。
- 若 init 完成后仍重启：看最后一个进度值定位；如果是 268/261 之后、无 setresuid 日志，说明 hook 被其他进程触发，下一步可再减少 hook（只留 setresuid）或抓完整 kmsg。
