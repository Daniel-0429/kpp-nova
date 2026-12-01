# ① 分解：V2 实验平台修复（S1.1-r2）

四个子任务，可并行。每个独立交付、独立验证，互不阻塞。

## T1: 延迟初始化重构（本地，subagent 可做）
**输入**: tools/rnshim1.c
**改动**:
- 删掉 hook 内的一次性初始化块（dlopen libReactNative + /proc/self/maps + dlsym vtable）
- 改为: 每次 hook 调用尝试 `dlopen(RTLD_NOLOAD)`；失败→记日志、返回真实现原向量、
  置 retry 计数（上限 20 次后放弃注入，纯透传）
- 删除 /proc/self/maps 地址算术（0x76430 那段已无用，连着 agg_ctor 一起清掉）
- 成功后构造 stub 模块（沿用现有 vtable-craft 代码）并 append
**验收**: 编译过（zig cc 命令见文件头）+ 无 /proc/self/maps 引用 + 构造失败不崩溃
**交付**: tools/rnshim2.c

## T2: createInstance 备选 hook（本地，subagent 可做）
**输入**: tools/rnshim1.c + reports/v2_compat_report.md §1
**改动**: 新 shim，interpose `_ZN11reactNative11ReactNative14createInstanceEOSt6vectorISt10shared_ptrINS_12nativeModule21NativeModuleInterfaceEESaIS5_EEOS1_IS2_INS3_9uiManager22UIViewManagerInterfaceEESaISB_EERKSs`
（libReactNative.so 导出符号，已 VERIFIED）。
策略: RTLD_NEXT 调真实现前，往传入 vector append stub（或调真实现后无法改——
createInstance 消费向量，所以必须前置 append）。
注意: 参数里有第二个 vector（UIViewManager），别动错。
**验收**: 编译过；日志在 ReactNative::createInstance 入口触发
**交付**: tools/rnshim_ci.c

## T3: 生成封面原型（本地，subagent 可做）
**输入**: /var/local/cc.db 的 Entries 表结构（j_titles/j_credits JSON，
  已在设备验证可查询）
**改动**: 纯 Python 原型——读样例数据，生成 {title, author, color} 列表
  （色相 = hash(title) % 360，饱和度/亮度固定和谐值），输出 JSON 样例
  + 一张 PNG 预览（PIL 或纯 SVG）给用户看效果
**验收**: 生成 10 本书样例 + 预览图
**交付**: tools/gen_covers.py + reports/covers_preview.png

## T4: 设备验证流程（需设备，主 agent 做，依赖 T1）
部署 rnshim2 → V2 跑一轮 → 收集 rnshim.log + Hermes 错误 → 判定走 T1 路线
还是切 T2 → 恢复 V1。

## 依赖关系
T1/T2/T3 完全并行；T4 等 T1。
建议: T1、T3 各派一个 subagent；T2 可选（T1 失败才需要）；T4 主 agent 自己来。
