# L4: Porting 5.13.7 status bar to Kindle 7 (5.12.2.2)

## 1. Implementation location
Separate **standalone GTK daemon**, not part of KPP:
- `rootfs_full/etc/upstart/statusbar.conf` → execs `/app/bin/JunoStatusBarDriver` (present in `rootfs_app/app/bin/`), only when `isKPPChromeEnabled=true` in `/var/local/CHROME_CONFIG`.
- Logic lives in `app/lib/libJunoStatusBarShared.so` (classes `JunoStatusBar::UI`, `SvgIcon`); driver binary is a thin wrapper (links libJunoStatusBarShared, GTK2, libwinMgrUtils, liblipc; drops privileges to `javausers`).
- No React/KPP involvement; KPPMainApp has no statusbar strings beyond chromebar pill hooks.

## 2. Data sources
All **lipc**, no kernel/Java reads:
- Battery: `com.lab126.powerd` (level/charging/USB, `batteryStateInfoChanged` events)
- WiFi: `com.lab126.wifid` (signal strength, wireless type) + `com.lab126.wan`
- Time: glib clock timer + `com.lab126.locale` timezone callbacks
- Control pill: `com.lab126.kppchromebar` `configurePillState` (same prop we already drive)
- It also **exposes** its own lipc props on `com.lab126.gtkstatusbar` (register int/string/hasharray).
All source services (powerd, wifid, locale) exist on 5.12 — standard lab126 daemons.

## 3. Top-strip ownership
Separate window + separate process. GTK window titled `JunoStatusBarWindow`, sized via `gtk_window_resize` + `initScreenDimension`, drawn with cairo/rsvg SVGs from `/app/KPPMainApp/res/core/systemStatus/*.svg`. It is NOT drawn inside kppTopChrome; but it uses the same winmgr utils (`win_mgr_utils_set_after_hide_damage_timeout`) our chrome windows already use — so the window protocol is proven working on 5.12.

## 4. Java statusbar conflict
On 5.13.7 the upstart job **replaces** the Java chrome (starts only under KPP chrome flag). On 5.12, Java statusbar (gtkstatusbar daemon, titleBar 600x32) will still run → two things at top. Mitigation from userspace, no system writes:
- Kill/stop the Java daemon via lipc/upstart client (`lipc-set-prop com.lab126.systembar ...` / `stop statusbar` via framework lipc) — respawn risk; or
- X-unmap the titleBar window (we run X clients already), or
- Simply overlay: JunoStatusBarWindow is a top-level winmgr window created after boot → draws on top (must verify z-order/damage vs cvm).

## 5. VERDICT: **B (moderate)** — close to A/C boundary
Decisive evidence:
- No porting required: the real 5.13.7 daemon is self-contained and links only libs we can ship from `/mnt/us/kpp` (bind-mounted `/app` already works for chrome). upstart is irrelevant — we exec `JunoStatusBarDriver` ourselves with `LD_LIBRARY_PATH`.
- Data path is pure lipc on services present on 5.12 → no shim needed.
- Remaining work: (a) bundle/verify deps `librsvg`, `libicuuc.so.58`, `libicui18n/libicudata`, `libKindleNDK*` (check 5.12 versions), (b) satisfy `/app/KPPMainApp/res/core/systemStatus/*.svg` paths, (c) handle `setuid`→`javausers` fallback, (d) hide/overlay the Java titleBar, (e) verify winmgr z-order & eink damage.
- Not A: it's a separate daemon + deps, not a KPP config flag. Not C/D: no kernel/window-protocol novelty, no system-partition writes needed.
