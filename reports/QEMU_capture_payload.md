# 在 QEMU(5.16) 里抓取 configureChrome 的真实 payload

目的：拿到 5.16 Java 阅读器发给 `com.lab126.chromebar` 的**原始 JSON**，
以确定 5.16 KPPMainAppV2 期望的字段结构（我们目前的结构被拒：
`Received a non-expected json value onConfigureChrome`）。

工具：`tools/lipcspy.so`（ARMv7，LD_PRELOAD 钩子，只记录
`com.lab126.chromebar/*` 与 `configureChrome` 的属性写入，输出到
`/mnt/us/lipcspy.log`）。

## 步骤（在 QEMU 客机内，root）

1. 把 `lipcspy.so` 拷进客机（宿主机执行，端口按 eink-emulator 的 SSH 映射）：
   ```sh
   ssh -i build/ssh/id_ed25519 -p 2222 root@127.0.0.1 \
     'cat > /mnt/us/lipcspy.so' < tools/lipcspy.so
   ```
2. 注册到全局 preload（QEMU 客机可临时把 rootfs 挂成可写）：
   ```sh
   ssh -i build/ssh/id_ed25519 -p 2222 root@127.0.0.1
   mount -o remount,rw /
   echo /mnt/us/lipcspy.so > /etc/ld.so.preload
   mount -o remount,ro /
   rm -f /mnt/us/lipcspy.log
   stop framework; sleep 5; start framework
   ```
3. 等 40 秒，进入主页，**打开一本书**（等阅读器显示正文）。
4. 抓日志：
   ```sh
   grep -a configureChrome /mnt/us/lipcspy.log
   ```
   预期能看到形如：
   ```
   SETS com.lab126.chromebar/configureChrome = {"appId":"...","source":"...", ...}
   ```
5. 把这一行（完整 JSON）发回来即可。

## 备选（更轻）

如果修改 `/etc/ld.so.preload` 不可行，可以只抓 Java 侧 debug 日志：
打开一本书后 `grep -a "Chrome Config payload" /var/log/messages`。
5.13.7 的 JSONUtils 在 debug 级别会打印
`READERACTION - Chrome Config payload to K++ Chrome = <json>`；
5.16 大概率也有同样的日志（需要先把 reader 的日志级别调到 debug）。
