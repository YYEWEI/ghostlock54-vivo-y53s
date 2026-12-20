# GhostLock54 — vivo Y53s (SM4350 / 骁龙480) 临时 root

基于 **CVE-2026-43499**（futex PI 越界写）的 vivo Y53s 5G（PD2111 / V2111A，骁龙480 SM4350）临时 root 移植，内核 `5.4.210-qgki-g00584b632cf5-dirty`（非 GKI）。

本仓库在原 [qunbot/ghostlock54-OPPO-Reno7-5G](https://github.com/qunbot/ghostlock54-OPPO-Reno7-5G) 移植基础上，完成 vivo Y53s 适配，并新增一套基于 Unix socket 的临时 root 通道（`su/`）。

## 状态

- ✅ 内核偏移 / 泄漏窗口全部从真机内核反推验证
- ✅ leak-only 只读验证通过（KASLR / task / cred / selinux）
- ✅ 临时 root：`uid=0`、全 capability、`u:r:kernel:s0`、SELinux permissive
- ✅ KernelSU 模块 `finit_module` 加载成功（`/sys/module/kernelsu` 存在）
- ✅ Unix-socket su：`/data/local/tmp/su -c id` → `uid=0(root)`
- ⚠️ KernelSU-Next Manager 仍显示"未集成"：5.4 非 GKI 的 late-load 驱动 fd 限制（见 docs/）

## 快速开始

```sh
# 把 release/ 下的 ghostlock54、kernelsu.ko、su/ 下的 su、sud 放进 /data/local/tmp/ 并 chmod 755
cp release/ghostlock54 /data/local/tmp/
cp release/kernelsu.ko /data/local/tmp/
cp su/su su/sud /data/local/tmp/
chmod 755 /data/local/tmp/ghostlock54 /data/local/tmp/su /data/local/tmp/sud

# 验证泄漏（只读，不改内核）
/data/local/tmp/ghostlock54 --leak-only

# 拿临时 root（弹 root shell）
/data/local/tmp/ghostlock54 -s

# 启动常驻 root su 服务（每次开机仅一次）
/data/local/tmp/ghostlock54 -s /data/local/tmp/sud > /data/local/tmp/sud.log 2>&1 &
/data/local/tmp/su -c id
```

## 目录结构

- `src/` — ghostlock54 exploit 源码（leak / futex PI / ksu 加载）
- `module/` — KernelSU 模块（stripped ko）
- `su/` — Unix-socket root 通道：源码、编译脚本、说明
- `release/` — 已编译成品（ghostlock54、kernelsu.ko）
- `docs/` — 适配过程、交接与进度文档

## ⚠️ 警告

- 仅用于**自有或明确授权**的设备。
- 每次开机只能成功运行一次 exploit：内核会留 PI 残留，重复运行会 panic 重启。
- 不要 `kill -9` 保活的 ghostlock54 进程。
- 恢复内核状态只能靠重启。
- su socket 权限开放，任何本地进程可拿 root，仅限调试。

## 许可证

本项目采用 **GPL-3.0** 许可证，详见 [LICENSE](LICENSE)。
上游 KernelSU 相关代码遵循其各自的 GPL-2.0/GPL-3.0 声明。