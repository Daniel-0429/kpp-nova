# 5.16 KPPReader 在 5.12 (Kindle 7) 上首次运行 — 里程碑记录

日期: 2026-11-27
设备: Kindle Paperwhite 3 / K7, fw 5.12.2.2 (越狱)

## 进展

5.16 固件的阅读器宿主 `KPPReaderApp` 在 5.12 上**成功启动并渲染**（2026-11-27 21:28）：

- 进程启动，`KPPReaderModule id:0` 注册
- React Native 桥接建立（`Instantiating ReactNative ... non-GM`）
- JS 引擎加载脚本、执行成功
- 创建窗口 `L:A_N:application_AKB:true_S:-1_ID:test-window_WS:true` (600x800)
- 画面**真实绘出** "Hello World!!"（reports/reader_first.png）

## 关键发现

1. **KPPReaderApp 的 argv[1] 就是 JS 脚本路径**，且必须是**纯路径**，
   不能带 `file://` 前缀（带前缀会报 `Could not open file`）。
   ```
   ./KPPReaderApp /app/bin/KPPReaderStandalone/KPPReader.js
   ```
2. `KPPReader.js` **不是 Hermes 字节码，是明文 Metro JS bundle**（可直接编辑）。
3. 原版 JS 直接跑会崩：`TypeError: Cannot read property 'onReaderJSReady' of null`
   原因：`NativeModules.KPPReaderReactNativeModule` 在 5.12 上不存在。
4. 打了两个补丁后可运行：
   - 补丁1：`onReaderJSReady()` 调用加 null 保护
   - 补丁2：`state={launchReader:!1,showUI:!1}` → `{launchReader:!0,showUI:!0}`
     （原本要等原生事件 `readerConfigurationChanged` 才渲染窗口）
5. **`KPPReader.js` 本身只是样例 Hello World**，真正的阅读器实现应该由
   `KPPReaderReactNativeModule` 原生模块提供（或另一份 JS bundle）。

## 待解决

`KPPReaderReactNativeModule` 这个原生模块在当前设备上不存在：
- 不在 `libKPPModule.so` / `libReactNative.so` / `libKSDKModule.so`
- 不在 5.16 `/usr/lib` dump 里
- 5.16 `app16/app/lib` 里也没有独立 .so 导出它

下一步：在 5.16 rootfs 里彻底搜索该符号的提供者（可能在 KPPMainApp 的
`libKPPReader*.so`，或由 `KPPMainAppV2` 内部以静态方式提供）。

## 复现命令

```sh
cd /app/bin/KPPReaderStandalone
LD_LIBRARY_PATH=/app/lib:/usr/lib OPENSSL_armcap=1 DISPLAY=:0 \
  ./KPPReaderApp /mnt/us/kpp/KPPReaderTest.js
```
