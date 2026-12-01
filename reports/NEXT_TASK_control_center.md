# 下一步任务卡（2026-11-23 交接）

目标：**V2 原厂控制中心**（顶栏下拉面板：飞行模式 / 同步 / 全部设置 / 亮度）。

## 已就绪
- V2 chrome 可稳定渲染（见 STATE.md §2.15 / §2.16）
- `patches/KPPMainApp.js.hbc.getcards-patched`：GetCards 崩溃已绕过
- 原始 `/app/bin/KPPMainApp` 可用（勿用 KPPMainAppV1_r* 补丁版）
- 设备 V1 正常，可随时切 V2 实验（改 CHROME_CONFIG + 换 hbc）

## 待解决（按顺序）
### 1. 触发入口（最重要）
5.12 的 Java 状态栏没有官方下拉箭头，点状态栏无反应。
候选方案：
- a) 在 hbc 里找 QuickSettings 面板的打开函数（搜索字符串
  `quicksettings.window`、`pillStateChanged`、`QuickSettingsSliderView`），
  找对应的 native event / navigation view 名
- b) 用 `lipc-set-prop com.lab126.KPPMainApp go "test:app://com.lab126.KPPMainApp/?view=<猜测名>"`
  逐个试探（KPP_HOME / KPP_LIBRARY_SEARCH 已知有效，试 KPP_QUICK_SETTINGS 等）
- c) 自制 overlay 按钮：用一个 X 窗口画个小箭头盖在顶栏上，点击时发对应事件
- d) `com.lab126.kppchromebar configurePillState` 的合法值只有 openedByTap /
  openedBySwipe（reader 的 quick action pill），不是控制中心

### 2. 面板数据
弹出来若报 `Cannot read property 'X' of null`，按报错名补 stub：
- 预期需要 `QuickSettingsDataProvider`（wifi/bt/battery，K7 无前光 → 亮度项应隐藏）
- 参考 `reports/v2_compat_report.md` 的模块清单

### 3. 内容区（可选，优先级低）
Home 卡片流需要 `HomeLoad` 设备事件 + 卡片模板 schema（工作量大）。
Library 视图需要 `Eink` 模块。

## 关键提醒
- 每次 V2 实验前：确认 `/mnt/us/DISABLE_CORE_DUMP` 存在
- 实验后立刻恢复 V1（CHROME_CONFIG=1 + 原版 hbc + ReactUI_On）
- 不要再用 DT_NEEDED 补丁二进制（会 abort）
- lipcfake 版本不要混用（V1 版 vs V2 版）
