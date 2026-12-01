# Kindle 7 → React UI（KPP）移植项目 · 工作记忆

> 建立于 2026-11-21。上一份交接来自 `/home/Daniel/Downloads/kindle_k7_react_ui_项目交接.md`，
> 本文档修正了其中已过时/不准确的部分，并以本机实际情况为准。

---

## 1. 设备与现状（用户 2026-11-21 确认）

| 项 | 值 |
|---|---|
| 机型 | Kindle 7（2014，第 7 代，K7），序列号 `90C60606439408MS`，主板 `Wario` / `bourbon` |
| 固件 | 5.12.2.2（`038-juno_120202_bourbon_wario-379151`） |
| 越狱 | **WinterBreak 2**（jb.sh v2.x），开发密钥已装（`/etc/uks/pubdevkey01.pem`） |
| 恢复环境 | 无 KUAL/MRPI/hotfix；**已自建 SSH**（见 3.5，2026-11-21 实测可用） |
| 已有 | KPM（`/var/local/kmc/bin/kpm` → `kindlepw2`）、KOReader、kterm |
| 串口 | **没有** 1.8V USB-TTL |
| 电脑环境 | Linux，python3/git/make/gcc/zig 0.16；缺 squashfs-tools |

### 1.1 探针实测（2026-11-21，原始报告 `reports/k7_report.txt`）

| 项 | 实测值 | 影响 |
|---|---|---|
| CPU | i.MX6 SoloLite，Cortex-A9，VFPv3，NEON | 与 PW3 同 SoC |
| **RAM** | **254,828 kB ≈ 256 MB**（不是 512 MB！） | ⚠ KPP/React Native 内存风险高 |
| glibc | **2.20**（`libc-2.20.so`） | 5.13.7 大概率同为 2.20，ABI 有利 |
| libstdc++ | 6.0.20 | 同上 |
| rootfs | `/dev/mmcblk0p1` 450 MB，ext3 **ro**，**剩 109.7 MB** | `/app` 必须 < ~100 MB |
| `/var` | tmpfs 32 MB（剩 26 MB） | 不能放大文件 |
| `/var/local` | 62 MB，剩 21 MB，权限 0777 | SSH 认证目录不能放这里 |
| `/mnt/us` | 3.0 GB，剩 2.7 GB | 测试/缓存都放这 |
| 现有 UI | Xorg + `awesome`(WM) + `cvm`(Java framework) | KPP 可作为新 X client 并存 |
| `/app` / `/usr/local` | **都不存在** | 需从 5.13.7 整目录移植 |
| 分区 | p1 450M rootfs / p2 64M / p3 64M var-local / p4 3G user | 与 PW2 同代布局 |

> **重要修正**：原交接里“K7 是 512MB RAM”是错的。实测只有 256MB，
> 和 KV 教程里警告的“256MB 跑 React UI 会不稳”是同一档。
> 这不代表不能跑，但意味着：**必须做内存余量测试，且不能同时开太多服务**。

### 关键结论：不需要 SSH 也能干活

WinterBreak 2 自带 **SH_Integration**：把任意 `.sh` 放进 `/mnt/us/documents/`，
它会像书一样出现在书库，点一下就以 **root** 执行。
所以本项目第一阶段的“探针 + 文件落地”全部走 **scriptlet**，不依赖 SSH/KUAL/MRPI。

> 硬规则：**在改 `/etc/upstart` 或替换 UI 之前，必须先建立可用的 SSH 恢复通道**。
> 现已完成：自建静态 dropbear（见 3.5），2026-11-21 实测 `root@192.168.1.47` 可登录。
> 在给它加开机自启并重启验证之前，仍然不做 KPP 自启。

---

## 2. 对原交接文件的重要修正

### 2.1 React UI 不是 `/usr/local/arxiv`

原文件列出的 `/usr/local/arxiv/{bin,lib,assets}` 是**推测，不正确**。

5.13.7+ 的新界面叫 **KPP**（Kindle Plus/Presentation Platform），是 **React Native + Hermes** 应用：

```
/app/bin/KPPMainApp            # 启动器/主程序
/app/bin/KPPMainAppV2          # 新主页进程（ps 里可见）
/app/KPPMainApp/js/KPPMainApp.js.hbc   # Hermes 字节码（界面逻辑）
/app/KPPMainApp/locale/.../mainapp.mo  # 文案
/app/lib/libKSDKLibrary.so     # 原生 UI/书库库
/app/kpp_app_cmds.json         # 搜索栏命令表
/etc/upstart/kppmainapp.conf   # 开机任务
```

- KPP 只负责**主页 + 书库 + 商店外壳**；阅读器仍是 Java framework（`cvm`）。
- 5.12.2.2 上**没有 `/app`**，整个目录都要从 5.13.7 rootfs 移植。
- 旧 UI 的进程是 `framework`(cvm) + `pillow`(WebKit)，两套界面可以并存于同一 Xorg，
  这给“先手动跑起来看看”提供了低风险测试空间。

### 2.2 分区/文件系统：rootfs 默认为只读 ext3，可 `mntroot rw`

rootfs 不是 squashfs，写入需要：
```sh
mntroot rw
# ...写文件...
mntroot ro
```
持久化可行，但要先确认 **K7 rootfs 剩余空间**（KPP 的 `/app` 可能几十 MB）。
社区已知 **PW2 的 rootfs 比 PW3/KV 小**，K7 与 PW2 同代，极可能也偏小 —— 探针必须先量。

### 2.3 `/app` 的 ABI 风险是头号未知数

KPP 原生库依赖固件里的 glibc/libstdc++。K7 5.12.2.2 若 glibc 太老，
`libKSDKLibrary.so` 会报 `GLIBC_2.xx not found`。
探针会导出 K7 的 glibc 符号版本；5.13.7 rootfs 里再比对。
**不要**为了跑 KPP 去替换 `/lib`（会连锁破坏整个系统）。

### 2.4 分辨率问题依旧存在

K7 600×800 @167ppi，KPP 布局按 300ppi 设计。即便跑起来，也可能出现
字号过大、卡片被裁、点击热区错位。这是“体验”层面的问题，不是能不能启动的问题。

---

## 2.5 P2 试跑结果（2026-11-21）—— 重要结论

已把 5.13.7 的 `/app`（44MB，含 5.13.7 的 `libwinMgrUtils.so.1`）
放到 `/mnt/us/kpp/app`，bind mount 到 `/app`，手动启动 KPP。

### 成功的部分

| 项 | 结果 |
|---|---|
| `/app` 体积 | **37MB**（rootfs 剩 109MB，空间够）✅ |
| KPP 二进制执行 | 正常，依赖全部解析 ✅ |
| glibc ABI | 最高只需 2.12，K7 是 2.20 ✅ |
| Hermes / React Native | 正常加载并执行 JS ✅ |
| KPP chrome | 顶栏（600×64）+ 底栏（600×90）正常显示 ✅ |
| 内存 | KPP RSS 仅 **25MB**，256MB 内存不是瓶颈 ✅ |
| RN 内容渲染能力 | 用 `KPPSimpleLauncher` 跑 `/app/tools/DemoApp` **成功显示完整交互界面** ✅（截图 `reports/kpp_demoapp.png`） |

### 卡住的部分

KPP 的主内容窗口始终是 `10x10 IsUnMapped`（StaticGray），
无论 `KPP_HOME` 还是 `KPP_LIBRARY`，都只画 chrome、不画内容。

日志证据：

```
Received app state changed event ... viewName: ERROR
Property lastChromeConfig setter failed on: com.lab126.chromebar
Failed to get lipc property: activeView for receiver: com.lab126.appmgrd
```

结论：**5.12 的 `appmgrd` / `winmgr`(awesome) 缺少 KPP 需要的窗口生命周期 API**
（`activeView`、view 状态、把应用窗口 map 出来的机制）。
KPP 在等 winmgr 创建/映射内容窗口，5.12 的 winmgr 不会做这件事。

尝试过但无效：

- 用 5.13.7 的 `libwinMgrUtils.so.1` 替换 → 解决了 `win_mgr_utils_set_lightbox_flag` 崩溃，但窗口仍不出现
- 手动 `XMapWindow` + resize 那个 10×10 helper → **全白屏**（它只是 IPC helper，不含 UI），已恢复
- 用 `KPPSimpleLauncher` 直接加载 `KPPMainApp.js.hbc` → JS 能加载，但宿主缺少 KPP 原生模块，不渲染
- `appmgrd start` 在 KPP 未注册时 → 弹「应用程序错误」，弹窗会一直停留（已知坑）

### 因此

只移植 `/app` 的“路 B”**到 chrome 层为止**，无法得到完整新主页。
要真正的 React UI，需要连 **winmgr/appmgrd 这一层**一起换，也就是完整固件 —— 即跨刷。

---

## 2.6 KPP Chrome 混合运行（2026-11-21 最新状态）

这是目前最好的形态：**旧 Java 主页保持 active 提供内容，KPP 作为 chrome 叠在上面**。

| 项 | 状态 |
|---|---|
| 新搜索栏（Search Kindle / 购物车 / 三点菜单） | ✅ 显示正常（`chromeState=0`） |
| 底部 Home/Library 栏 | ✅ `chromeState=1` + 移到 y=710 后正常显示（Home/Library 新底栏） |
| 书城 | ✅ `app://com.lab126.store/?source=pillow` 可打开 Amazon Kindle Store；内容仍是 5.12 mesquite 旧商店 |
| 新标题 YOUR LIBRARY / YOUR READING LISTS | ✅ 显示（实际由旧 Java 主页绘制） |
| 点击搜索框 | ⚠ KPP 收到事件，创建 `KPPTextInput` + `kppFullScreenSearch`（600×744），但窗口不可见/不可输入 |
| 输入路由 | ❌ 触摸仍被旧主页的隐藏搜索栏吃掉；KIWI 的 `kiwi_dump` 不列 KPP 窗口 |
| 崩溃 | ✅ 已用 `libgtkcompat.so` 补掉 `gtk_entry_set_placeholder_text` |

### 关键发现

- `com.lab126.winmgr chromeState`：5.12 上 **0 = 降下 chrome，1 = 抬起 chrome**。
  底栏需要 `chromeState=1`；顶栏搜索框在两种状态下都在（见 2.7 的修正）。
- `focusChrome` 可以写入 KPP 顶栏名字，但不改变 KIWI 的触摸分发。
- KPP 的窗口本质是 X client，5.12 的 `awesome` / KIWI 不把它们注册为可交互窗口；
  因此 **XRaiseWindow / 重置 input shape / XSetInputFocus 都无效**。
- 搜索覆盖层 `kppFullScreenSearch` 是 600×744、Depth 8、IsViewable，但内容不可见；
  说明窗口已创建，只是没有被合成/置顶或被 WM 管理。

### 可复现脚本

```
device/KPP_Start.sh   # 确保旧主页 active → 起 KPP → chromeState 1 → focusChrome → 移底栏
device/KPP_Stop.sh    # 杀 KPP/daemon → 回旧主页
```

依赖 `/mnt/us/kpp/` 下：`app/`、`libgtkcompat.so`、`xmap3`、`xraise`、`liptrace.so`。

### 2026-11-21 深夜：输入打通 + 搜索层跑通 + 搜索后端失败

**好消息**

- 找到输入被吃的原因：旧 Java 搜索栏 `L:C_N:searchBar_ID:system`（600×59，y=32）正好压在 KPP 顶栏下面。
  `XUnmapWindow` 掉它之后，真实触摸能进 KPP 顶栏。
- 点搜索框 → `kppFullScreenSearch`（600×744）正常弹出，Recent Searches、键盘、Clear history、X 关闭都可用。
  截图：`reports/kpp_search_ui.png`
- 关闭 X 后，KPP 的搜索层/键盘会以 “IsViewable 但内容隐藏” 的僵尸窗口留在 X 里，
  继续吃掉后续触摸；**重启 KPP 可以恢复**。

**坏消息**

- 输入词后，全屏搜索自动关闭、词留在搜索栏，但没有结果；之后顶栏再次失去点击。
- 手动测试 `lipc-set-prop com.lab126.instantSearch searchRequest "kpm"` 也不会产生结果页，
  旧 Java `SearchResults` 窗口虽然 IsViewable，但内容是空的。
- 结论：**搜索的 UI 层可用，搜索后端（instantSearch → Java SearchResults/索引）在 5.12 上不工作**。
  这不是补一个符号能解决的，属于服务/Java 集成缺口。
- V2 实验：`chromeReleaseVersion=2` 能让日志显示 `chrome version = 2`，但 JS 立刻报
  `TypeError: Cannot read property 'GetCards' of null`（KPPWindow），5.13.7 的 React 主页依赖
  5.12 没有的 Java cards 服务，所以 V2 主页也起不来。

### 当前硬缺口（按优先级）

1. **搜索后端**：需要 5.13.7 的 `instantSearch`/SearchResults 集成，或把查询转发给旧 Java 搜索并让它显示结果
2. **底栏已解决**：`chromeState=1` + `xmap3 <bot> 0 710 600 90` 即可显示 Home/Library
3. **搜索关闭后的 chrome 状态复位**：可做 watchdog（检测 `kppFullScreenSearch` 变 UnMapped → 重启 KPP）
4. 完整 React 主页（V2）：需要 cards 服务，基本等于换整套固件

子 agent 的完整调研报告见本次会话记录；关键文件：
`extract/pw3_5.13.7/rootfs_full/etc/xdg/awesome/lab126LayerLogic.lua`、
`lab126_chrome_layer.lua`、`lab126_application_layer.lua`。

### 2.8 2026-11-22：V2（React 主页）失败根因分析

- V2 启动后 JS 崩在 `TypeError: Cannot read property 'GetCards' of null`（`in KPPWindow`）。
- `GetCards` 只存在于 KPP JS bundle（`KPPMainApp.js.hbc`），**不在任何 .so 里**——它是
  KPPWindow 原生对象暴露给 JS 的方法。V2 模式下 KPP 需要成为**前台 app 并持有自己的
  内容窗口**（经 winmgr 注册），5.12 的 winmgr 不会给 KPP 分配内容窗口 → KPPWindow 为 null →
  主页卡片列表第一帧就崩。
- 结论：**V2 主页在 5.12 上不可通过“补库”修复**——缺的不是符号，而是 winmgr 对 KPP 的
  内容窗口管理协议（5.13.7 的 `lab126LayerLogic.lua`/chrome layer 配套）。
  把整套 awesome lua + winmgr 移植过来等于换 WM，风险远超收益。
- 书城（store）同理且性价比更低：K7 的书城内容是 Amazon 服务器下发的网页
  （webreader/webkit 渲染），本地无 UI 可移植；KPP V2 store 也依赖同一套 KSDK 数据服务。
- 现有混合形态（KPP chrome + Java 内容 + lipcfake 导航 + watchdog）是“不跨刷”前提下的上限。

### 2.9 坑清单（勿重蹈）

1. `appmgrd start` 带 `?query` 的 URI（reader/viewRequest 等）→ "Unable to Open Item" 弹窗轰炸
   （5.12 注册表精确匹配）。**测试阅读器切换只能真机点击，不能用 lipc 模拟。**
2. 错误弹窗轰炸后 KPP chrome 内容会变空白（窗口 IsViewable 但内容空白）→ 唯一恢复方式是重启 KPP。
3. `xmap` 在恢复 unmapped 系统窗口时段错误 → 用 `xmapshow`（仅 XMapRaised）。
4. 从 Kterm/launcher 前台直接跑 ReactUI_On → chrome 层归属错误 → 白条。
   On 脚本已加前置检查（等待 activeApp==home）。
5. 旧 Java UI 切视图/进出阅读器会把 chromeState 拉到 0 → watchdog 轮询恢复（2s，闪烁）；
   事件驱动版 `chromed`（tools/）待 5.12 事件名确认后部署。
6. `lipc-wait-event` 需要显式事件名或 `*`；`appmgrd` 的事件名尚未确认（见 2.10）。

### 2.10 待验证（只读）

```sh
lipc-wait-event -s 10 -t -m com.lab126.appmgrd "*"   # 打开/退出阅读器时观察事件名
```

### 2.12 2026-11-22：白屏事故与全面重建（重要教训）

**事故链**：V2 崩溃 → core dump（单份 300-500MB，dmcc 收集器反复触发）→ 写入
拖垮 + 多个看门狗僵尸互相打架 → lipc handler 注册冲突 → 硬重启后 framework
拒启（永久白屏，USB MTP 可用）。

**恢复过程**：
1. `DISABLE_CORE_DUMP` 空文件放 U 盘根目录（社区技巧，禁 dump）
2. 无效 → `DO_FACTORY_RESTORE` 空文件放根目录 + 40 秒硬重启
3. framework 走恢复流程进入 OOBE —— **代价：越狱、SSH、kpp 全套、书籍全部清除**
   （社区文档称"不动用户数据"，实测为完整出厂重置，用户分区被重建）
4. 重打 WinterBreak 2 越狱 → 部署包恢复（见 redeploy/）

**教训（已固化为代码/流程）**：
- `ReactUI_Watchdog.sh` 加单实例锁（pidfile + kill -0）；`ReactUI_On` 启动前
  杀旧看门狗——此前每次 On 都堆一个新看门狗实例，今天 3 个僵尸并发是事故主因之一
- V2 实验一律先 `touch /mnt/us/DISABLE_CORE_DUMP`
- **`kpp/` 整目录在电脑上有完整备份**（redeploy/kpp/，app 37MB + 全部二进制/脚本）
  ——U 盘不再是唯一副本
- vfat 不支持符号链接：拷贝 kpp/app 必须用 `redeploy/flatten_kpp.py`
  （把 KPPMainApp → KPPMainAppV1 等链接转为实体文件）
- 重装/恢复后 `/var/local/CHROME_CONFIG` 会丢失，`ReactUI_On` 启动时需确保其存在
- **下次 V2 实验前必须检查**：看门狗单实例、dump 禁令、redeploy 包完整

**当前设备状态（重建后）**：V1 混合形态运行正常；越狱 WinterBreak 2 + KPM；
SSH key-only（host key 已更换，known_hosts 已更新）。

### 2.16 2026-11-23 深夜：交接速查（下次从这里开始，别重踩坑）

**当前设备状态**：V1 混合形态，正常。顶栏底栏在，书库正常。
- `/var/local/CHROME_CONFIG` = `isKPPChromeEnabled=true` + `chromeReleaseVersion=1`
- `/mnt/us/kpp/lipcfake.so` = **V1 安全版**（只有 activeView / kaf currentDisplayMode / appmgrd backButtonState 三个假值）
- `/mnt/us/kpp/app/KPPMainApp/js/KPPMainApp.js.hbc` = **原版**（md5 767a5fea…）
- 原版备份在 `/mnt/us/kpp/KPPMainApp.js.hbc.orig`
- GetCards 补丁版存在仓库 `patches/KPPMainApp.js.hbc.getcards-patched`（md5 8c8cbfd9…）

**已验证的 V2 能力**（想再试 V2 时直接用）：
1. 用**原始** `/app/bin/KPPMainApp`（不要用 KPPMainAppV1_r2/r3/r4 那些 DT_NEEDED 补丁版，它们会 abort）
2. 把 `patches/…getcards-patched` 覆盖到 `/mnt/us/kpp/app/KPPMainApp/js/KPPMainApp.js.hbc`
3. 环境：`OPENSSL_armcap=1`，`LD_PRELOAD=/mnt/us/kpp/libgtkcompat.so:/mnt/us/kpp/lipcfake.so`
4. `chromeReleaseVersion=2`
→ 结果：顶栏 "Search Kindle" + 底栏 Home|Library + 三点菜单全部正常，**内容区空白**。
   点 Library 会 `TypeError: Cannot read property 'Eink' of null` 白屏（正常，缺模块）。

**血泪坑清单（务必先看）**：
1. **`lipcfake` 必须分版本**：V1 用 `tools/lipcfake.so`（V1 安全版）；
   V2 实验才可用 `tools/lipcfake_v2.c`。用错版本会让 V1 的 JS 卡死在
   `RemoveFromLibraryMiddleware`（表现为日志半行截断、线程全睡、chrome 不创建）。
   这是 2026-11-23 折腾一整天的真凶。
2. **`GetCards` 的返回值是被丢弃的**！真实契约是 `GetCards(){ emit('HomeLoad',{cards:[…]}) }`。
   所以“让 GetCards 返回真书目”这条路走不通；要喂数据必须发 `HomeLoad` 设备事件。
3. **崩溃调用是 `NativeModules.UIDataProvider.GetCards()`**，不是 SidekickDataProvider。
   hbc 里 `GetCards` 仅 2 处：`Fn#4292`、`Fn#4295`。
4. **改 hbc 必须重算末尾 20 字节 SHA-1**，否则加载失败。
5. **不要用 DT_NEEDED 替换二进制**（rnshim3 那套）：loader 能加载但 RN 模块遍历时
   abort（signal 6，无栈回溯）。想注入原生模块必须换思路。
6. **`libcrypto` 的 `_armv7_tick`（文件偏移 0x41228，`ec510f1e` mrc p15）在本机 SIGILL**，
   影响 KPP 和系统自带程序（devcap-get-feat 等）。用 `OPENSSL_armcap=1` 规避。
   这不是 V1 卡死的原因，但会污染 dmesg 误导排查。
7. **5.12 的 Java 状态栏没有官方那个下拉箭头**，点状态栏无任何反应 → 控制中心缺入口。
8. **`com.lab126.pillow customDialog`** 可画自定义对话框（pillowd 渲染正常，
   电源菜单就是它画的）——如果不想走 V2，这是做"类控制中心"的替代方案。
9. **排查不要瞎猜**：`lipcspy.so` 探针能一锤定音（231 进 231 出证明不是 lipc），
   `tools/diag_library_freeze.sh` 能给出线程/fd/锁全貌。
10. **`DO_FACTORY_RESTORE` 是核弹**：会清越狱 + 用户分区 + 书籍 + /var/local。
    只在白屏无法恢复时用，用前先接受"全部重来"。
11. **看门狗要单实例**：`ReactUI_Watchdog.sh` 有 pidfile 锁，`ReactUI_On` 会先杀旧的。
    但仍要定期 `ps | grep Watchdog` 确认没有堆积。
12. **core dump 会拖垮系统**：`/mnt/us/DISABLE_CORE_DUMP` 必须存在；
    V2 崩几次后会生成 300-500MB 的 `.core` 到 `/mnt/us` 根目录，记得清。

**下次接手第一步**：
```
ssh -i keys/kindle_k7_ed25519 root@192.168.1.47
lipc-get-prop com.lab126.appmgrd activeApp    # 应为 com.lab126.booklet.home
pidof KPPMainApp                              # 应有一个
DISPLAY=:0 xwininfo -root -tree | grep -c kpp # 应为 2
```
若不对：`sh /mnt/us/kpp/ReactUI_On.sh`（幂等，会清理旧狗）。

**控制中心的下一步**（未做）：
- 在 V2 顶栏加自制箭头按钮 → 触发 QuickSettings 面板
- 或找 hbc 里打开 QuickSettings 的函数名，用 `com.lab126.KPPMainApp go` 调用
- 面板若弹但报 null，补 `QuickSettingsDataProvider` stub

### 2.15 2026-11-23 重大突破：V2 chrome 首次跑通（JS 字节码补丁）

**关键纠正**：崩溃调用是 `NativeModules.UIDataProvider.GetCards()`，**不是**
`SidekickDataProvider`（之前推断错了）。用 hermes-dec 反汇编 hbc（Hermes v76）确认只有两处：
`Fn#4292`（HomeStore 构造）和 `Fn#4295`（remount）。

**更关键的发现**：`GetCards()` 的**返回值被丢弃**！两处调用都不读结果。数据实际走
`HomeLoad`/`CacheChangeEvent`/`ModifiedCard` 设备事件，`_parseHomeLoadData` 读
`event.cards[]`。所以"让 GetCards 返回数据"这条路不成立，正确契约是
`GetCards(){ emit('HomeLoad',{cards:[…]}) }`。

**做法（已实施并验证）**：改 2 字节 stringId，把两处调用改成
`NavigationModule.getActiveAppID()`：
```
0xc6e77 0x121c→0x1632   UIDataProvider → NavigationModule
0xc6e7d 0x14FA          GetCards      → getActiveAppID
0xc7100 / 0xc7106  同上（remount 那处）
```
**必须重算末尾 20 字节 SHA-1**：`d[-20:] = sha1(d[:-20])`。

**结果**：V2 模式下 `kppTopChrome` + `kppBottomChrome` 正常渲染，
顶栏 "Search Kindle" 完整初始化，底栏 Home|Library（中间留了"当前阅读书封"槽位），
三点菜单（Goodreads/Web Browser/Settings/Legal/Special Offers）可用，
**无 TypeError、无崩溃**。内容区空白（HomeLoad 从未到达 = 没有卡片数据源）。

**固件位置**：
- 补丁文件 `/tmp/opencode/patched.hbc`（md5 8c8cbfd9…），仓库内应另存
- 设备上原版备份：`/mnt/us/kpp/KPPMainApp.js.hbc.orig`（md5 767a5fea…）
- 生效位置：`/mnt/us/kpp/app/KPPMainApp/js/KPPMainApp.js.hbc`
- 回滚：`cp /mnt/us/kpp/KPPMainApp.js.hbc.orig /mnt/us/kpp/app/KPPMainApp/js/KPPMainApp.js.hbc`

**下一步**：控制中心触发点缺失——5.12 的 Java 状态栏没有官方那个下拉箭头，
点状态栏无反应。需要找到 JS 里打开 QuickSettings 的函数并设法触发
（例如通过 `com.lab126.KPPMainApp go` 或注入设备事件）；之后再解决
`HomeLoad` 数据（真实书目 → 卡片）。

### 2.14 2026-11-23 根治：V1 卡死的真凶是 lipcfake 的 V2 假属性

**症状**：V1 每次启动 JS 初始化卡在 `Registering RemoveFromLibraryMiddleware`
之后，线程全睡眠，chrome 窗口不创建，日志最后一行 Systrace 截断（无 "N ms"）。
排除：libcrypto `_armv7_tick` SIGILL（`OPENSSL_armcap=1` 可修，但非本因）；
lipc 全部正常（lipcspy 实测 231 进 231 出，最慢 23ms）。

**真因**：我在 V2 攻坚时给 `lipcfake.so` 加的 5 个假属性
（household/getActiveProfileRoleAndName→OWNER、regService/GetDeviceName→Kindle、
quickactions/getSyncState→none、chromebar/lastChromeConfig→{}、btfd/*→0）
在**设备已注册（ADULT profile）**的状态下破坏了 V1 chrome 初始化。

**修复**：回退到 V1 安全的 lipcfake（只保留 activeView / kaf currentDisplayMode /
appmgrd backButtonState 三个假值）。V2 版假属性另存
`tools/lipcfake_v2.c`（仅供 V2 实验，切勿用于 V1）。
验证：重启 KPP 后 `kppTopChrome` + `kppBottomChrome` 各 1，顶栏底栏正常。

**教训**：V1 与 V2 的 lipc 假值必须分版本，不能共用同一个 preload。

### 2.13 2026-11-22：V2 攻坚进展快照（S1.2 进行中）

**已打通**：
- DT_NEEDED 注入通道（libKindleNDKStringShared → rnshim3.so，loader 正确解析）
- hook 触发 + 真实模块向量读取（7 个）
- stub 注入（7→8，INJECTED 日志确认）
- **NativeModule 真实布局**：20 字节扁平对象（reports/nativemodule_data_layout.md，
  subagent 逆向），vptr 由主二进制 GOT 计算（runtime 值 = 真模块捕获，非符号+12）
- V2 的 lipc 事件订阅会在 5.12 abort（listenToEventImpl）——已用
  LipcSubscribe/Ext/ExtMulti interpose + 无条件 fake 成功绕过（28 个订阅）

**当前卡点**：
- V2 在 chrome 初始化早期 abort（recent searches 加载后、Hermes 启动前），
  abort 无有效栈回溯（栈被破坏或 abort 直接调用）
- lipcfake 已扩展 V2 缺失服务默认值（household/registration/quickactions/
  btfd/chromebar lastChromeConfig），仍不够
- stub vtable 覆盖（slot7=aggconst sret、slot9=invoke）用 RAM 拷贝的真
  vtable（16 slot，vptr=vtp+2，slot n=vtp[2+n]）

**下次会话入口**：
- tools/rnshim3.c（当前版本，含 SUBSCRIBE-GUARD + flat stub）
- tools/lipcfake.c（V2 服务默认值）
- 下一步思路：abort 点定位——无栈回溯，需要在 shim 里装 SIGABRT handler
  打印 backtrace（unwind 或简单 LR 扫描），或逐个关闭 V2 子系统二分
- 更远：QuickSettingsDataProvider stub（控制中心）> GetCards stub（主页）

**重要操作纪律（今天事故后固化）**：
- V2 实验前：DISABLE_CORE_DUMP 存在、看门狗单实例、redeploy 包完整
- 实验完：chromeReleaseVersion=1 + ReactUI_On 恢复 V1

### 2.11 控制中心（未完成，方向已明确）

- 官方 V2 控制中心 = KPP React 面板，数据来自 `QuickSettingsDataProvider`
  原生模块（未发布层）——与 GetCards 同一条模块注册管线
- 5.12 的 `quickActions_ID:system` KIWI 窗口是 Java ChromeBar 时代的空壳
  （KPP 模式下 Java 不画内容），xmap 硬开无内容
- lipc 直驱四个动作已全部实测可用（device/ControlCenter.sh）：
  - 飞行模式：`com.lab126.quickactions toggleAirplaneMode`
  - 同步：`com.lab126.quickactions syncAndCheck`
  - 设置：`appmgrd start app://com.lab126.booklet.settings`
  - Wi-Fi：`com.lab126.cmd wirelessEnable`（rw Int）
- K7 无前光硬件（flMaxIntensity 不存在），控制中心不做亮度项；
  V2 的 QuickSettingsDataProvider stub 必须返回"无前光"配置避免 JS 崩溃

### 2.7 2026-11-21 夜：底栏真正可点（evdev 转发 + `go` 协议）

**触摸设备**

```
/dev/input/event1  Name="zforce2"  EV=b
ABS=2608000 0  -> ABS_MT_SLOT(47) ABS_MT_POSITION_X(53) ABS_MT_POSITION_Y(54) ABS_MT_TRACKING_ID(57)
KEY=6420       -> BTN_TOOL_FINGER(325) BTN_TOUCH(330) BTN_TOOL_DOUBLETAP(333) BTN_TOOL_TRIPLETAP(334)
```

纯 MT protocol B，坐标就是屏幕像素（0..599 / 0..799）。底栏判定：`y >= 710`，`x < 300` = Home，否则 Library。

**`touchd`（`tools/touchd.c`，静态 musl）**

- 只 **读** `event1`，不 `EVIOCGRAB`：挂了/被杀都不会影响正常触摸（比 grab+uinput 安全得多）。
- 触点抬起时判断起点，命中底栏就 `system(<命令>)`。
- 日志 `/mnt/us/kpp/touchd.log`；实测识别：`tap x=431 y=756 -> LIB` / `tap x=164 y=750 -> HOME`。
- 启动：
  ```
  /mnt/us/kpp/touchd --home "/mnt/us/kpp/KPP_Action.sh home" \
                     --library "/mnt/us/kpp/KPP_Action.sh library" &
  ```

**关键：5.12 booklet 的 `go` 属性协议（反编译 `kaf.jar` 得到）**

`BookletImplementation$a.run()` 把 `go` 的值按 **第一个 `:`** 切成两段：
`<id>:<uri>`，然后 `new URI(uri)` → `Booklet.start(URI)`；`<id>` 用于回 `goresult`，
`id == "test"` 时**不发结果**（正是我们要的）。所以正确写法是：

```
lipc-set-prop com.lab126.booklet.home go "test:app://com.lab126.booklet.home?viewRequest=VIEW_REQUEST_ID_LIBRARY"
lipc-set-prop com.lab126.booklet.home go "test:app://com.lab126.booklet.home?viewRequest=VIEW_REQUEST_HOME"
```

之前失败的原因：直接传 `Library` / `VIEW_REQUEST_ID_LIBRARY` / JSON 都不是 `<id>:<uri>`；
`appmgrd start "...?viewRequest=..."` 会走 app 注册表精确匹配而弹 **Application Error**（5.12 appmgrd 不吃 query）。

`HomeBooklet.start(URI)` → `DCBooklet.start(URI)` 把 query 解析成 Map → `h(Map)`，
按 `viewRequest` 分发：`VIEW_REQUEST_ID_LIBRARY` → `aI(Map)`（书库网格），
`VIEW_REQUEST_HOME` → `bMM()`（主页）。5.12 的 `home.jar` 里确实支持这些值。

**切视图后底栏会被旧主页盖住**：`go` 只切视图，不重建窗口，所以 shape clip 还在，
只要 `xraise <bot>` 把底栏重新抬到最上层即可（不需要 `chromeState 0→1`）。

**脚本**

```
device/KPP_Action.sh   # home|library -> go 切视图 + 重新 clip + raise 底栏
device/KPP_Refresh.sh  # 底栏被划掉/被盖住时恢复（chromeState 0→1 + clip + map + raise）
```

**已验证**：`KPP_Action.sh library` → 书库网格（ALL/DOWNLOADED/FILTER/SORT）且顶栏、底栏都正常；
`KPP_Action.sh home` → 回到主页。截图见本次会话。

**注意**：用 `appmgrd start app://com.lab126.booklet.home` 重启旧主页（KPP_Start.sh 会这么做）
会让 KPP 顶栏进入“X 关闭”状态（因为它检测到 home 窗口重建）。重启 KPP 即可恢复搜索栏；
以后切视图**只用 `go`**，不要重启 home。

---

## 3. 路线（更新版）

| 路线 | 内容 | 风险 | 结论 |
|---|---|---|---|
| **B** | 只移植 `/app` + upstart 任务，旧 framework 保留作阅读器 | 中 | **已实测：只能到 chrome 层，内容窗口起不来** |
| A | 自建 SSH 恢复通道 | 低 | **已完成并实测**（见 3.5） |
| C | dd 整个 5.13.7 rootfs 到 mmcblk0p1 | 极高 | 唯一能拿到完整新 UI 的路线；**必须先有串口** |

### 下一步的三个选项

1. **买 1.8V 串口线 + 跨刷完整 5.13.7/5.14.2**（推荐，如果目标是“真的用上新界面”）
   - K7 的 p1 是 450MB，PW3 5.13.7 的 `rootfs.img` 是 440MB，**分区装得下**
   - KV 教程明确说 256MB 的 KT2 能跑 5.14+，代价是内存紧张、可能不稳
   - 有串口就能在 dd 失败时进 diags 救回来
2. **先试 5.14.2 的 `/app`（KPP V2）**：下载 250MB，10 分钟就能验证
   - 如果 V2 的窗口创建方式更独立，可能绕过 5.12 的 winmgr 限制
   - 但概率不高，因为仍然依赖 appmgrd/winmgr 的生命周期
3. **停在“部分移植”**：保留旧主页，KPP chrome 只作演示；不建议日常使用

### 阶段计划与闸门

- **P0 探针**（零风险）：跑 `scripts/k7_probe.sh`，拿回 `report.txt`。
  - 闸门：rootfs 剩余空间、glibc 版本、`/app` 不存在、appreg 结构。
- **P1 电脑侧解包**：KindleTool 解 PW3 5.13.7 `update.bin`，导出 `/app` 清单、
  总大小、每个 ELF 的 `NEEDED` 与所需 `GLIBC_*`，与 P0 报告比对。
  - 闸门：空间够 + glibc 满足 + 依赖库在 5.12.2.2 都存在。
- **P2 设备侧试跑**（低风险）：`/app` 复制到 `/mnt/us/kpp_test/app`，
  直接执行 `KPPMainApp` 并把日志写到 `/mnt/us`，看是否出窗口/崩溃。
  - 不动系统文件，失败只是多一个进程。
- **P3 固化**：`mntroot rw` 写入 `/app`、加 `/etc/upstart/kppmainapp.conf`、
  必要时改 appreg/window 启动顺序；保留旧 UI 作为回退入口。
  - **前置条件：SSH 已可用并能重启后自启**。
- **P4 回滚**：备份原文件到 `/mnt/us/kpp_backup/`，提供一键还原 scriptlet。

---

## 3.5 SSH 前置通道（2026-11-21 已备好套件）

**结论：KPM 的 `dropbear-ssh` 不能用**——manifest 只声明 `supported_platforms: ["kindlehf"]`，
K7 是 `kindlepw2`（软浮点），KPM 会直接拒绝。`kindle-usbnetlite` 也只面向 5.16.3+ 的 khf。

因此自建了一个**不依赖任何包管理器**的 SSH：

```
ssh_kit/
├── dropbear             # 静态 ARM EABI5 软浮点，571 KB（zig cc + musl）
├── dropbearkey          # 410 KB
├── authorized_keys      # 对应 keys/kindle_k7_ed25519
├── K7_SSH_On.sh         # scriptlet：起服务、开防火墙、写状态
├── K7_SSH_Off.sh        # scriptlet：停服务
└── README.md
```

- 不写 rootfs、不装包、不需要 KUAL/MRPI
- 只允许公钥登录（`-s`），端口 22，监听 Wi-Fi
- 状态写到 `/mnt/us/ssh_kit/status.txt`，日志 `dropbear.log`
- 连接：`ssh -i keys/kindle_k7_ed25519 root@<IP>`

**待验证**：静态 musl 二进制在 K7 3.x 内核上能否执行（理论上可以；脚本会记录
`self-test rc`、`Illegal instruction` 等）。失败时的备选：
1. NiLuJe USBNetwork 0.22 `pw2_and_up` 手动解包安装（44 MB，下载慢）
2. 买 1.8V 串口

**2026-11-21 实测结果：成功。**

- 内核 3.0.35 上静态 dropbear 正常执行（`self-test rc=0`）
- 设备 IP `192.168.1.47`，key-only 登录成功
- 认证目录最终放在 `/var/ssh`（`/var` 是 tmpfs 0755；`/var/local` 是 0777，
  dropbear 会拒绝父目录可写）
- 使用命令：`ssh -i keys/kindle_k7_ed25519 root@192.168.1.47`
- 已知坑：新版 dropbear 用 `-D`（不是 `-H`）指定 authorized_keys 目录

在 SSH 实测通过并重启后仍可连上之前，**仍然不写 `/etc/upstart`、不做 KPP 自启**。

---

## 4. 本目录内容

```
ReactUI_on_K7/
├── STATE.md                 # 本文档（工作记忆）
├── scripts/
│   └── k7_probe.sh          # 零风险探针 scriptlet（拷到 documents 点一下）
├── ssh_kit/                 # 静态 dropbear SSH（不依赖 KPM/KUAL）
│   ├── dropbear
│   ├── dropbearkey
│   ├── authorized_keys
│   ├── K7_SSH_On.sh
│   ├── K7_SSH_Off.sh
│   └── README.md
├── keys/                    # 本机私钥（不要拷进 Kindle）
│   ├── kindle_k7_ed25519
│   └── kindle_k7_ed25519.pub
└── （待建）
    ├── extract/             # KindleTool 解包产物、/app 清单
    ├── build/               # 打包好的 kpp 移植件
    └── device/              # 要拷进 Kindle 的 scriptlet/安装包
```

### 探针使用方法

1. USB 连接 Kindle，把 `scripts/k7_probe.sh` 复制到 `documents/`。
2. 弹出/拔线，回书库，点 **K7 Probe**。
3. 再把 Kindle 接电脑，取走 `k7_probe/report.txt`，发回来。

探针只读：不做 `mntroot rw`，不写系统分区，不重启任何服务。

---

## 5. 待用户确认 / 待办

1. 跑探针并把 `report.txt` 发回（最重要）。
2. 确认 K7 的 rootfs 剩余空间 ≥ `/app` 体积。
3. 是否愿意先装 SSH（KPM 源 `nealing.net/manifest.json` 的 `dropbear-ssh`）？
   K7 内核较老，包未必兼容；备选是 USBNetLite/USBNetwork 的 K7 版。
4. 固件包：PW3 **5.13.7** `update.bin`（百度盘提取码 n8h5）下载后放哪？
5. 是否接受“只换主页/书库、保留旧阅读器”的混合形态（推荐）。

---

## 6. 已知社区参考

- KPP 结构/补丁：https://github.com/KindleModding/KPP_Patch
- React Native on Kindle（提到 5.12.x 可试复制 `/app`）：
  https://github.com/Lukas1h/react-native-kindle
- KPM：https://kindlemodding.org/kindle-dev/kpm/index.html
- Scriptlets：https://kindlemodding.org/kindle-dev/scriptlets.html
- KV 跨刷（分区/风险背景）：https://kindlemodding.org/firmware-and-flashing/kv-flash-new-firmware.html
- Kindle 系统内部（upstart/appreg/lipc，中文，极详细）：
  https://github.com/Schweik7/kindle-tweaks/tree/main/docs

### 2.17 2026-11-23 23:20 控制中心（原厂）跑通！★

**触发方式**：V2 模式下设置
```
lipc-set-prop com.lab126.kppchromebar configurePillState "openedByTap"
```
→ JS 收到 `pillStateChanged` → **原厂控制中心面板渲染出来**。

**截图**：`reports/v2_control_center_ORIGINAL.png`
显示内容（与官方照片一致）：
- 设备名区域 / 日期时间 / 电量 71%
- 三个圆形按钮：✈ Off（飞行模式）/ ⟳ Sync（同步）/ ⚙ All Settings（全部设置）
- 收起箭头 ⌃（chevron）
- **无亮度滑条**（K7 无前光，正确隐藏）

**数据源**：`QuickSettingsDataProvider` 本来就在注册的 7 个模块里，所以不需要任何 stub。
**唯一小瑕疵**：设备名显示为字面量 `GetDeviceName`（lipc 取设备名失败时的回退）。
可用 lipcfake 假 `amazonRegistrationService/GetDeviceName` 解决——但注意**只在 V2 模式下启用**，
V1 绝对不能用（见 §2.14）。

**剩下要做的**：
1. 物理触发：状态栏没有箭头 → 自制 overlay 按钮 或 在顶栏加点击区 → 执行上面的
   `configurePillState openedByTap`
2. 收起：`openedBySwipe` 或再次设置
3. 按钮功能验证（飞行/同步/设置）——底层 lipc 已验证可用（见 device/ControlCenter.sh）

**注意**：当前 hbc 是 GetCards 补丁版；切回 V1 必须换回 `.orig`。

### 2.18 2026-11-23 23:25 控制中心入口（chevron 覆盖层）完成 ★★

**新增工具**：`tools/kppchevron`（源码 `tools/kppchevron.c`）
- 一个 60x28 的 override-redirect X 窗口，画在状态栏中央（默认 270,2）
- 每 2 秒重新置顶 + 重绘（防止被其他窗口盖住）
- 点击 → `lipc-set-prop com.lab126.kppchromebar configurePillState openedByTap`
- 日志 `/mnt/us/kpp/chevron.log`
- 构建：`zig cc -target arm-linux-gnueabi.20 -O2 -Iinclude -o kppchevron kppchevron.c -Lxlib -lX11`

**一键脚本**：`device/ReactUI_V2.sh`（设备上 `/mnt/us/kpp/ReactUI_V2.sh`，也放进了 documents）
- 自动换 GetCards 补丁版 hbc、写 V2 配置、起 KPP、起 chevron
- 依赖 `/mnt/us/kpp/patches_KPPMainApp.js.hbc.getcards-patched`

**验证结果**（截图 `reports/v2_control_center_ORIGINAL.png` 与 chevron 截图）：
- 状态栏中央出现 ∨ 箭头（与官方一致）
- 点击 → 原厂控制中心面板弹出：设备名 / 日期 / 电量 / ✈Off ⟳Sync ⚙All Settings / ⌃
- 无亮度项（K7 无前光，正确）

**回到 V1**：`sh /mnt/us/kpp/ReactUI_On.sh`（会自动用回 `.orig` hbc？**不会**）
→ 注意：ReactUI_On 不换 hbc，必须手动 `cp /mnt/us/kpp/KPPMainApp.js.hbc.orig /mnt/us/kpp/app/KPPMainApp/js/KPPMainApp.js.hbc`
（下次应把这一步加进 ReactUI_On.sh）

### 2.19 chevron v2（UI 打磨，按用户反馈）
- 尺寸 46x26、笔画 4px、方头收边（CapButt/Miter）
- **XShape 蒙版**：只保留箭头笔画，不再有白底方块 → 消除毛边
- 纯黑（BlackPixel），e-ink 上对比度足够
- **打开面板时自动隐藏**：点击后 XUnmapWindow，并记录当前 KPP 窗口数作为基线；
  每秒检测，窗口数回落到基线即重新显示（对应面板关闭）
- 启动参数：`kppchevron 277 2`（水平居中，贴在状态栏内）
- 截图：`reports/chevron_final.png`
- 未做：图标细调（如需更接近官方可继续微调坐标/线宽）

### 2.20 chevron 隐藏逻辑的限制（已验证）
- **控制中心面板不创建新的 X 窗口**：开/关前后 `xwininfo` 的 IsViewable 窗口集合
  完全一致（comm diff = 0），面板是画在已有窗口里的 → **X 层面无法感知面板开关**。
- KPP 也没有暴露"面板状态"的 lipc 属性（`KPPMainApp` / `kppchromebar` 都查过）。
- 现方案：点击后隐藏 **15 秒**再自动出现（简单可靠，但若面板仍开着，箭头会盖在面板上）。
- **更好的方案（下次做）**：kppchevron 内嵌 evdev 监听 `/dev/input/event1`，
  在隐藏期间检测"下一次触摸"→ 立即恢复箭头（因为关面板必然要触摸）。
  参考 `tools/touchd.c` 的 MT-B 解析逻辑，注意不要 EVIOCGRAB。

### 2.21 注入问题：vtable 错位已修（关键）
**根因**：`((void**)m)[0] = vtp + 2;` —— 把 vtable 整体右移了 2 个槽位。
`g_real_vptr`（从真实模块取的 vptr）**已经指向 slot0**，不应再加偏移。
结果：所有虚函数调用跳到错误函数 → abort（signal 6）。

**修复**（rnshim3.c / rnshim4.c 同步）：
```c
vtp[7] = stub_aggconst_sret;   // 原来是 vtp[2+7]
vtp[9] = stub_invoke;          // 原来是 vtp[2+9]
((void**)m)[0] = vtp;          // 原来是 vtp + 2
```

**修复后**：signal 6 abort **消失**，变成 signal 4 SIGILL：
```
CRASH sig=4 pc=0x4005fd0a lr=0x40718394 sp=0x48cc39b8
```
pc 低 12 位恒为 0xd0a、lr 低 12 位恒为 0x394（跨次运行一致）→ 说明是固定代码位置的
非法指令（疑似 ARM/Thumb 模式错位，或调用了 Thumb 函数却按 ARM 调用）。

**下次继续**：在崩溃瞬间抓 /proc/<pid>/maps（进程存活时间很短，需 0.3s 内抓），
或用 `pc & ~0x8000` 之类推断所属库；也可让 SIGILL 处理器自己读
`/proc/self/maps` 并记录 pc 所属的库（比外部抓取可靠）。

### 2.22 注入问题：Thumb 位 bug 已修（第二个真 bug）
**症状**：SLOTDIFF 显示只有 7/9 不同（正确），但 `ours=0x4013c7d5` 是**奇数**；
pc=0x4013c8d2 = slot9 值 +1 → 跳进我们自己的函数后立刻 SIGILL。

**根因**：`zig cc -target arm-linux-gnueabi.2.20` 生成的是 **ARM(A32) 指令**，
而我们手写了 `(void*)((unsigned)fn | 1u)` 强制 Thumb 位 → 按 Thumb 解释 ARM
指令 → 非法指令。

**修复**：去掉 `| 1u` / `THUMB()`，直接用 `(void*)fn`（编译器给的指针自带正确模式位）。
已同步 rnshim3/4/5/6.c。

**修复后**：崩溃点变化（进步）：
```
CRASH sig=11 pc=0x401db764 in=/app/lib/libKSDKModule.so +0x4764
CRASH-MAP lr=0x47c2ef60 in=(anon) +0x7f5f60   (栈)
```
→ 我们的 stub 不再自崩，现在是 **libKSDKModule +0x4764** 里 SIGSEGV，
调用方来自栈（疑似我们 stub 的某个槽被回调）。

**下次继续**：
1. 反汇编 `libKSDKModule.so` @ +0x4764，看是什么函数（很可能是模块注册/回调路径）
2. SLOTDIFF 现在输出为偶数地址（0x4010f7ec / 0x4010f8e8），说明模式位正确
3. 若该处是 `KSDKModuleInterface::sendEvent` 之类，说明我们的 stub 被当成了
   KSDK 模块（vtable 拷自某个 KSDK 派生类）→ 应改用**基类 NativeModule 的 vtable**

### 2.23 注入：改用基类 vtable 的结果（第三个 bug 未解）
```
rnshim7: VTABLESRC base base=0x409c9b70 real=0x2599dc src=0x409c9b70
rnshim7: PURE->noop at slot 5 (was 0x00099358 matched=cxa)
SLOTDIFF-END diffs=3 (7, 9, slot5)
CRASH sig=6 pc=libc+0x2bd04 (abort)  ← 又回到无栈 abort
```
- 用**基类 vtable** → abort（很可能是槽 3/4 的 pure virtual 没被替换，或基类槽被调用）
- 用**真实模块 vtable** → SIGSEGV in libKSDKModule +0x4764

两条路都还不行。已修 3 个 bug（vtable 位移、Thumb 位、pure→noop 部分），仍未打通。

**建议**：注入路线暂时冻结。控制中心（用户实际目标）已可用；主页内容需权衡投入。
若要继续，可考虑：
1. 把 base vtable 的槽 3/4 也替换成 noop（可能就过了 abort）
2. 或转 Path B：改名现有模块（KPPFastMetrics → 目标名），不新建对象

### 2.24 注入路线：暂停（最后一次尝试失败）
强制把 base vtable 的槽 3/4/5 全替换成 noop 后，**仍然是 libc abort (sig=6)**，
说明 abort 不是来自 pure virtual，另有原因（可能是 C++ 异常 / terminate / 某处 assert）。

**结论：注入路线到此冻结。** 已修 3 个 bug，仍无法让自制模块被 RN 接受。
投入产出比过低，且控制中心（核心诉求）已交付。

**若要重启此线，建议顺序**：
1. 用 `catchsegv`/自建 SIGABRT handler 打印 `__cxa_throw` 的异常类型（abort 前通常有
   terminate 调用，`std::set_terminate` 可挂钩打印 what()）
2. 或转 Path B（改名现有模块，不新建对象，见 reports/getcards_paths.md）

**当前交付状态（稳定可用）**：
- V1 混合形态：书库可用
- V2 + 原厂控制中心：`sh /mnt/us/kpp/ReactUI_V2.sh`
- 内容区空（注入未通）

### 2.25 【突破】V2 内容区第一次渲染出卡片（L3 路径打通）
**结果**：截图 `reports/l3_emit_test4.png` —— 内容区显示一张卡片：
标题 "L3 TEST"、描述 "home-load ok"、按钮 "Open"。顶栏/底栏同时正常。

**方法**：不改对象、不注入模块，用**已注册模块**的虚调用通道：
```c
sendJSEvent = dlsym("_ZN11reactNative12nativeModule21NativeModuleInterface11sendJSEventERKSsON5utils4json13JsonContainerE");
ssC = dlsym("_ZNSsC1EPKcRKSaIcE");                    // std::string ctor
jcC = dlsym("_ZN5utils4json13JsonContainerC1ERKSs");  // JSON 文本 -> JsonContainer
send(g_real_module, &"HomeLoad", &jc);
```
`sendJSEvent` 内部即 `callJSModule("RCTDeviceEventEmitter","emit",[name,args])`。
需 `*(void**)(mod+4)`（callJS iface）非 NULL → 必须在 bridge 初始化后调用。

**卡片最小 schema（缺一不可）**：
```json
{"cards":[{"CardId":"l3-test-1","Template":"TemplateOOBECard",
  "CardData":{"CardTitle":"L3 TEST","CardDescription":"home-load ok",
    "CardImagePath":"app://com.lab126.store/oobe.png",
    "CardButtons":[{"ButtonName":"Open"}]}}]}
```
- `Template` 必填，否则 `_cardTemplateFactory`(Fn#4287) 返回 null → 静默空 body
- `CardImagePath` 必填非空（JS 不解析，任何 scheme 均可）
- `CardId` 不能带 `Sidekick-` 前缀
- 只有 15 种 Template，全部是 OOBE 系（无 Book/Collection/Store 模板）

**实现**：`tools/rnshim8.c`（默认**不注入**，`RNSHIM_INJECT=1` 才开）。
emit 线程 2s 起每 2s 一次共 12 次，覆盖 listener 注册时序。

**关键结论**：
1. `onHomeLoad = new NativeEventEmitter()` → 无 `supportedEvents` 过滤 → 原生 emit 可达
2. `_parseHomeLoadData`(Fn#4276) 只读 `event.cards[]`，setState `{cardList}` 
3. **不需要 Eink / LibraryBookDataProvider / UIDataProvider** —— 纯 RN 渲染

**下一关：真实书单**
- 数据源：扫 `/mnt/us/documents/`（`.azw3/.mobi/.kfx/.pdf`）+ 读元数据
- 封面：`CardImagePath` 需真实路径（K7 缩略图目录待查），否则卡片无图但可渲染
- 第二关：点 "Open" 能否转到旧 Java reader（ButtonName 处理器在 JS 侧）

### 2.26 V2 关闭按钮修复 + L3 卡片固化进脚本（2026-11-24）
**问题 1**：V2 里打开 Goodreads 后点 ✕ 无反应。
日志：`ERROR: Failed to set lipc property: close for publisher: com.lab126.appmgrd`。
**根因**：5.13.7 KPP 调 `appmgrd/close`（5.12 无此属性）。
**修复**：lipcfake 拦截 `appmgrd/close` → 假成功 + 执行
`lipc-set-prop com.lab126.KPPMainApp go back`（KPP 自己的导航后退）。
注意：不要在此再调 KPP_Action.sh 回 Java home —— V2 的 ✕ 应回 V2 主页；
曾试过先回 Java home，造成「KPP 顶栏还停 Goodreads + Java home 叠上来」的缝合怪。
`KPPMainApp go back` 是验证过的正确关闭语义（顶栏恢复、对话框消失、底栏 Home 高亮）。

**问题 2**：走 ReactUI_V2.sh 启动后 L3 卡片消失。
**根因**：脚本 LD_PRELOAD 里没有 rnshim8.so（emit HomeLoad 的 shim），
只有手动 setsid 启动时带过。已加入脚本（存在才加，缺文件不阻塞启动）：
```sh
PRELOAD="$K/libgtkcompat.so:$K/lipcfake.so"
[ -f "$K/rnshim8.so" ] && PRELOAD="$PRELOAD:$K/rnshim8.so"
```
设备上 lipcfake.so md5 b1b564ce…（含 close 拦截）；
rnshim8.so md5 8c8cbfd9 是 hbc 别混淆——shim 是 846KB .so。

**当前 V2 全功能形态**：chevron + chrome + L3 卡片 + ✕ 可关闭。
RN 侧 "Goodreads on Kindle" 顶栏残留：KPP 恢复导航状态所致，点 ✕ 即清。

**坑**：直接 setsid 启动 KPP 跳过 ReactUI_V2.sh 会漏 hbc 拷贝/配置/chevron。
V2 一律走 `sh /mnt/us/kpp/ReactUI_V2.sh`。

### 2.27 【新里程碑】5.13.7 原版状态栏（Juno）在 5.12 上运行（2026-11-24）
**结论**：难度评级 B 实测低于预期——零依赖工作，一次启动成功。
`reports/L4_statusbar_port.md` 是侦察报告；实测更正如下。

**启动方法**（手动，未固化）：
```sh
cd /app; DISPLAY=:0 LD_LIBRARY_PATH=/app/lib:/usr/lib OPENSSL_armcap=1 \
LD_PRELOAD=/mnt/us/kpp/lipcfake.so setsid /app/bin/JunoStatusBarDriver \
> /mnt/us/kpp/junostatus.log 2>&1 &
```
- 依赖全齐（设备 /usr/lib 有 icu58、GTK2；/app/lib 有 librsvg、libKindleNDK）
- 窗口 `JunoStatusBarWindow` 600x56+0+0，KIWI/com.lab126.gtkstatusbar，压住旧 Java titleBar(600x32)
- daemon 自动以 uid 9000(javausers) 运行（设备上实测，无需手工 setuid）
- SVG 资产路径 /app/KPPMainApp/res/core/systemStatus/ 已在 bind mount 内

**数据桥接（关键）**：Juno 读的 lipc 属性名与 5.12 不同 → lipcfake 加 GET 拦截
（pop en 5.12 真值，5s TTL 静态缓存，仅变化时打日志）：
| Juno 请求 | 5.12 真源 | 实现 |
|---|---|---|
| powerd/batteryLevel (Int) | battStateInfo JSON 的 aggr_batt | GETI fake |
| powerd/isCharging (Int) | battStateInfo 的 charging | GETI fake |
| powerd/battStateInfo | 原样透传 | GETS passthrough |
| wifid/signalStrength | wifid/signalStrength | passthrough |
| cmd/wirelessEnable (Int) | wifid/cmState==CONNECTED | GETI fake |
| cmd/activeInterface | wlan/none | GETS fake |
| wan/serviceState、deviced/usbaudioConnected | 0 | GETI fake |
属性名表从 libJunoStatusBarShared.so 的字符串池提取（LipcDeviceSettingStates::*）。
**实测结果**：Error 11 从 8 条 → 0；电量显示真实 58%；WiFi 图标替代 ✈。

**遗留**：
1. 旧 Java 栏只是被压住（未藏）——xunmap 0x1200040 即可，或固化时处理
2. JunoStatusBarDriver 启动未固化进 ReactUI_V2.sh
3. 电池/状态区可能是控制中心官方触发点（Juno 监听同一 configurePillState），
   若成立自绘 chevron 可退役
4. 时间旁小占位符（特殊 offer 文案槽）5.12 无数据源，属正常缺省

### 2.28 Juno 状态栏完善：WiFi 图标修复 + chevron 退役（2026-11-24）
**WiFi 显示"连接中"图标**：反汇编发现 `fetchWirelessType` 把 lipc 值与字面量
`"wifi"` 比较（libJunoStatusBarShared 里只有 "wifi"/"none" 两个合法值），
lipcfake 之前喂 `"wlan"` 不匹配。改 `cmd/activeInterface` → `"wifi"` 修复。
另：`fetchWifiSignalStrength` 实现是取 `signalStrength` 字符串**首字符**减 '0'
当格数——5.12 返回 "5/5" 恰好兼容（首字符 '5'）。

**chevron 已退役**：kppchevron 已杀（设备+脚本）。Juno 状态栏监听同一
configurePillState，待用户验证点击电池区是否触发控制中心；若成立则原厂触发链完整，
自绘 chevron 彻底不再需要。

**状态栏当前画面**：Juno 600x56 压住 Java titleBar；时间/满格 WiFi/58%电池全真数据。
Error 11 = 0。

### 2.29 原厂触发链打通：Juno 箭头 → 控制中心（2026-11-24）
**现象**：点击 Juno 状态栏 pill（∨ 箭头），日志 `Received event of tapping pill widget`
→ Juno 调 `kppchromebar/configurePillState openedByTap` → **Error 11 被拒**。
root 手动 lipc-set-prop 同属性却成功。

**根因**：5.12 KPP chromebar 拒收 uid 9000 (javausers) 来源的该属性写（5.13.7 上
javausers 是白名单）；5.12 没有这套权限表。

**修复**（lipcfake LipcSetStringProperty）：拦截 Juno 的失败调用：
```c
if (r != 0 && eq(s,"com.lab126.kppchromebar") && eq(p,"configurePillState")) {
    system("LD_PRELOAD= nohup lipc-set-prop ... configurePillState '<val>' &");
    return LIPC_OK;
}
```
→ Juno 进程内以 root shell 重发。实测用户点击官方箭头 → 控制中心弹出 ✅。

**ReactUI_V2.sh 已更新**：kppchevron 行替换为 JunoStatusBarDriver 启动
（带 lipcfake LD_PRELOAD）。自绘 chevron 彻底退役。

**V2 全家福（全部原厂组件）**：
Juno 状态栏(600x56, 真数据) + KPP chrome(顶栏/底栏) + 控制中心官方箭头触发 +
L3 emit 卡片内容。设备显示完全由 5.13.7 原厂代码绘制，数据由我们喂。

### 2.30 重启恢复流程 + documents 脚本同步（2026-11-24）
**重启后断链**：bind mount（/mnt/us/kpp/app → /app）随重启消失，ReactUI_V2.sh 失败。
注意 fsp 文件系统下 /proc/mounts 显示 "fsp /app"（不是 kpp/app 路径），
`grep kpp/app` 永远匹配不到——用 `grep -c "fsp /app"` 计数或直接 `ls /app/bin/KPPMainApp` 探测。
重复 mount 会叠加层（发现 4 层），清理：循环 umount 至 1 层再 mount。

**修复**：ReactUI_V2.sh 头部加 mount guard：
```sh
if ! grep -q "fsp /app" /proc/mounts || [ ! -f /app/bin/KPPMainApp ]; then
    mount -o bind /mnt/us/kpp/app /app
fi
```

**documents/ReactUI_V2.sh 已同步为最新版**（含 Juno 启动 + mount guard），
与 /mnt/us/kpp/ReactUI_V2.sh 内容一致。现在重启后恢复流程：
1. 点 documents/SSH_On.sh（屏显 IP）
2. SSH 进去跑 `sh /mnt/us/documents/ReactUI_V2.sh`（或 kpp 下同名脚本，二者相同）
→ 自动 mount + hbc 补丁 + 配置 + KPP + Juno，一步到位

**重启后实测**：V2 全家福完整恢复（Juno 状态栏真数据 + chrome + L3 卡片）。

### 2.31 【重大】JS 顶栏完全数据驱动 —— ChromeAndKPPAppConfig 通道打通（2026-11-24）
**问题**：控制中心 All Settings 打开 5.12 Java settings 后，顶栏仍是 home 搜索栏，
旧 Java 工具栏冒出来（真机 5.13.7 上此时应是「设置 + ⋮」应用顶栏）。

**排除的假说**（reports/L6_chrome_app_switch.md，反汇编 onAppStateChanged 0x110b1c）：
- viewName=ERROR 与顶栏决策无关（决策只看 appId；viewName 仅与 go 成功码 0/1/-1 比较）
- activeView 假值与此路径无关（KPP 在 appStateChange 时不查 activeView）
- settings 走 configurationExpectedFromApp=true 分支（日志无 "is not configured"），
  但临时配置未生效（5.12 缺 helper JSON 的 settings 条目 → 空默认 → 不切换）

**真相**（reports/L7_js_toolbar_switch.md，hbc 反编译）：**JS 顶栏是纯数据驱动**。
`renderTopChrome` → `<ChromeHeader navBarConfig={state.chromeConfig.navBarConfig}>`，
没有 home/app 分支。navBarConfig 由 DeviceEventEmitter 事件喂：
`'KPPChrome_configChanged'` / `'ChromeAndKPPAppConfig'` → `updateStateForChromeConfigChange`。

**修法**（rnshim8 新增 appbar 线程）：
- 每 2s 查 `appmgrd activeApp`（root lipc-get-prop）
- settings 前台 → emit `ChromeAndKPPAppConfig`
  `{"chromeConfig":{"navBarConfig":{"template":"title","title":"Settings",...}}}`
- 回 KPP/home → emit `{"template":"search",...}` 恢复
- browser 前台 → 推 "Browser" 标题栏
**实测**：打开设置后顶栏变 "Settings" 标题栏 ✅（截图 reports/appbar_settings.png）。

**遗留**：
1. Java settings 内容区空白（窗口 0x120012d 600x680@y120 Viewable 但空）——
   raise/xmap3 未让它画出来。Java app 内容窗口渲染路径待查（KAF buffer/damage）。
2. 标题文案英文 "Settings"，真机是「设置」；直接改 emit JSON 即可（数据驱动）。
3. home 恢复用 template:"search" 是猜测值——真机 home 顶栏 template 名未验证
   （KPP 启动时原生发的初始配置里有正确值，可从 InitialKPPChromeData 抓）。
4. appbar 线程目前只认 settings/browser，其他 app 记录不处理。

### 2.32 【里程碑】V2 主页显示真实书库（2026-11-24）
**做法**：rnshim8 的 emit 线程改成从 `/var/local/cc.db` 读真实条目，构造 cards 后
emit `HomeLoad`。截图 reports/real_books.png。

**SQL**（设备自带 sqlite3，popen 调用）：
```sql
select p_uuid, j_titles, j_credits, ifnull(p_thumbnail,'')
from Entries where p_type='Entry:Item' and p_mimeType like '%ebook%'
order by p_lastAccess desc limit 12;
```
- 过滤 `p_mimeType like '%ebook%'` 自动排除 .sh/.txt/自定义文档（只剩真书）
- 标题/作者：从 j_titles / j_credits 里取**第一个** `"display":"..."`（first_display()）
- 封面：`p_thumbnail` 有值就用（`/mnt/us/system/thumbnails/thumbnail_<ASIN>_...jpg`），
  否则回退 `file://KPPUIChrome/Store.svg`（任何非空 scheme 都能渲染，JS 不解图）
- 分隔符用 `~|~`（标题里不可能出现），JSON 转义：`"` `\` `\n`

**实测结果**：4 张真实卡片（含中文《认知天性》），可滚动列表，原厂 TemplateOOBECard 渲染。
副标题=作者，按钮=Open。

**已知限制**：
1. 卡片模板只有 TemplateOOBECard 一种（5.13.7 无 Book/Grid 模板），所以是「列表卡片」
   形态，不是真机的书封网格；网格在 Library 页（需 Eink 模块）。
2. `Open` 按钮点了没有实际打开书（需要按钮 action 映射到 appmgrd 打开 reader）。
3. 封面只有 1/4 有真实缩略图（其余书是重新拷入，thumbnail 未生成）。
4. 轮询/emit 每 2s 重复 12 次（覆盖 listener 时序），之后停止。

### 2.33 顶栏"卡死"真因：Juno 多实例堆叠（2026-11-24）
**症状**：打开其他应用后顶栏完全点不动（连按下反馈都没有）。
**真因**：每次 `ReactUI_V2.sh`/手动启动都起一个新 JunoStatusBarDriver，旧的不杀，
累积到 **12 个** titleBar 窗口（0x1800003, 0x1a00003 … 0x2c00003），最上层是死实例，
吞掉所有指针事件。
**修复**：脚本启动前循环 kill 所有 Juno 实例：
```sh
for p in $(ps -ef | grep "[J]unoStatusBarDriver" | awk '{print $2}'); do kill -9 "$p"; done
```
另清理了两个残留 overlay（kppContextMenu 0x2600030 / 0x1200275 / 0x1200263）。

### 2.34 卡片点击为何无效 + 官方模块移植评估
JS 点击链：`BadgeableImageSidekick.onSingleTapAction`
→ `SideKickActionService.getInstance()` → `new NativeModules.HomeActionExecutor(...)`。
**该模块名在任何 .so 里都不存在**（/app/lib + /usr/lib 全量 grep）：
- 原生侧真实能力在 `libKSDKLibrary.so`：`LibraryActionProvider`、`ActionsBridge::LibraryOpenBookActionLipc`、`ExecuteAction`(91处)
- JS 要的 `HomeActionExecutor` 只出现在 hbc 字符串里（1 次）
⇒ 不是"补一个 lib"能解决，JS 与原生模块名不匹配（5.13.7 组合里应有桥梁，5.12 移植缺失）。

**已实测可用的替代路径**：
```sh
lipc-set-prop com.lab126.booklet.home go "test:app://com.lab126.booklet.reader/asins/<ASIN>"
```
→ 确实创建并 map 了阅读器窗口（ASIN 必须是 p_cdeKey，如 B07VCVXPTZ，不是 uuid）。
窗口层叠仍不对（被 Java home 盖住，xraise 抬不上）→ 若走此路需同时处理 z-order/shape。

### 2.35 【已复现】⋮ 菜单在 app 切换后永久失效（2026-11-24）
**复现步骤（用 xtap 注入，无需手点）**：
1. 新启动 KPP → `DISPLAY=:0 /mnt/us/kpp/xtap 568 88` → 菜单正常弹出（截图 reports/xtap_menu.png）
2. `lipc-set-prop com.lab126.appmgrd start "app://com.lab126.booklet.settings"` → 返回 `go back`
3. 再 `xtap 568 88` → **无任何反应**（reports/menu_after_app.png）

**日志**：`JSConsole: forcePreventContextMenuLaunchDuringAppStateChange is true, he...`
⇒ KPP JS 有一个「app 状态切换期间禁止弹菜单」的锁，切换后未解除。

**工具**：`/mnt/us/kpp/xtap <x> <y>` 可注入点击（无需真实触摸），是排查的好帮手。

**待解**：锁的清除条件（subagent 正在查 hbc），以及能否用 DeviceEventEmitter 事件清除。
若清除条件依赖 5.13.7 的 appmgrd 事件字段（5.12 缺失），可能需 hbc 补丁或自动重启 KPP 兜底。

### 2.36 结论：开过其他 app 后 KPP 输入失效（未解，采用手动重启兜底）
**现象分层（已用 xtap 注入逐项验证）**：
- 首次启动 KPP：点搜索栏 ✅ / 点 ⋮ ✅（菜单正常）
- 开 settings（`appmgrd start`）→ `KPPMainApp go back` 返回后：
  - 点 ⋮ ❌ 无反应，**点搜索栏也 ❌**（kppFullScreenSearch 未创建）
  - 升高 kppTopChrome / 撤掉残留 kppContextMenu（owner=settings）均无效
  - 日志仍在输出（`NativeThreadFreezeDetection`）→ **JS 活着，是输入到不了 KPP**
⇒ 不是菜单锁一个点的问题，是 **5.12 的 app 生命周期不会恢复 KPP 的输入通道**。

**已排除的修复**：
- JS 层清锁：发 `KPPChrome_configChanged {contextMenuList:[]}`（rnshim8 menuunlock 线程）
  —— 事件确实发出，但无效（`hasDialogOpen` 同样会阻塞，且输入根本没到）
- appmgrd 托管启动 KPP：`appmgrd start app://com.lab126.KPPMainApp` **不启动**（KPP 未注册在
  /var/local/appreg.db；且 appmgrd 无法传递 LD_PRELOAD，lipcfake/rnshim8 必需）→ A 路线不可行
- 自动重启兜底：用户否决（太打扰）

**当前方案**：`documents/V2_Restart.sh`（点一下只重启 KPP，约 10s，Juno/布局不动）。
点击失效时点它即可恢复。此坑属 5.12 移植固有限制，除非做 appmgrd 注册 + 环境注入的大工程。

### 2.37 【根因定位】顶栏/菜单失效的真实层次（2026-11-24 深夜）
用 `xtap` 注入逐项验证，结论分三层，**别混为一谈**：

**(1) 曾经"整个顶栏点不动"** = 12 个 Juno 实例堆叠 + 残留 overlay 吃事件。
清理并加单实例守卫后，**点搜索栏 3/3 全部成功** → 该现象已根治。
→ 脚本 ReactUI_V2.sh 已含 Juno 单实例清理（for p in ps Juno; kill）。

**(2) 开过 app 返回后 ⋮ 菜单不开**：输入没问题（搜索栏能点），是 JS 层锁：
- `forcePreventContextMenuLaunchDuringAppStateChange` 仅由
  `updateStateForChromeConfigChange(cfg)` 在 `cfg.contextMenuList !== undefined` **且与现有不同**时清零
- 同时 `hasDialogOpen === true` 也会拦截
- 实测发 `contextMenuList:[]` 能清锁但菜单变空（窗口 256x93 无内容）
- 实测发**自制** 5 个 id 的列表 → **更糟：chrome 整体消失**（疑似 navBarConfig 被覆盖）
⇒ 只能回放**原生真实配置**，不能自制。已撤销该尝试（rnshim8 menuunlock 永久禁用）。

**(3) 下一步（有明确抓手）**：抓原生真实 chrome 配置 JSON
- KPP 有 `logLevel` lipc 属性（`lipc-probe com.lab126.KPPMainApp` 可见），提高日志级别后
  `onKPPChromeConfigAndKPPAppUpdated: chrome config:` / `Received Chrome Config:` 会打出完整 JSON
- 拿到后由 rnshim8 原样回放 `KPPChrome_configChanged`，既清锁又保留菜单项（含 id/action）

**当前状态**：V2 稳定（Juno 单实例 + chrome + 4 本真书卡）。⋮ 菜单仅"未切换过 app"时可用；
切换后可用 `documents/V2_Restart.sh` 手动恢复（约 10s）。

### 2.38 虚拟键盘不弹出（V2 浏览器内无法输入）—— 已修
**现象**：V2 里打开浏览器，点输入框没有键盘，无法输入。
**诊断**：
- 键盘守护进程 `kb` 在运行，`com.lab126.keyboard` 服务正常
- 输入框获得焦点后 `show=1`，但键盘窗口 `L:KB_N:keyboard`(0xe00003, 600x275@y525)
  一直是 **IsUnMapped** —— 5.12 的 winmgr map 请求没有落地
- 手动 `xmap3` 强行 map 后 **输入完全正常**（布局还会按 appID 切到 URL 模式）
**修复**：`device/V2_KbHelper.sh`（单实例，已挂进 ReactUI_V2.sh）
- 每秒读 `com.lab126.keyboard show`，为 1 且窗口未映射 → `xmap3 <kbwin> 0 (800-h) 600 h`
- **只 map 不 unmap**：试过主动 unmap，键盘守护进程会锁死 `show=0` 不再显示
**验证**：点浏览器地址栏 → 键盘自动弹出 → 注入按键 "qz" 成功出现在地址栏
（reports/kb_working.png）。

### 2.39 【结论 C】新版阅读器 UI 无法单独移植（2026-11-24）
**目标**：只换阅读器相关 jar（S1 6 个 / S2 15 个）让阅读器界面变 5.13.7 风格。
**方法**：整目录 bind mount（/mnt/us/kpp/liboverride → /opt/amazon/ebook/lib，
29.6MB/548 jar 可写副本），文件级替换目标 jar，`/sbin/stop|start framework`。
脚本 `device/reader_step.sh`（含跨重启日志：tail -f /var/log/messages → /mnt/us/kpp/fw_live.log）。

**实验与结果**：
1. 只换 `Reader-assets.jar`（纯 png）→ **框架正常启动**，安全。
2. 换 S1(6) 或 S1+S2(15) → 框架启动即崩：
   `NoSuchMethodError: com.amazon.ebook.util.log.Log.uY(String)Log`
3. 追查：5.12 与 5.13.7 的 `Log.class` **大小完全相同（5740 B）**，但方法名不同
   —— 5.13.7 叫 `uY`，5.12 是另一个名字 → **混淆命名在两个固件间变了**。
4. 补换 `utilities.jar`(5.13.7) → 框架进程能起，但桌面空白，日志：
   `NoSuchMethodError: Log.sk` + `BundleException: Error starting bundle [1] portability-impl.jar`
   —— **5.12 自己的核心 bundle 反过来找不到 5.13.7 里的旧方法名**。

**结论**：双向不兼容 ⇒ 阅读器 jar 无法与 5.12 框架共存；
要新阅读器 UI 只能连**整个 Java 栈（≈ app 分区）**一起换 = 半刷机，超出本方案边界。
**决定**：保留 5.12 原厂阅读器；不追求阅读器视觉统一。

**安全记录**：所有尝试均可回滚 —— bind mount 不持久，最坏情况触发自动重启，
重启后系统完全恢复（已实测 3 次）。`/mnt/us` 上的 `liboverride/`、`lib5137/`
可随时删除（共约 38MB）。

### 2.40 【重大发现】5.16 固件里有完整 V2 独立二进制（2026-11-24 深夜）
**来源**：`/home/Daniel/Downloads/update_kindle_all_new_paperwhite_5.16.2.1.1.bin`（PW3 5.16.2.1.1，258MB）
**解包**：KindleTool（`tools/KindleTool`，`make` 可直接构建）：
```
./Release/kindletool extract <bin> <outdir>   # 位置参数，不是 -o
gunzip rootfs.img.gz → rootfs.img (ext3, 440MB)
debugfs -R "dump /app/bin/KPPMainAppV2 <out>" rootfs.img
```

**关键**：5.16 的 `/app/bin/KPPMainApp` 是 0 字节，真正的实现是
**`/app/bin/KPPMainAppV2`（6.8MB ELF）**——5.13.7 没有这个文件。
它内部包含我们缺的几乎全部模块（`strings | grep ^Name$` 命中）：
`LibraryBookDataProvider / MYCDDataProvider / SidekickDataProvider / HomeActionExecutor /
RainyDayDataProvider / InBookSearchDataProvider / KPPChromeSearchResultsModule /
PurchaseStateHandler / ShelveToGoodreadsDataProvider / FollowAuthorStateHandler /
FreeTimeLibraryDataProvider / PickCollectionDataProvider / AddOrRemoveToCollectionDataProvider`
（5.13.7 的 KPPMainApp 里这些全是 0）

**可行性检查**：
- glibc 只要求 **2.12**（设备 2.20）✔
- GLIBCXX 要求到 **3.4.26**（设备 4.9 只有 3.4.20）→ 需随包带 5.16 的 libstdc++（已带）
- 硬件同为 imx60_wario ✔

**实测（4 个修复后成功启动 JS）**：
1. 解包 /app 树 → 展平符号链接（vfat 不支持）→ 推 `/mnt/us/kpp/app16`（55MB）
2. 补 `librsvg-2.so.*`（5.13.7 树里有，5.16 app/lib 没有）
3. 补 `libtmd_utils.so.1`（5.16 /usr/lib，解决 `_ZTIN3tmd24TransferDetailStatusImplE`）
4. 补 `libwinMgrUtils.so.1`（5.16 /usr/lib，解决 `win_mgr_utils_set_lightbox_flag`）
5. `sqlite3 /var/local/cc.db "ALTER TABLE Entries ADD COLUMN p_subType TEXT;"`
   （备份在 /mnt/us/kpp/cc.db.bak）
→ **KPPMainAppV2 成功启动，创建 3 个窗口，JS/JSIExecutor 运行**，
   KPP chrome 显示 "Initialising..."。

**当前卡点**：日志 `home: ERROR: First Screen Event is not received yet`
—— KPP 等 winmgr 的 `kpp::app::FirstScreenNotifyEvent`，5.12 的 winmgr 不发。
（winmgr 不在 /usr/bin|/usr/sbin，需在 5.16 镜像里另找其位置；或查明事件名后用
lipc-send-event 伪造。KPP 侧有 `setFirstScreenEventNotification(bool)` 可作突破口。）

**设备现状（已恢复）**：`/app` 挂回 `/mnt/us/kpp/app`（5.13.7），V2 正常运行；
`/mnt/us/kpp/app16` 完整保留待续。cc.db 只多了一个空列，无副作用。

### 2.41 【成功】5.16 V2 完整运行 —— 设置页原厂顶栏复现（2026-11-25）
**用户确认进入 5.16 V2**（教程弹窗可点、主页渲染）。
运行组合：/app → /mnt/us/kpp/app16（纯 5.16 树）+ KPPMainAppV2 + lipcfake + Juno(5.13.7)。

**设置页问题已解决**：点设置后出现旧 Java 工具栏 → `xunmap` 两个 CVM 窗口
（titleBar_ID:system 600x32 / searchBar_ID:system 600x59）后，
**5.16 V2 自己画的设置页完整显示**（Your Account / Household / Wireless / Device Options /
Reading Options / Language / Parental Controls / Contact Us + 右上 ✕）——
与真机 5.16 一致。**5.13.7 上死磕的"设置顶栏切换"在 5.16 二进制里原生解决**。

**工具**：`documents/V2_16ToolbarFix.sh`（点击隐藏旧 Java 工具栏，非持久，出现即点）。

**Juno 状态栏**：5.13.7 的 Juno 直接可用（同一 lipc 接口），电量/WiFi 真数据。

**已发现的 5.16 附加信息**：
- KPPMainAppV2 内嵌全部缺失模块（§2.40）
- cc.db 需补列 p_subType（已还原为原始库！要用 5.16 需重新 ALTER TABLE）
- 教程弹窗（T7TutorialShown flag）首次会弹，可点
- 输入法 helper（V2_KbHelper）同样适用

### 2.43 5.16 V2 重启后无法复现 —— 根因定位完成（2026-11-25 深夜）
**症状**：重启设备后，按 eb99f31 流程启动 KPPMainAppV2：chrome（顶栏/底栏/Juno）正常，
但**内容窗口（L:A_N application ID:com.lab126.KPPMainApp, 600x744）从不创建**，
画面显示 Java home 内容透出。

**排查结论（多条证据链）**：
1. 数据全部重置（cc.db/LIBRARY_CONFIG/kpp dbs/tutorial flag）→ 无效 → 非数据问题
2. framework 重启 → 无效 → 非服务状态问题
3. appmgrd 日志：`KPPMainApp NEW_APP→EXECUTED→REGISTERED→LOAD_SENT`（load 发了），
   但**没有 GO_SENT**。5.12 booklet 协议：app 收 load 后必须发 goresult，appmgrd 才发 GO
4. V2 的 goresult 由 JS 侧 onAppStarted 超时兜底发送，但前置条件（chrome ready + 首屏 +
   appmgrd GO 事件带的 context string）不满足
5. **5.12 appmgrd 发的 GO 事件 context 格式与 5.16 不同**：
   V2 日志 `ApplicationLipcProvider:222 ERROR: Context string is not in the expected format`
   → V2 拒绝处理 GO → 内容窗口永不创建
6. `Application Error: could not be started` 弹窗 = appmgrd 对我们 start 请求的失败提示
   （KPPMainApp 不是注册的 booklet，appmgrd 无法真正启动它）

**之前两次"成功"的真相**：framework 刚重启后的事件时序偶然让 V2 接受了 GO
（或卡片内容恰好画进了短暂存在的窗口），时序敏感，不可复现。

**真正的修复路径（未实施）**：让 5.12 appmgrd 发 5.16 格式的 GO context。
- 方案 a：bind mount 替换 /usr/lib/libappmgr.so.1（5.16 版）+ 重启 appmgrd
  —— 需先比对符号依赖（libappmgr 11KB wrapper + libappmgr.so 98K 主体）
- 方案 b：LD_PRELOAD 给 appmgrd 进程注入 send_state_event wrapper（已写好原型
  在 lipcfake.c，但 appmgrd 由 upstart 启动，需要改启动环境）
- 两者都有风险：appmgrd 是核心 daemon，挂了 = 整个 UI 生命周期失控（重启可恢复）

**当前设备状态**：V2 chrome 可用（顶栏/底栏/Juno），内容区=Java home。
`Application Error` 弹窗已点掉。app16 目录完整保留（/mnt/us/kpp/app16）。
libappmgr516.so 已解包在 /tmp/opencode/k516/dump/。

### 2.44 【突破】5.16 V2 内容窗口复现成功 —— 根因是 appmgrd 代际差（2026-11-27 21:00）
**结论**：5.16 的 KPPMainAppV2 必须由 **appmgrd 作为前台应用接管**才会创建内容窗口
（`L:A_N:application_AKB:true_ID:com.lab126.KPPMainApp_A:KPPMainApp_WS:true`）。
5.12 的 appmgrd/libappmgr **没有** `activeContext` 属性、也没有 `startView`/history 协议，
所以 V2 永远停在 "Initialising..."，内容窗口永不创建 —— 之前所有"成功"其实都是
V2 chrome 叠在 Java home 上。

**根因证据链**：
1. V2 反复读 `com.lab126.appmgrd/activeContext`（84 次）→ 5.12 返回 lipcErrNoSuchProperty
2. 5.12 appmgrd 的 `goresult` 处理要求存在 worklist item（`g_hash_table_lookup`），
   手动起的 V2 没有，goresult 被丢弃 → activeApp 永远不变
3. 5.12 framework 硬编码启动 `com.lab126.booklet.home`；改 appreg 默认值会被 framework
   在启动时重写回 booklet.home（juno_home_default_app.install + home 自注册）
4. 5.16 的 appreg（`/app/registry/kppmainapp.install`）只有 keepLoaded+lipcId，
   真机靠 5.16 appmgrd 的 startView/history 机制接管，不是靠 executable 属性

**修复（已验证成功）**：
```sh
# 1) bind mount 5.16 的 appmgrd + libappmgr（不落盘，重启即恢复）
mount --bind /mnt/us/kpp/appmgr516/appmgrd            /usr/bin/appmgrd
mount --bind /mnt/us/kpp/appmgr516/libappmgr.so.1.0  /usr/lib/libappmgr.so.1.0
# 2) 重启 appmgrd（5.16 版）
stop appmgrd; sleep 4; start appmgrd
# 3) appreg 默认应用设为 KPPMainApp（framework 启动后设置，否则被重写）
sqlite3 /var/local/appreg.db "update associations set defaultAssoc='false' where interface='application' and contentId='none' and handlerId='com.lab126.booklet.home'; update associations set defaultAssoc='true' where interface='application' and contentId='none' and handlerId='com.lab126.KPPMainApp';"
# 4) 让 5.16 appmgrd 接管正在运行的 V2
lipc-set-prop com.lab126.appmgrd startdefault 1
```
结果：`activeApp=com.lab126.KPPMainApp`，
`activeContext=":0:app://com.lab126.KPPMainApp/?context=0"`，
内容窗口出现，V2 home 渲染，liveTutorial 教程弹窗可点（与最初成功状态一致）。

**辅助修改**：`tools/lipcfake.c` 新增伪造 `appmgrd/activeContext`
（格式 `<viewName>:<layer>:<uri>`，默认 `KPP_HOME:0:app://com.lab126.KPPMainApp?view=KPP_HOME`，
可用环境变量 `KPP_ACTIVE_CONTEXT` 覆盖）。单独伪造不足以激活，必须配合 5.16 appmgrd。

**app16 改动**：`/mnt/us/kpp/app16/registry/juno_home_default_app.install` 已改名 `.bak`
（防止默认应用被重写回 Java home；在 /mnt/us 上，安全可逆）。

**设备现状（21:00）**：appmgrd=5.16 (pid 1350)；V2 (pid 32115) 内容窗口已创建；
教程弹窗显示中；`/mnt/us/kpp/appmgr516/` 存放 5.16 appmgrd + libappmgr。

**下一步**：把上述顺序固化进 `ReactUI_V2_16.sh`（boot 后：bind mount → 重启 appmgrd →
起 V2 → startdefault → Juno），验证设置页/书库/键盘。

### 2.45 5.16 V2 全功能验证完成（2026-11-27 21:05）
按 §2.44 修复后实测通过：

| 功能 | 状态 | 证据 |
|---|---|---|
| V2 主页（Search Kindle / From Your Library 卡片） | ✅ | reports/v2_home_final.png |
| 右上 ⋮ 菜单（Reading Lists/Goodreads/Kids/Web Browser/Settings/Legal/Create a Collection） | ✅ | reports/v2_menu.png |
| 原厂设置页（Your Account…Contact Us + 原生工具栏） | ✅ | reports/v2_settings.png |
| Library 网格（书卡 + 排序/筛选工具栏） | ✅ | reports/juno_back.png |
| 旧 Java 工具栏隐藏（titleBar_ID:system / searchBar_ID:system） | ✅ | V2_16ToolbarFix.sh |
| Juno 状态栏（时间/WiFi/电量/下拉箭头） | ✅ | reports/juno_back.png |

**注意**：
- 重放脚本时会 `kill JunoStatusBarDriver`，之后必须重新启动 Juno（否则顶部状态栏消失）：
  `cd /app; DISPLAY=:0 LD_LIBRARY_PATH=/app/lib:/usr/lib LD_PRELOAD=/mnt/us/kpp/lipcfake.so setsid /app/bin/JunoStatusBarDriver`
- 旧 Java 工具栏在 Java home 重绘后会再次出现，再跑一次 `V2_16ToolbarFix.sh` 即可。
- xtap 合成点击对 V2 窗口有效（教程 Next、⋮ 菜单、Settings、Library 均已验证）。
- `device/ReactUI_V2_16.sh` 已重写为完整可用流程（bind mount 5.16 appmgrd → start V2 →
  first_screen_notify → startdefault → 藏旧栏 → Juno → 键盘 helper），并已推送
  `/mnt/us/kpp/ReactUI_V2_16.sh` + `/mnt/us/documents/`。

### 2.46 一键脚本定型（2026-11-27 21:12）
`ReactUI_V2_16.sh` 最终流程实测 **33 秒**完成，内容窗口立即命中（waited 0s）：

1. 杀 V2 / 键盘 helper（**不杀 Juno**，复用运行中的实例，避免状态栏闪断）
2. `/app` → `/mnt/us/kpp/app16`（bind mount，已有则跳过）
3. bind mount 5.16 `appmgrd` + `libappmgr.so.1.0`，必要时重启 appmgrd
4. 启动 V2（gtkcompat + lipcfake），**同时并行启动 Juno**
5. 等 20s → 发 `first_screen_notify` → 等 8s
6. appreg 默认应用设为 KPPMainApp（补 defaultContext）+ `startdefault`
7. 轮询内容窗口（每 10s 重发 startdefault 兜底）
   - 修复点：原来 `grep -v 'KPPMainAppV2"'` 会把内容窗口行（类名就是 KPPMainAppV2）误排除，
     导致每次都跑满 60s；改为 `grep 'L:A_N:application' | grep 'ID:com.lab126.KPPMainApp'`
8. 藏旧 Java 工具栏（titleBar_ID:system / searchBar_ID:system）
9. 键盘 helper

已推送 `/mnt/us/kpp/ReactUI_V2_16.sh` + `/mnt/us/documents/`。

### 2.47 新版阅读器真相 + 5.13.7 jar 级联离线准备（2026-11-28）
**结论：5.16 的"新阅读器"不是独立 App，而是「Java 阅读引擎 + KPP Chrome 顶栏」。**
- 5.16 `Reader-utils.jar` 内含 `configureChrome` / `topNavBar` / `secondaryButtons` / `KPP_BACK`：
  Java 侧构造 JSON → `setProperty("configureChrome")` 到 `com.lab126.chromebar`（= 运行中的 V2）→
  V2 的 `stringToChromeTemplate` 渲染出 5.16 风格顶栏/二级工具栏/上下文菜单。
- `KPPReaderStandalone/KPPReader.js` 是**样例工程**（770KB 里绝大部分是 RN 框架，业务只有 Hello World）。
  探针实测：`KPPReaderApp` 的 `NativeModules` **为空**，`KPPReaderReactNativeModule` 在所有 5.16 固件
  （PW3 5.16.2.1.1、PW5 5.16.2.1.1 的 /app、/usr/lib、/opt jar、/opt/var/local 模板）里都不存在。
- PW5 5.16 的 `KPPReaderStandalone` 与 PW3 **md5 完全相同** → 新阅读器不是随固件预装的独立包。

**5.12 ↔ 5.13.7 静态兼容性分析**（新工具 `tools/jar_compat.py`，含继承链解析）：
- 基线：5.12.2 全量 548 jar（15926 类）
- S1（6 jar）：**缺失方法/字段 = 0**，仅 28 个缺失类，全部来自：
  `reader-commons`(13)、`kaf.jar`(6: fastmetrics/UXFlavor/mobileWeblab/MetricsPublisherUtils)、
  `kafui.jar`(3 WayPoint*)、`ReaderContentSDK`(ResultOccurrence)、`displaycontroller`(ProgressiveDownloadEvent)、
  `app_utilities`(ProgressiveDownloadUtils)；另有 2 个 5.13.7 也没有的类（ACX/MediaPlayer，仅音视频路径用）。
- 部署集定为 **S1+S2 = 14 jar**（`EInkFastMetricService` 的类已合并进 staged `ReaderSDK-impl.jar`，
  因为 5.12 的 /opt/amazon/ebook/lib 只读且没有该文件可挂）。

**离线产物**：
- `/home/Daniel/kindle-backups/reader5137/` — 14 个 5.13.7 jar（含合并后的 ReaderSDK-impl.jar）
- `device/Reader_5137_Install.sh` / `device/Reader_5137_Uninstall.sh` — bind mount + 重启 framework
- `tools/jar_compat.py` — jar 级静态链接检查（可复用）

**待设备回来验证**：
1. 推 14 jar 到 `/mnt/us/kpp/lib5137/`，跑 Install → 打开一本书
2. 看 V2 日志是否出现 `Getting temporary config` → `ButtonNeedsUpdate ... with: [...]`（非空即成功）
3. 若 `KPPChromeUtils` 闸门关闭：查 `/var/local/java/prefs/reader.pref` 的
   `isKPPChromeEnabled` / `KPPChromeEnabledApps`，或 `com.lab126.kppchromebar` lipc 源是否存在
4. 若仍不行，退回自注入 `configureChrome` JSON（schema 已从 JSONUtils 反汇编得到）

### 2.48 5.20.1（Kindle 11th 2024）新阅读器实现分析（2026-11-28）
解包 `update_kindle_11th_2024_5.20.1 (1).bin`（407MB，mt8110_bellatrix）后确认：

**5.20 的阅读器是全新原生架构，不再是「Java 引擎 + KPP 顶栏」：**
- `/app/bin/KPPMainAppV2` 内部自带 `krpp::KPPReaderModule` / `krpp::KPPReaderReactNativeModule`
  （RN 桥 + `KPPReaderModule/src/ViewManagerNativeImpl.cpp` 原生视图）→ 阅读器 UI 在 V2 里，JS 在
  `KPPMainApp.js.hbc`（与主页同一个 bundle）
- 引擎是独立原生服务：`KindleEinkReaderDaemon-1.0.2551.0`、`EInkReader-1.0.28841.0`、
  `EReaderAppSDK-1.0.19349.0`、`libEReaderAppSDKShared.so`（955KB）、`KPPReader-1.0.283656.0`、
  `IntelliScript-1.0.7612.0`
- IPC 走 **Orpheus**（`orpheus::framework::ipc::IPCFClientWrapper<...>`），不是 5.12 的 lipc
- 资源：`/app/KPPMainApp/res/KPPUIReader/`（图标、教程、Plugins/PinnableContent）
- 5.20 仍保留 Java `Reader.jar`（兼容/回退），但主阅读路径已不走它

**对 5.12 移植的结论：不可行。** 5.20 阅读器依赖 Orpheus IPC、新 daemon、新原生 SDK
（glibc/内核/init 都是 5.20 体系），不是换 jar 能解决的。5.16 是最后一代「Java 引擎 + KPP
Chrome」架构，也是 5.12 能通过 jar 级联接近的最后目标。

**离线产物（5.20）**：`/home/Daniel/kindle-backups/k520_extract/dump/app`（完整 5.20 /app，130MB）

### 2.49 重启后白屏事故 + 失败安全改造（2026-11-28）
**现象**：重启后从 KUAL 点 `ReactUI_V2_16.sh` → 白屏、Java 顶栏残着、Home 无反应。

**根因**：
1. 重启后 bind mount 全部消失（设计如此），脚本需要重新挂 app16 + 5.16 appmgrd
2. 从 KUAL/终端直接跑脚本时，UI 一变脚本进程就被连带杀掉——日志里只剩开头一行
3. 旧脚本即使没拿到 V2 内容窗口，也会**无条件隐藏 Java 顶栏并 clip 主页窗口** → 白屏 + Home 失效

**修复**：
- 脚本改成**失败安全**：只有检测到 V2 内容窗口（`L:A_N:application...ID:com.lab126.KPPMainApp`）
  才隐藏 Java 栏；否则原样保留 Java UI 并 `RESULT: FAILED`
- 删除“clip Java home”步骤（白屏主因之一）
- 运行方式必须 `setsid sh ...`（脱离终端/KUAL）

**实测**：重启后 setsid 运行，`content win=0x1a00026 (waited 0s)`，主页/Juno 全部恢复
（`reports/reboot_recovery.png`）。

**重启后的正确顺序**：
1. 等 Java 书库出现
2. 点 “SSH On (tap to start)”
3. `ssh ... 'setsid sh /mnt/us/kpp/ReactUI_V2_16.sh'`
4. 若失败：脚本会自动保留 Java UI，不会白屏

### 2.50 支持“直接点脚本启动”（自脱离）(2026-11-28)
之前点图标启动白屏的原因：脚本是被 UI/启动器拉起的，UI 变化会连同进程组一起被杀
（日志只剩一行），而旧脚本又无条件藏栏/clip → 白屏。

修复（`ReactUI_V2_16.sh` 头部）：
```sh
if [ "${KPP_V2_DETACHED:-0}" != "1" ]; then
    export KPP_V2_DETACHED=1
    exec setsid sh "$0" "$@" < /dev/null > /dev/null 2>&1
fi
```
再加启动前等待 X + cvm 就绪（最多 60s）。

实测：`sh /mnt/us/kpp/ReactUI_V2_16.sh`（模拟点图标，不加 setsid）→ 启动器立即返回，
脚本在新会话完成：`content win=0x1a0001d (waited 0s)`、`RESULT: DONE`。

**结论**：现在可以直接在 Kindle 上点 `/mnt/us/documents/ReactUI_V2_16.sh` 启动，
失败也会保留 Java UI（不会白屏）。

### 2.51 阅读器顶栏注入：V2 真实协议 + 进程内假配置（2026-11-28 深夜）
**反汇编 V2 `ChromebarConfigurationListener::onConfigureChrome`（0x39e05d）得到真实协议：**
```
value → parseJson → getType()==5 (object)
      → value["requestValue"].getType()==5
      → value["requestValue"]["appId"] ...
```
即 chromebar 转发给 V2 的格式是 **`{"requestValue": <阅读器配置>}`**，
而 Java 阅读器发的是内层配置本身。

**目标源确认**：`com.lab126.chromebar`（不是 kppchromebar / KPPBridge）。
在真机上直接 `lipc-set-prop com.lab126.chromebar configureChrome` 偶尔能进 V2 监听器
（曾出现 `Received a non-expected json value`），但该源实际由 Java(cvm) 持有，
V2 只在特定时刻接管，重复发送不再响应。

**改为进程内假配置（不依赖源归属）**：`tools/lipcfake.c` 新增
- `LipcGetStringProperty(com.lab126.chromebar, lastChromeConfig)` → 返回
  `/mnt/us/kpp/reader_chrome.json` 的内容（V2 启动时确实会读，日志已验证
  `FAKE GETS chromebar/lastChromeConfig (321 bytes)`）
- `LipcSetIntProperty(..., replayChromeConfig)` 与 `lastChromeConfig` 写入 → 假成功

**当前未完成**：真机上点开书后阅读器会很快退回主页（reader 窗口一闪），
没能在“阅读器前台”时刻验证按钮渲染。下一步：查阅读器为何退出（V2/Java 日志），
再在切换瞬间让 V2 读取假配置。

**QEMU 侧**：在 5.16 客机用全局 `/etc/ld.so.preload` 注入 lipcspy 导致
cvm/V2 undefined instruction 崩溃；客机 framework 卡在 starting（需用户重置实例）。
教训：不要在 QEMU 里用全局 preload；如需抓包改用 Java debug 日志或仅对单进程预载。

### 2.52 【成功】5.16 新版阅读器顶栏在 5.12 上渲染出来了！（2026-11-28 18:00）
**关键突破：进程内注入 lastChromeConfig + 正确的启动时机。**

**触发条件**（已实测）：V2 启动时如果阅读器正在前台，它会读取
`com.lab126.chromebar/lastChromeConfig` 来恢复配置。lipcfake 在该调用上返回
`/mnt/us/kpp/reader_chrome.json` 的内容，V2 直接采用并渲染。

复现步骤：
1. 打开一本书（阅读器前台，activeApp=com.lab126.booklet.reader）
2. `kill -9 $(pidof KPPMainAppV2)`
3. 手动启动 V2（LD_PRELOAD=libgtkcompat.so:lipcfake.so）
4. V2 日志出现 `FAKE GETS chromebar/lastChromeConfig (1618 bytes)`
5. 阅读器顶部出现 5.16 风格工具栏

**证据**：`reports/reader_new_toolbar_working.png`
可见按钮：← Home、Aa、图片、书签、搜索、⋮，第二行 Aa PAGE DISPLAY ⌄ / GO TO / 书签，
底部 Loc 1 of 1 / 100%。

**配置**：`device/reader_chrome_516.json`（从 QEMU 5.16 客机抓到的真实 payload，
navBarConfig / buttonsConfig / inBookButtonsConfig / notifyLegacyApp / imageSrc.uri）。

**遗留问题**：顶部还有 Java home 的 "Home | Library" 条和重复行（Java 窗口透出），
需要隐藏 Java 栏/调整层叠；另外需要把“阅读器前台时重启 V2”做成自动化。

### 2.53 阅读器布局修正（2026-11-28 18:01）
V2 在“阅读器前台”启动时会把主页 chrome 的布局算错，需要修正：
- `kppBottomChrome`（Home/Library 主页底栏）被错误放在 y=0 并显示在阅读器顶部 → **unmap**
- `appToolBar`（5.16 阅读器工具条）在 y=0、压住 Juno → 移到 `0,56,600,70`
- `JunoStatusBarWindow` 提到最上层
- 效果（`reports/reader_new_toolbar_final.png`）：
  Juno（时间/电量/WiFi）→ `← Home  Aa  …  书签 搜索 ⋮` → `Aa PAGE DISPLAY ⌄ / GO TO / 书签`
  → 正文 → 底部 `Loc 1 of 1 | 100%`（Java 阅读器自带页脚，正常阅读信息）

**结论**：5.16 新版阅读器顶栏已在 5.12 实机渲染成功，且**不需要换任何 jar**。
剩下的工作是自动化（打开书时自动重启 V2 注入配置 + 修正布局）。

### 2.54 Plan A 定稿：注入 + 自动守护（2026-11-28）
**Plan B（换 5.13.7/5.16 阅读器 jar）永久关闭**：混淆字母不同（5.16 `Log.uY` vs 5.12 `Log.sk`），
换 jar 必须连整个 Java 阅读器栈一起换；实测 14-jar bind mount 会让 framework 崩溃自动重启
（用户确认“炸了重启”）。真机不再做 jar 替换。

**Plan A 组件**：
- `device/reader_chrome_516.json` — 精简配置：只保留 V2 自己能处理的按钮
  `KPP_EXIT_BOOK / KPP_SEARCH / KPP_MORE`，去掉需要 notifyLegacyApp 的 Aa/GoTo/Notes/Bookmarks
- `device/V2_ReaderMode.sh` — 阅读器前台时重启 V2（触发 lastChromeConfig 恢复），
  藏 `kppBottomChrome` 与 `kppFullScreenSearch`，`xraise appToolBar`；
  **不再用 xmap3 移动 appToolBar**（疑似破坏触摸输入）
- `device/V2_UIWatch.sh` — 守护进程：监听 activeApp，进入阅读器自动执行 ReaderMode；
  回主页时修正底栏位置；`ReactUI_V2_16.sh` 启动时会自动拉起它

**待设备恢复后验证**：点击 ← Home / 搜索 / ⋮ 是否有效。

### 2.55 【定稿】5.16 阅读器顶栏：自动注入 + 可返回（2026-11-28 19:10）
**最终可用状态**（截图 `reports/reader_inputonly.png` / `reports/reader_auto_final.png`）：
```
[Juno] 19:09  WiFi  99%
← Home   Aa   ☰   🖼   🔖   🔍   ⋮      ← KPP 画的 5.16 顶栏
[Aa] PAGE DISPLAY ⌄        GO TO   🔖    ← 5.12 Java 阅读器自带栏（功能可用）
正文……
Loc 1 of 1 | 100%
```
点 `← Home` 位置 = 退出阅读器回主页（透明热区执行 `appmgrd close 1`）。

**四个关键坑（都踩过）**：
1. **`inBookButtonsConfig` 不能为空**。清空后 V2 不报错但整条顶栏不渲染。
   → `device/reader_chrome_516.json` 用 QEMU 抓到的**完整** payload（1617 字节）。
2. **顶栏是沉浸式的**：进阅读器后要点一下顶部才会滑出。所以 `V2_ReaderMode.sh`
   自动在 (300,62) 点 3 次；**不能用 y=8**，那会打开 Juno 快捷设置面板。
3. **不要 xmap3/xredraw appToolBar**。重映射后 V2 不重绘，阅读器全屏刷新会把它抹掉。
4. **返回热区必须是 InputOnly 窗口**。InputOutput + 无背景会在共享 framebuffer 上
   画出垃圾（表现为 "← Home" 区域花屏），InputOnly 既吃点击又完全不画。

**自动流程**（`ReactUI_V2_16.sh` 启动时拉起 `V2_UIWatch.sh`）：
- activeApp → `com.lab126.booklet.reader` ⇒ `V2_ReaderMode.sh`：重启 V2（触发
  `lastChromeConfig` 恢复）→ 藏主页 chrome → 点顶部 3 次露出顶栏 → 起返回热区
- activeApp → `com.lab126.KPPMainApp` ⇒ `home_layout`：杀掉返回热区，底栏回位，
  恢复 `kppTopChrome`，Juno 置顶

**仍存在的限制（非本次引入）**：
- KPP 顶栏里的 Aa/☰/🖼/🔖 走 `notifyLegacyApp`，5.12 的 Java 阅读器不认，点了没反应；
  可用的 Aa / GO TO 用下面那行 Java 自带栏。
- 主页底部 "On your Kindle, go to…" 处有一块旧的 JAILBROKEN 卡片残影（早于本次工作）。
- Juno 会被阅读器的全屏刷新盖住，下一次分钟刷新（或重启 Juno）后回来。

### 2.56 终态：快版阅读器模式（2026-11-28 19:33）
**用户验收标准**：打开书必须快、不能露出任何"坏掉"的痕迹。5.20 移植被否决
（hard-float ABI + Orpheus + daemon 直接对 eink 驱动 ioctl，PW3 与 Kindle 11 的
显示控制器不同，等于移植整个 OS）。

**最终行为**（`V2_ReaderMode.sh` 快版，全部后台执行）：
- 点书 → **~4 秒**正文可读（Java 阅读器直接开，V2 重启在后台进行，不再阻塞）
- 注入完成后点状态栏正下方（y≈62）→ 5.16 顶栏滑出（沉浸式，与 5.16 真机一致）
- `← Home` 热区 = InputOnly 窗口执行 `appmgrd close 1`（唯一可靠的退书方式）
- 翻页会盖掉顶栏：属预期行为（Java 阅读器全屏重绘），再点顶部即可

**设备身份注意**：用户设备是 **Kindle 7（K7/ PW3 同代 muscat）**，不是 KPW3。
QEMU 测试里跑的是 kpw3 实例（同为 muscat 板），固件包为 PW3 5.16.2.1.1——
与 K7 5.16.2.1.1 同框架，之前所有分析仍然成立。

**实测时序**：T0 发 `appmgrd start` → T+4s 正文可读（activeApp=booklet.reader，
截图 `reports/fast_cycle.png` 无任何 KPP 残影）；T+30s 注入完成
（`toolbar revealed, hotspot ready`），此后点顶部出现 5.16 顶栏
（`reports/fast_final.png`）。

### 2.57 按钮动作通道最终结论（2026-11-28 19:54）
用户指出 5.12 Java 阅读器本身有 Aa/GO TO/书签功能，要求查明能否直接调用而非转发触摸。
深挖结果：

**5.12 Java 阅读器的 lipc 接口**（ReaderSDK-impl.jar 反汇编 + 实测）：
- `com.lab126.booklet.reader`: go/load/unload/pause/searchSelection —— 无 UI 动作
- `com.lab126.reader.operations` (BookActionsLipc): 只有 `invoke` 一个属性，
  且只接受 **`chrome`** 一个值（显示 chrome），其他值 lipcErrInvalidArg
- 5.12 的 `kafui.jar` ChromeBarController 是给 5.12 自己的 Java chrome 用的，
  不接受外部命令
- **没有** 打开字体面板/目录/书签的 lipc 命令。5.16 的 KPPBridge 源在 5.12 不存在。

**结论：这些动作只能通过合成点击 Java 工具栏的固定坐标触发**（已实测：
Aa 菜单、FontDialog、GotoTabDialog、书签全部成功）。热区方案（xhotspots）
是唯一可行路径，非权宜之计。

**xhotspots 设计**（tools/xhotspots.c）：InputOnly 热区叠在 KPP 顶栏按钮上，
点击后重放坐标：
- back  (0,56,120x70)   → appmgrd close 1
- aa    (240,56,160x70) → xtap 60,155 + 600ms + xtap 135,232
- goto  (400,56,80x70)  → xtap 458,155
- bookmark(480,56,50x70)→ xtap 529,155

### 2.58 【完成】热区方案实测通过（2026-11-28 20:07）
xhotspots 四个热区全部实测成功（设备真书 Kindle Users Guide, 1007 页）：
- Aa (300,88) → 弹出 FONT/PAGE/READING/THEMES 字体面板 ✅
- GO TO (430~440,88) → 弹出 Go To 对话框（Contents/Notes + 章节列表）✅
- 书签 (490,88) → 右上角书签角标出现/消失（切换）✅
- ← Home (60,88) → 退出阅读器回主页 ✅
注意：热区必须先点顶部露出顶栏才能点（沉浸式）；xhotspots 在回主页时被
UIWatch 的 home_layout 杀掉，进入阅读器时由 ReaderMode 重新拉起。

### 2.59 时序优化最终数据（2026-11-28 20:26）
实测完整周期（主页→点书→顶栏就绪）：
- T+4s：正文可读（Java 阅读器前台，无任何残影）
- T+16s：V2 后台重启完成、顶栏注入完成、热区就绪（用户点顶部即滑出）
- Juno 消失现象澄清：Aa 面板打开即进入沉浸模式，Juno 自动隐藏是 5.16 原生行为
  （真机同样如此），不是 bug。关闭面板/翻页后点顶部，Juno 随顶栏一起恢复。
- 翻页盖掉顶栏同理：沉浸模式自动隐藏，点顶部即回。

结论：速度瓶颈已消除（注入全程后台），Juno/顶栏"消失"为沉浸模式正常表现。

### 2.60 开源合规：设备端提取工具（2026-11-28 20:30）
**问题**：开源时不能包含任何 Amazon 固件内容（KPPMainAppV2/.hbc/.so/图标等
均为其版权软件），否则有法律风险。

**方案**：`device/kpp_extract.sh` —— 用户在自己设备上（升级到 5.16.2.1.1 后）
运行，从设备自己的 /app 和 /usr 提取运行所需的文件到 /mnt/us/kpp/：
- app16/（57.7MB：KPPMainAppV2、JunoStatusBarDriver、js bundle、58 个图标、全部 .so）
- appmgr516/（appmgrd + libappmgr.so.1.0）

**验证**：提取的树与当前设备上的 app16 逐字节一致（md5 对比通过），
ReactUI_V2_16.sh 无需任何修改即可使用。仓库本身只含自研代码（sh/C/json），
不含任何固件二进制。合规说明见 reports/OPEN_SOURCE_NOTES.md。

### 2.61 修复：设置页出现阅读器顶栏（2026-11-28 20:39）
**现象**：主页 → ⋮ → Settings 打开设置后，页面顶部残留阅读器工具栏
（← Home / Aa / …）。

**根因**：UIWatch 的 home_layout 只在「上一个应用是阅读器」时才清理热区。
打开设置走的是 KPP→booklet.settings，热区（root 窗口上的 InputOnly 覆盖层）
仍然活着——它们叠在 y=56..125，会吞掉设置页自己的工具栏点击，且 V2 若在此
期间重启会恢复阅读器 chrome。

**修复**（V2_UIWatch.sh）：`case` 改为默认分支——任何**非阅读器**应用切换
都立即杀热区；只有 KPPMainApp 才做 home_layout。设置页已验证干净
（appToolBar=0，hotspots 无进程）。

### 2.62 设置页调查结论（2026-11-28 20:56）
**5.16 的设置 app 没有独立可安装的 KPP 版本**：
- V2 里的 KPPSettings（946 个符号）只是 QuickSettings/服务提供者（数据层），
  不是完整设置 UI；设置主界面仍由 Java `settings.jar` 渲染（appreg: jar=.../settings.jar）。
- ⋮ 菜单点 Settings → `appmgrd start app://com.lab126.booklet.settings` →
  Java cvm 创建 600x680 窗口（L:A_N:application_ID:... 是 cvm 命名）。
- 因此"装 5.16 的设置 app"不可行——它和主页共享的是 chrome 顶栏，不是独立 app。

**设置页顶栏最终行为**（已修复并验证）：
- 旧问题：lipcfake 无条件提供 reader chrome → 设置页显示 ← Home/Aa/GO TO 阅读器栏
- 修复：lipcfake 加 `reader_foreground()` gate——只有 `activeApp=booklet.reader`
  时才喂 lastChromeConfig；其他应用返回空 → V2 用默认模板
- 设置页顶栏现在是 5.16 原生样式：**右上角 ✕ 关闭按钮**（settings.jar 自己画的，
  与 5.16 真机一致），Juno 正常
- 主页顶栏 Search Kindle 搜索栏不受影响

**中途踩坑记录**：
- 误把 Java 的 searchBar_ID:system map 回来想给设置用（用户纠正：那是 Java 旧栏，
  5.16 设置顶栏就是 ✕）→ 已撤销，恢复 V2 kppTopChrome + 藏 Java 栏

### 2.63 Settings.jar 三轮实验：全部失败，路线关闭（2026-11-28 21:40）
换 5.16 settings.jar 做了三轮实验（每轮都有非易失日志，靠它快速定位）：

| 轮 | utilities.jar 版本 | 结果 | 原因 |
|---|---|---|---|
| 1 | 原版 5.16 | 炸 | Log.class 缺 sk/uY → portability-impl NoSuchMethodError |
| 2 | 删整个 log 包 (24类) | 炸 | portability-impl ClassNotFoundException: Log（删过头） |
| 3 | 5.16 内容 + 5.12 Log.class 杂交 | 炸 | **仍然** NoSuchMethodError Log.sk |

**根因（最终）**：调 `Log.sk` 的是 `com.lab126.linux.arm.SystemServicesProvider`，
它存在于 portability-impl.jar。5.12 版本的它引用的是 `sm()`（我们反编译确认），
但运行时却调 `sk()`——说明 OSGi 环境里混入了另一个版本的 SystemServicesProvider
（没有哪个 5.16 jar 静态引用 sk，矛盾未完全解释，可能来自 cvm 内置 classpath 或
libdevutils.so 原生钩子）。每次 framework 重启，SystemServicesProvider.start()
第 356 行稳定触发 sk → 崩。

**结论：settings.jar 路线判定不可行。** OSGi classloader 混合 5.12/5.16 类的
行为不可预测，无法通过删类/杂交类绕过。日志设施（settings516.log +
cvm_console.log 落盘非易失分区）已证明其价值——每轮失败 5 分钟内定位。

**教训**：不要把 5.16 jar 混进 5.12 OSGi framework。可行边界就是之前验证的：
bind mount /app（KPP UI 部分，V2 自己加载，不进 OSGi）——settings 是 Java
bundle，躲不开 OSGi，所以死路。

### 2.64 Round J 判定 + 最终收尾（2026-11-28 22:06）
子代理基于日志判定选 A（放弃 settings.jar 替换）：
- Round I 失败根因确认：ClassNotFoundException MediaPlayerImpl + UITestBridgeImpl
  —— 正是静态检查标记"仅音视频用"的那 2 个缺失类。OSGi bundle 依赖不解析会
  连带 framework 崩溃，Round J 用相同 16 挂载无法提供这些类 → 成功率≈0。
- 设备已恢复：V2(pid 6328) + Juno(6330) + cvm(4441) 全部健康，
  实验挂载 0，主页正常渲染（final_state_v2.png）。

**最终架构定稿**：
| 组件 | 来源 | 方式 |
|---|---|---|
| 主页/Library/设置 chrome | 5.16 /app 树 | bind mount（V2 自加载，不进 OSGi）|
| 阅读器顶栏+热区 | V2 注入 + lipcfake | 进程内，零系统改动 |
| 设置内容/阅读引擎 | 5.12 原版 Java | 不动（OSGi 边界）|
| 开源合规 | kpp_extract.sh | 用户自提取，零固件分发 |

**新增可复用资产**：Settings516_RoundJ.sh（带占位挂载的完整实验脚本，留档）、
utilities_hybrid 系列（4 个版本）、5.12.2.2 真机 utilities.jar 备份。

### 2.65 Round J+ 复查：settings.jar 路线最终死刑（2026-11-28 22:18）
用户问"能否伪造缺失的两个类"——复查发现两个关键事实：

1. **MediaPlayerImpl/UITestBridgeImpl 的 CNFE 不是致命的**：它们是
   FrameworkServiceManager 加载服务时的 ERROR 日志，cvm 活着、主页正常。
   子代理把它们误判为 Round I 死因。

2. **真正的死因链**（Round J 后补测确认）：
   - 只挂 jar（不挂 native）：framework 能起，但点 Settings → 5.16 settings.jar
     加载 → framework/cvm 立刻 undefined instruction + segfault（死因未明，
     但稳定复现）
   - 连 liblipcjni 一起换（5.16 native）：cvm 线程成片 segfault（addr:40055000，
     堆损坏）——5.16 liblipcjni 与 5.12 liblipc/cvm 的 ABI 不兼容
   - 符号表检查全部通过（缺 0 符号），死在结构体布局/内部协议层

**结论**：settings.jar 需要整个 5.16 Java+native 运行时（不止 16 个 jar，
还有全部 native .so 和 cvm 自身），单点替换/杂交均不可行。此路线彻底关闭。

**附带发现**：FrameworkServiceManager 对加载失败的服务只打 ERROR 不崩溃——
这个容错模式与 OSGi bundle 失败（framework 崩）不同。

设备已恢复干净：0 实验挂载，cvm 正常，V2 重启完成（RESULT: DONE）。

---

## §3 项目总结：ReactUI on K7（5.12.2.2 跑 5.16 KPP UI）

### 3.1 最终成果

在 Kindle Paperwhite 3 / Kindle 7（K7, muscat 板, 固件 5.12.2.2, 越狱）上运行
5.16.2.1.1 的 KPP UI：

| 功能 | 状态 | 实现 |
|---|---|---|
| 主页（Search Kindle/Library/推荐） | ✅ | bind mount 5.16 /app 树 + 5.16 appmgrd |
| Library 网格 | ✅ | 同上 |
| 原厂设置页（原生工具栏） | ✅ | 同上（顶栏 ✕ 样式与 5.16 一致） |
| Juno 状态栏（时间/WiFi/电量） | ✅ | 5.16 JunoStatusBarDriver |
| 阅读器 5.16 顶栏（←Home/Aa/☰/🔖/🔍/⋮） | ✅ | V2 注入 + lipcfake lastChromeConfig + xhotspots 热区 |
| 阅读器正文/翻页 | ✅ | 5.12 Java 阅读引擎（原版，未动） |
| 点书速度 | ✅ | T+4s 可读，T+16s 顶栏后台就绪 |
| 一键启动/重启恢复 | ✅ | ReactUI_V2_16.sh（自脱离+失败安全），PostReboot_Recovery.sh |

### 3.2 核心技术栈

1. **bind mount 策略**：所有 5.16 内容经 bind mount 挂载，零系统分区写入，
   重启即恢复原厂。
2. **lipcfake.so**：openlipc interposer——伪造 appmgrd/activeContext、
   chromebar/lastChromeConfig（按前台应用 gate）、kppchromebar/pill 等。
3. **chrome 注入协议**（反汇编获得）：
   `{"requestValue":{navBarConfig:{template,buttonsConfig,inBookButtonsConfig,...}}}`
   → `com.lab126.chromebar/lastChromeConfig`；V2 启动时若阅读器前台则恢复并渲染。
4. **xhotspots**：InputOnly X 窗口热区，把 KPP 顶栏按钮点击重放到 Java 阅读器
   工具栏固定坐标（Aa 两连击→FontDialog；GO TO→GotoTabDialog；书签→角标切换）。
5. **UIWatch 守护**：监听 activeApp，进阅读器自动注入，回主页自动清理。

### 3.3 关键教训（按代价排序）

1. **Java bundle 不可跨版本换**（炸机 ×4）：OSGi classloader 混加载
   5.12/5.16 类行为不可预测；混淆方法名每版漂移（Log.sk/sm/uY/vt）；
   native .so ABI（结构体布局）不兼容导致堆损坏。**能换的只有 /app 树**
   （V2 自己 dlopen，不进 OSGi）。
2. **日志必须落非易失分区**：settings516.log + cvm_console.log 使每轮炸机
   5 分钟内定位根因，/var/log/messages 重启即丢不可依赖。
3. **沉浸模式不是 bug**：5.16 阅读器顶栏自动隐藏、Aa 面板打开时 Juno 隐藏，
   都是真机原生行为。
4. **xmap3/xredraw 别用在 RN 窗口上**：重映射后 V2 不重绘，阅读器全屏刷新
   会把它抹掉；热区必须 InputOnly（否则共享 framebuffer 出垃圾）。
5. **点脚本启动必须自脱离**（setsid + exec）：UI 变化会连带杀掉启动器
   进程组，旧脚本因此白屏过。
6. **KAF 应用不在固件里**：KPPUIReader/KPPReader 是注册后下发，PW3/PW5
   5.16 固件 + 出厂 local.sqsh + QEMU 离线部署全部没有；不用找了。
7. **5.20 阅读器不可移植**：原生 daemon（KindleEinkReaderDaemon）+
   Orpheus IPC + 新 SoC 显示驱动，等于移植整个 OS。

### 3.4 开源合规

- 仓库只含自研代码（sh/C/py/json），零 Amazon 固件内容。
- `device/kpp_extract.sh`：用户在自己的 5.16.2.1.1 设备上运行，从设备提取
  app16/（57.7MB）+ appmgr516/，逐字节验证与开发机一致。
- 合规细节见 reports/OPEN_SOURCE_NOTES.md；发布前自查命令在文档里。

### 3.5 已知限制（交付时明示）

- KPP 顶栏 Aa/☰/🔖 走热区转发，搜索面板是 V2 原生；⋮ 菜单原生命令。
- 翻页会盖掉顶栏（Java 全屏重绘）——点顶部即回，与 5.16 沉浸式行为一致。
- Juno 被阅读器刷新盖住后，下一次分钟刷新恢复。
- 设置页内容排版为 5.12（仅顶栏 ✕ 是 5.16 样式）——OSGi 边界，不可逾越。
- 主页 "On your Kindle, go to…" 处有 JAILBROKEN 卡片残影（越狱工具自身）。

### 3.6 实验编号索引（细节见对应 §2.x）

| 实验 | 结论 | 节 |
|---|---|---|
| lipcfake 伪造 activeContext | 必需（V2 解析 3 段式 context） | §2.44 |
| chrome 注入协议 | requestValue 包裹；完整 payload 从 QEMU 抓取 | §2.51, 2.52 |
| 5.13.7 阅读器 jar 级联 | 放弃（炸 framework；混淆漂移） | L14, §2.54 |
| 5.16 settings.jar | 放弃（AB 轮炸机；ABI 不兼容） | §2.63-2.65 |
| KAF 包搜寻 | 固件内无，注册后下发 | §2.47 |
| 5.20 阅读器移植 | 不可行 | §2.48 |

### 3.7 Start_ReactUI.sh：唯一入口脚本（2026-11-28 22:30）
把全部启动/管理功能合并到一个脚本（设备/仓库各一份，documents 里也有）：
- `点脚本`（或 `sh Start_ReactUI.sh`）= 全启动：mounts → appmgrd → Juno → V2 →
  adoption → 藏 Java 栏 → UIWatch → **Juno 健康监视器**（每分钟探 lipc，
  卡死自动重启 Juno+V2，解决跑久后 Juno 卡死几何丢失问题）
- `sh Start_ReactUI.sh extract` = 从本设备 /app + /usr 生成 app16/appmgr516
  （开源自提取，5.16 设备跑一次即可）
- `sh Start_ReactUI.sh stop` = 全停（杀进程+卸挂载）
- `sh Start_ReactUI.sh status` = 状态查询
- 树缺失时自检：固件是 5.16 则自动 extract；否则报错引导
已知坑：stop 后重新 start 时 adoption 可能丢失导致内容窗口白屏——
再点一次脚本（或重启 V2）即恢复。首次启动成功率高。

### 3.8 Store 顶栏：原生行为，非 bug（2026-11-28 22:35）
Store（Mesquite webview 应用）有自己的应用内顶栏：
- 沉浸式：进入后顶栏自动隐藏（刚进 store 时看不到）
- 点屏幕顶部 → 滑出自带栏：🔍 搜索、⋮ 菜单、✕ 关闭（返回主页）
- V2 的 kppTopChrome 在 store 前台时自动让位（unmap），这是 V2 对
  非 KPP chrome 应用的正常处理
之前"store 没有顶栏"的观察只是沉浸式隐藏，点顶部即可。无需修复。

### 3.9 KOReader Swipe 动画可行性评估（2026-11-28 23:10）
用户问能否给 5.12 原生阅读器注入 KOReader 的 Swipe_Animation（擦除翻页动画）。

**技术对比**：
- KOReader 插件原理：自己渲染每一帧 → 对 eink controller 连发局部快速刷新
  （A2/DU waveform），15ms 一帧 → 墨水屏实现"擦除渐显"动画。它跑在 KUAL 里，
  完全接管渲染管线，所以可行。
- 我们的阅读器：5.12 Java ReaderSDK（cvm 里），翻页由 displaycontroller +
  eink 驱动内部完成，java 层没有逐帧渲染入口。

**PW3 硬件能力确认**（实测）：
- /proc/eink/panel + waveform 接口存在
- eips 支持 wave_mode=257（快速 PARTIAL 刷新）连续调用，150ms/帧无阻塞
- 即：**底层硬件完全支持 wipe 动画所需的刷新能力**

**但注入路径不存在**：
- Java 阅读器翻页时由 native displaycontroller 直接刷屏，不走 Java 可拦截的
  帧管线；没有 lipc/lipc-java 接口能注册"翻页前回调"来逐帧动画
- 唯一理论路径 = 替换 ReaderSDK 翻页实现（已判定不可行，OSGi 炸），
  或给 eink 驱动写 hook（内核层，风险等级完全不同）

**结论：给系统阅读器加 KOReader 式动画 = 不可行。**
替代方案：想体验动画效果只能装 KOReader 本身（KUAL 启动，与原生阅读器共存）。

### 3.10 开源就绪（2026-11-28 22:45）
- 索引已剥离：worktmp/（1117 文件：jar/hbc/V2 二进制）、keys/、firmware/、
  extract/、redeploy/、ssh_kit/、73 个 ARM 编译产物
- squash 发布树验证通过：6.2MB / 381 文件 / 零固件内容 / 零密钥
- README.md（安装指南）+ reports/PUBLISH_CHECKLIST.md（两种发布路径 +
  发布前 grep 命令）+ reports/OPEN_SOURCE_NOTES.md（法律说明）
- 发布命令：git archive HEAD → 新仓库 → git init/push（推荐，单 commit 零风险）

### 3.13 项目命名（2026-11-29）
名称定为 **KPP Nova**（"KPP 焕新"）：
- 避开已被占用的 ReKindle / Paperwhite OS / KPPLauncher
- Nova = 新生/新星，短、好记、搜索不撞名
- 仓库：`kpp-nova`，公开；许可证 MIT
- 入口脚本对外名 `Start_KPPNova.sh`（内部仍 exec 原 `Start_ReactUI.sh`，
  兼容已部署设备）
- README 标题、简介、截图区、许可证区全部改为 KPP Nova 品牌
