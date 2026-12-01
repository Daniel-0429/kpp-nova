# KPP Nova —— 让旧 Kindle 用上 5.16 新界面

[English](README.md)

**把 5.16 的 Kindle 新界面，搬到你的旧 Kindle 上 —— 免刷机、不碰系统分区、随时可恢复。**

**KPP Nova** 在 **Kindle Paperwhite 3 / Kindle 7**（2015 年的墨水屏设备，
固件 5.12.2.2，已越狱）上运行 **5.16.2.1.1 的 KPP 全新界面**：现代卡片式
主页、书库网格、新版阅读器顶栏、Juno 状态栏——点一下，四十秒，全部换新。

## 为什么值得装

- 🆕 **旧机新颜** —— 2015 年的设备跑上亚马逊 2023 年的新界面：圆角卡片、
  书籍封面、WiFi/电量状态栏、全新阅读器工具栏。
- 🔒 **免刷机、零变砖风险** —— 不写入任何系统分区，全部改动都是 bind
  mount：**重启一次，原厂系统分毫不差地回来**。
- 📖 **阅读体验原汁原味** —— 翻页、词典、生词本、X-Ray 全部照旧（还是
  5.12 原生引擎）；只是顶栏换成 5.16 新样式（←返回 / Aa 字体 / ☰ 目录 /
  🔖 书签 / 🔍 搜索 / ⋮ 菜单，全部真实可用）。
- 🩹 **自愈能力** —— 状态栏卡死自动重启；启动脚本失败安全（万一新版
  UI 起不来，原厂界面原样保留，绝不白屏）。
- 📦 **一键脚本** —— `Start KPP Nova` 一个图标搞定一切：挂载、守护进程、
  顶栏注入、监视器。在书库里点一下，等 40 秒。
- ⚖️ **法律干净** —— 仓库不含任何 Amazon 固件内容；界面文件由
  `kpp_extract.sh` 从你自己的设备上提取、自用。

## 成品一览

| 组件 | 来源 |
|---|---|
| 主页 / 书库网格 / 商店入口 | 5.16 KPP UI（bind mount 用户自提取的固件文件） |
| 阅读器 | 5.12 原生 Java 引擎 + **注入的 5.16 顶栏** |
| 设置页 | 5.12 原版（顶栏 ✕ 样式与 5.16 一致） |
| 状态栏 | 5.16 Juno + 卡死自动重启监视器 |

## 截图

| 主页 | 阅读器 + 5.16 顶栏 |
|---|---|
| ![home](docs/screenshots/home_final_clean.png) | ![reader](docs/screenshots/reader_inputonly.png) |

| 目录 / Aa 行 | 设置页 |
|---|---|
| ![aa](docs/screenshots/fast_final.png) | ![settings](docs/screenshots/settings_final.png) |


## 安装步骤

### 准备

1. Kindle 已越狱（见 kindlemodding wiki），能开启 SSH。
2. 一台运行 **5.16.2.1.1** 的 Kindle（同一台设备临时升级，或借一台），
   用于一次性提取 5.16 界面文件。

### 第一步：在 5.16 设备上提取界面文件

把 `device/kpp_extract.sh` 复制到 5.16 设备执行：

```sh
sh kpp_extract.sh            # 生成 /mnt/us/kpp/app16 + /mnt/us/kpp/appmgr516
```

USB 拷出这两个目录备用。

### 第二步：部署到 5.12 设备

1. `app16/`、`appmgr516/` 放到 `/mnt/us/kpp/`。
2. 编译或下载 `tools/` 里的 ARM 二进制，放到 `/mnt/us/kpp/`（见下）。
3. `device/` 下脚本复制到 `/mnt/us/kpp/`；`Start_KPPNova.sh` 额外复制到
   `/mnt/us/documents/`（书库里可直接点）。

### 第三步：一键启动

书库里点 **Start KPP Nova** 卡片（或
`sh /mnt/us/kpp/Start_KPPNova.sh`）。约 40 秒完成。

`Start_KPPNova.sh` 子命令：

| 命令 | 作用 |
|---|---|
| （直接点/运行） | 启动全部服务 |
| `extract` | 从本设备（5.16 固件时）生成界面文件 |
| `stop` | 全部停止并卸载 |
| `status` | 查看运行状态 |

重启后挂载自动消失，再点一次 Start KPP Nova 即恢复。

## 编译工具

```sh
zig cc -target arm-linux-gnueabi.2.20 -O2 -o xhotspots xhotspots.c
```

`tools/Makefile` 有完整列表。主要组件：

- `lipcfake.so` — LD_PRELOAD 拦截 lipc（伪造 activeContext、注入顶栏配置）
- `xhotspots` — 透明热区（把 KPP 顶栏按钮转发到 Java 阅读器真实工具栏）
- `sendevt` — lipc 事件发送器
- `xunmap/xmap/xraise` — X11 窗口管理小工具

## 使用细节

- **阅读器顶栏**：进书后点一下屏幕顶部滑出（沉浸式）；翻页自动隐藏，
  再点顶部唤出。
- **商店**：同样有自带沉浸式顶栏（搜索/菜单/关闭）。
- **Juno 卡死**：监视器每分钟检测（仅主页前台时），自动重启，无需干预。
- **恢复原厂**：任何时候重启设备即可。

## 已知限制

- 翻页时顶栏随全屏刷新隐藏（点顶部唤回，5.16 真机同行为）。
- 设置页内部排版仍是 5.12（顶栏已是 5.16 样式）——OSGi 边界，实测不可逾越。
- 原生阅读器暂无翻页动画；想看动画可加装 KOReader（与本方案共存）。
- 主页底部可能有越狱工具自身的卡片残影，与本项目无关。

## 法律说明

本仓库**不包含任何 Amazon 固件内容**。5.16 界面文件由用户在自己的设备上
运行 `kpp_extract.sh` 提取、自用，请勿再分发提取产物。详见
`reports/OPEN_SOURCE_NOTES.md`。

## 稳定性

这套东西在一台日常使用的 Kindle 上连续跑了数周。设计上刻意保守，稳定
正是由此而来：

- **零系统分区写入** —— 所有改动都是 bind mount，重启即还原。最坏情况
  永远是"重启再点一次 Start"。
- **失败安全启动器** —— 新界面起不来时，启动器会**先退出、再藏原厂
  界面**，所以不会出现白屏卡死。
- **状态栏自愈** —— 监视器每分钟检查一次 Juno（仅主页前台时），卡死
  自动重启。数周使用中唯一类似崩溃的现象就是它，已被自动化解决。
- **阅读引擎未被触碰** —— 阅读本身是原版 5.12 引擎；顶栏只是一层覆盖
  窗口，即使显示异常也不影响阅读。

当然，这是在错配固件组件上跑的非官方方案：偶尔会有些小怪癖（封面缩略
图残留、翻页后顶栏需要点顶部唤出）。没有一样会损坏任何东西——重跑
脚本继续用。

## 文档

- `STATE.md` — 完整工程记录（协议逆向、每轮实验根因、炸机分析）
- `reports/PUBLISH_CHECKLIST.md` — 发布前检查清单
- `reports/OPEN_SOURCE_NOTES.md` — 合规细节

## 致谢

- KOReader 社区（eink 刷新接口研究）
- kindlemodding wiki 的越狱与开发文档
- KindleTool（固件解包）

## 许可证

MIT，见 [`LICENSE`](LICENSE)。脚本和工具可自由使用、修改、分发。
Amazon 固件文件**不属于**本项目，版权归 Amazon；请从自己的设备提取。
