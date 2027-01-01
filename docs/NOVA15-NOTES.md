# nova15 构建说明（2026-12-27 22:06）

## 背景
nova14 在 2026-12-27 20:42 真机运行：root exploit 成功，init 走到 KSUINIT: 25 track_throne，ksu-progress 最后为 270，随后黑屏硬重启；没有 KSUINIT: 26 / 99。崩溃范围在 track_throne。

## nova15 改动（仅 lite=1 生效）
- core/init.c：
  - 引入 manager/manager_identity.h。
  - 在 boot_completed=true 后，如果 ksu54_lite=1，跳过 track_throne(false)，改为：
    1) 打印 KSUINIT: 25 lite manager fallback uid=10588
    2) 进度 269
    3) ksu54_set_ksud_path_from_apk("/data/app/~~YXk7sUZ_EDu-Gn5G3i_nLA==/com.sukisu.nova-nrRImnwAWFLDbySjlmKGFA==/base.apk")
    4) 进度 278
    5) ksu_set_manager_appid(10588)
    6) 进度 279
    7) 打印 KSUINIT: 25 lite crown done mgr=%d apk_ret=%d
  - 之后继续原流程：进度 24 → 250 feature_apply_forced → hooks 安装 → 99 init done。
  - 非 lite 模式仍调用 track_throne(false)。
- 目的：绕开 track_throne 读取 /data/system/packages.list / 扫描 /data/app 的不确定路径，先验证 manager Crown → setresuid hook → ksu_driver fd 的链路。
- 已知限制：uid=10588 与 APK 路径是当前安装值，管理器更新/重装后可能变化；这是 lite 临时兜底，不是最终实现。

## 产物
- ghostlock54.nova15：562200 B，md5 021175eec73d0f9965d367d7daafd010
- kernelsu.nova15.ko：394040 B，md5 9b76dda4e2c5763529e867bbd0f917c7
- CRC：157/157；this_module init reloc：0x188
- 已部署：/data/local/tmp/ghostlock54.nova15、kernelsu.nova15.ko、run_nova15.sh

## 运行（一键，自动同步产物）
在 Termux 的 rish / adb shell 里：

sh /sdcard/dsh/ghostlock54-vivo-y53s/run_nova15.sh

脚本会自己把 ghostlock54.nova15 / kernelsu.nova15.ko 从 /sdcard 拷到 /data/local/tmp（所以不再依赖手工 push），
跑完 exploit+模块后轮询 ksu-live.log 最多 40s 找 KSUINIT: 99，然后 force-stop + 重开 com.sukisu.nova，
最后汇总：su2 -c id、manager 侧 Crowning/fd 证据、nova15.log 尾部。
旧的 /data/local/tmp/run_nova15.sh 仍可用，但不会自动同步产物。

## 预期日志
- ksu-live.log：KSUINIT: 25 lite manager fallback uid=10588 → ksu54: ksud path -> ... → KSUINIT: 25 lite crown done mgr=10588 apk_ret=0 → KSUINIT: 26 feature_apply_forced → KSUINIT: 99 init done
- ksu-progress.log：... 269, 278, 279, 24, 250, 260..268, 261, 99
- 若重启，按最后一个进度定位：
  - 269 之前：track_throne 调用前（极小）
  - 269~278：kern_path/ksud path
  - 279~250：ksu_set_manager_appid/唤醒
  - 250~261：feature/hook 安装
  - 99 后：hooks 被触发
