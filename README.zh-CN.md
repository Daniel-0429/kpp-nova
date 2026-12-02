# KPP Nova —— 让旧 Kindle 用上 5.16 新界面

[English](README.md)

**把 5.16 的 Kindle 新界面，搬到你的 Kindle 7 上 —— 免刷机、不碰系统分区、随时可恢复。**

**KPP Nova** 在 **Kindle 7**（第 7 代，2014 年，主板 `wario`，固件
**5.12.2.2**，已越狱）上运行 **5.16.2.1.1 的 KPP 全新界面**：现代卡片式主页、
书库网格、新版阅读器顶栏、Juno 状态栏——点一下，四十秒，全部换新。

**一句话：给你的旧 Kindle 换一套全新系统界面。**（关键词：旧 Kindle、
old Kindle、Kindle 7 新界面、Kindle 5.12 装 5.16、免刷机改界面、
不刷机升级 UI、可随时恢复。）

## 为什么值得装

- 🆕 **旧机新颜** —— 2014 年的设备跑上亚马逊 5.16 的新界面：圆角卡片、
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
  `kpp_extract.sh` 从你自己的设备（或你自己的虚拟机）上提取、自用。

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
| ![home](docs/screenshots/home.png) | ![reader](docs/screenshots/reader_inputonly.png) |

| 目录 / Aa 行 | 设置页 |
|---|---|
| ![aa](docs/screenshots/fast_final.png) | ![settings](docs/screenshots/settings_final.png) |

## 安装步骤

分三个阶段：**第 1、2 阶段只做一次**，第 3 阶段是日常使用。

| 阶段 | 做什么 | 耗时 |
|---|---|---|
| 0 | 用仓库自带套件把 SSH 打开（不用装任何第三方包） | ~3 分钟 |
| 1 | 拿到 5.16 界面文件（推荐用虚拟机，不用动真机） | ~10 分钟 |
| 2 | 把文件和脚本拷到 Kindle 7 | ~5 分钟 |
| 3 | 点 **Start KPP Nova** | 40 秒 |

### 准备

- 一台 **Kindle 7**，固件 **5.12.2.2**，已越狱。
  **不需要预先装好 SSH**：这台机器没有 KUAL / MRPI / USBNetwork，装第三方
  包很不方便——所以仓库自带 `ssh_kit/`（静态 dropbear 套件），见**第 0 阶段**。
- 电脑上有 `git`、`python3.10+`、C 编译器和 `zig`（编译 ARM 工具）——
  或者交给 AI Agent 去装（见下文）。
- 一份 **5.16.2.1.1** 的界面文件来源，二选一：
  - **推荐：[eink-emulator](https://github.com/katadelos/eink-emulator)
    虚拟机** —— 在 QEMU 里跑真实 5.16 固件，提取文件全程不碰你的 Kindle。
    Kindle 7 与 Paperwhite 3 同为 i.MX6 `wario` 平台，二进制直接通用。
  - 或者一台临时升到 5.16.2.1.1 的真机（自己的或借的），跑同一个提取脚本。

### 第 0 阶段：打开 SSH（一次，零第三方包）

Kindle 7 装 KUAL / MRPI / USBNetwork 都很麻烦，所以仓库自带了一套最小
服务端 [`ssh_kit/`](ssh_kit/)：**静态 dropbear**（571 KB，只认公钥，
Wi-Fi 上的 22 端口），文件全部放 `/mnt/us`，靠书库里的卡片启停，
**完全不碰 rootfs**。

```sh
# 1. Kindle 用 USB 连电脑（就是个普通 U 盘）
cp -r ssh_kit /media/Kindle/                 # -> /mnt/us/ssh_kit/

# 2. 把开/关两张卡片放进书库（scriptlet 必须在 documents/）
cp ssh_kit/K7_SSH_On.sh ssh_kit/K7_SSH_Off.sh /media/Kindle/documents/

# 3. 生成你自己的密钥（套件里只有模板，不含任何私钥）
ssh-keygen -t ed25519 -f ~/.ssh/kindle7
cp ssh_kit/authorized_keys.example /media/Kindle/ssh_kit/authorized_keys
cat ~/.ssh/kindle7.pub >> /media/Kindle/ssh_kit/authorized_keys
```

（挂载点按系统不同：Linux 是 `/media/Kindle`，macOS 是
`/Volumes/Kindle`，Windows 是 `E:\`。）

4. 安全弹出 Kindle，确认连上 Wi-Fi，在书库里点 **K7 SSH On**
   （仓库里的 `device/SSH_On.sh` 卡片会直接在屏幕上打出 IP）。
5. 电脑上连接：

   ```sh
   ssh -i ~/.ssh/kindle7 root@<kindle-ip>
   ```

状态与日志：`/mnt/us/ssh_kit/status.txt`、`dropbear.log`；
排错见 [`ssh_kit/README.md`](ssh_kit/README.md)。

### 第 1 阶段：拿到 5.16 界面文件（一次）

用虚拟机（不需要 5.16 真机）：

```sh
git clone https://github.com/katadelos/eink-emulator
cd eink-emulator
./eink create kpp516 --model kindle-paperwhite-3 --profile production \
    --firmware 5.16.2.1.1      # 自动下载固件、构建 QEMU
./eink run kpp516              # 启动虚拟机，SSH 在 2222 端口
```

另开一个终端，把提取脚本放进虚拟机执行：

```sh
ssh -i build/ssh/id_ed25519 -p 2222 root@127.0.0.1
# 虚拟机内：
sh kpp_extract.sh              # 生成 /mnt/us/kpp/app16 与 appmgr516
exit
# 回到宿主机，把两个目录拷出来：
scp -r -i build/ssh/id_ed25519 -P 2222 \
    root@127.0.0.1:/mnt/us/kpp/app16      ./app16
scp -r -i build/ssh/id_ed25519 -P 2222 \
    root@127.0.0.1:/mnt/us/kpp/appmgr516  ./appmgr516
```

到这里你就有了 `app16/`（完整的 5.16 `/app` 目录树）和
`appmgr516/`（5.16 的 `appmgrd` + `libappmgr` 窗口管理器）。

> 有 5.16 真机？把 `device/kpp_extract.sh` 拷过去执行
> `sh kpp_extract.sh`，再用 USB 把这两个目录拷出来，效果一样。

### 第 2 阶段：部署到 Kindle 7（一次）

（第 0 阶段的 SSH 必须已经通。）

```sh
# 1. 5.16 运行时
scp -r app16 appmgr516      root@<kindle-ip>:/mnt/us/kpp/

# 2. 编译 ARM 小工具（zig 目标：arm、glibc 2.20）
cd tools && make            # 产出 lipcfake.so、xhotspots、xmap 等

# 3. 脚本 + 工具
scp device/*.sh tools/*.so tools/x* tools/sendevt \
     root@<kindle-ip>:/mnt/us/kpp/
#    （编译好的二进制和脚本放同一个 /mnt/us/kpp/ 目录）

# 4. 书库里要点的那张卡片
scp device/Start_KPPNova.sh  root@<kindle-ip>:/mnt/us/documents/
```

少了什么文件，`Start_KPPNova.sh status` 会直接告诉你。

### 第 3 阶段：一键启动

在书库里点 **Start KPP Nova**，或 SSH 执行：

```sh
sh /mnt/us/kpp/Start_KPPNova.sh
```

等约 40 秒，主页就切成 5.16 界面了。子命令：

| 命令 | 作用 |
|---|---|
| （直接点 / 无参数） | 启动全部服务 |
| `extract` | 从**本设备**生成界面文件（仅当本机跑的是 5.16 固件） |
| `stop` | 停止 V2 / Juno / 监视器并卸载挂载 |
| `status` | 查看运行状态 |

**重启后所有挂载自动消失**——这就是安全网。再点一次卡片，一切照旧。

## 让 AI Agent 替你完成第 1、2 阶段

如果你有 AI 编程助手（Claude Code、OpenCode、Codex……），把下面这段话
直接发给它，它会装好工具链、起虚拟机、提取文件并部署到 Kindle：

```text
帮我把 KPP Nova 部署到我的 Kindle 7 上。

仓库：https://github.com/Daniel-0429/kpp-nova
设备：Kindle 7（第 7 代，wario），固件 5.12.2.2，已越狱。
      SSH 由本仓库的 ssh_kit 提供（见步骤 0），不依赖 KUAL。

硬性要求：
- 绝不写入任何系统分区。所有文件放 /mnt/us/kpp/，只用 bind mount。
- 绝不分发 Amazon 固件文件：只在本地提取，不得进任何仓库或 commit。
- 任何一步失败就停下来问我，不要自作主张乱试。

步骤：
0. 先给我 SSH：Kindle 7 没有 KUAL/MRPI/USBNetwork，所以把仓库里的
   `ssh_kit/` 用 USB 拷到设备上，在电脑上生成 ed25519 密钥、把公钥写进
   `ssh_kit/authorized_keys`、把两个 scriptlet 放进 `documents/`，
   让我点一下书库里的 "K7 SSH On"，然后用
   `ssh -i <key> root@<ip>` 连上。
1. clone 本仓库，安装宿主依赖：git、python3.10+、make、C 编译器、
   zig、e2fsprogs、openssh-client、zstd、KindleTool。
2. 用 https://github.com/katadelos/eink-emulator 建 5.16 虚拟机：
     git clone https://github.com/katadelos/eink-emulator && cd eink-emulator
     ./eink create kpp516 --model kindle-paperwhite-3 --profile production \
         --firmware 5.16.2.1.1
     ./eink run kpp516
   SSH：ssh -i build/ssh/id_ed25519 -p 2222 root@127.0.0.1
3. 把 device/kpp_extract.sh 拷进虚拟机执行，再 scp 出
   /mnt/us/kpp/app16 和 /mnt/us/kpp/appmgr516。
4. 编译 ARM 工具：cd tools && make
5. 把 device/*.sh、编译出的工具、app16/、appmgr516/ 全部 scp 到
   <KINDLE>:/mnt/us/kpp/，再把 device/Start_KPPNova.sh scp 到
   <KINDLE>:/mnt/us/documents/。
6. 在 Kindle 上执行 sh /mnt/us/kpp/Start_KPPNova.sh，等 40 秒后验证：
   `status` 输出正常，且 `lipc-get-prop com.lab126.appmgrd activeApp`
   返回 com.lab126.KPPMainApp，或截图确认主页已是 5.16 界面。
7. 汇报：哪些成功、哪些失败、以及精确的恢复命令
   （sh /mnt/us/kpp/Start_KPPNova.sh stop，或直接重启设备）。
```

## 原理

- `lipcfake.so`（LD_PRELOAD）伪造 `appmgrd/activeContext`，并按前台应用
  提供 `com.lab126.chromebar/lastChromeConfig`——这就是 5.16 阅读器使用的
  顶栏注入协议。
- `V2_UIWatch.sh` 监视前台应用：一进书就重启 V2 以恢复注入顶栏，并升起
  InputOnly 透明热区窗口（`xhotspots`），把顶栏点击按固定坐标转发给
  Java 阅读器自己的工具栏。
- **Juno 监视器**：每 60 秒检查一次状态栏（仅主页前台时），卡死就自动
  重启 Juno+V2。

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

完整历史、协议抓包和每一次踩坑，见仓库里的 `STATE.md` 和 `reports/`。

## 已知限制

- 翻页时顶栏随全屏刷新隐藏（点顶部唤回，5.16 真机同行为）。
- 设置页内部排版仍是 5.12（顶栏已是 5.16 样式）——OSGi 边界，实测不可逾越。
- 原生阅读器暂无翻页动画；想看动画可加装 KOReader（与本方案共存）。
- 主页底部可能有越狱工具自身的卡片残影，与本项目无关。

## 法律说明

本仓库**不包含任何 Amazon 固件内容**。5.16 界面文件由用户在自己的设备
（或自己的虚拟机）上运行 `kpp_extract.sh` 提取、自用，请勿再分发提取
产物。详见 `reports/OPEN_SOURCE_NOTES.md`。

## 许可证

MIT，见 [`LICENSE`](LICENSE)。脚本和工具可自由使用、修改、分发。
Amazon 固件文件**不属于**本项目，版权归 Amazon；请从自己的设备提取。

## 致谢

- Dropbear SSH —— `ssh_kit/` 里那个静态服务端（版权说明见
  [`ssh_kit/DROPBEAR_NOTICE.md`](ssh_kit/DROPBEAR_NOTICE.md)）
- [eink-emulator](https://github.com/katadelos/eink-emulator) —— 基于
  QEMU 的 Kindle 固件虚拟机，让"拿到 5.16 文件"这一步毫无门槛
- KOReader 社区（eink 刷新接口研究）
- kindlemodding wiki（越狱与开发文档）
- [KindleTool](https://github.com/NiLuJe/KindleTool)（固件解包）
