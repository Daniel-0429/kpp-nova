# K7 SSH Kit（静态 dropbear，无 KUAL / 无 MRPI / 不动 rootfs）

> English TL;DR: a self-contained SSH server for a jailbroken Kindle 7.
> Copy `ssh_kit/` to the Kindle's USB drive, put the two `.sh` files in
> `documents/`, write your public key into `authorized_keys`, tap
> **K7 SSH On** in the library, then
> `ssh -i <your-key> root@<kindle-ip>`.  Nothing is written outside
> `/mnt/us`; see [Install](#安装3-分钟).

Kindle 7（5.12.2.2，WinterBreak2 + KPM）的最小 SSH 方案。这个机型没有
KUAL / MRPI / USBNetwork / hotfix，**装第三方包很不方便**，所以这里自带
一个静态 dropbear：

- **不依赖** KUAL、MRPI、USBNetwork、hotfix
- **不写 rootfs**，全部文件放 `/mnt/us`
- dropbear 是**静态链接 ARM EABI5** 二进制，不依赖 K7 的 glibc 版本
- 只允许**公钥登录**，端口 22，跑在 Wi-Fi 上
- 用书库里的 scriptlet 卡片启动 / 停止

## 文件

| 文件 | 作用 |
|---|---|
| `dropbear` | SSH 服务端（静态，571 KB，Dropbear 2026.94） |
| `dropbearkey` | 生成主机密钥（静态，410 KB） |
| `authorized_keys.example` | 公钥模板 —— 复制成 `authorized_keys` 并粘上**你自己的**公钥 |
| `K7_SSH_On.sh` | 启动脚本（scriptlet，出现在书库里） |
| `K7_SSH_Off.sh` | 停止脚本（scriptlet） |
| `DROPBEAR_NOTICE.md` | dropbear 的版权与来源说明 |

**私钥永远不要拷进 Kindle。** 服务端自己生成的 `host_ed25519` 也别拷回电脑。

## 安装（3 分钟）

1. Kindle 连电脑（USB 大容量存储模式），把整个 `ssh_kit` 文件夹复制到
   Kindle 根目录（也就是 `/mnt/us/ssh_kit/`）：

   ```
   /mnt/us/ssh_kit/{dropbear,dropbearkey,authorized_keys,K7_SSH_On.sh,K7_SSH_Off.sh}
   ```

2. 生成**你自己**的密钥（电脑上）：

   ```sh
   ssh-keygen -t ed25519 -f ~/.ssh/kindle7
   ```

3. 在电脑上把公钥写进去，再同步回 Kindle：

   ```sh
   cp ssh_kit/authorized_keys.example ssh_kit/authorized_keys
   cat ~/.ssh/kindle7.pub >> ssh_kit/authorized_keys
   # 然后重新拷贝到 /mnt/us/ssh_kit/authorized_keys
   ```

4. 把 `K7_SSH_On.sh` 和 `K7_SSH_Off.sh` 再复制一份到 `documents/`
   （scriptlet 必须在 `documents/` 才会出现在书库）。

5. 弹出、拔线，确认 Kindle 连上 Wi-Fi，书库里点 **K7 SSH On**。

## 从电脑连接

```sh
ssh -i ~/.ssh/kindle7 -o IdentitiesOnly=yes root@<Kindle 的 IP>
```

IP 在 `/mnt/us/ssh_kit/status.txt` 的 `--- wlan0 ---` 段里；也可以在
Kindle 搜索栏输入 `;711` 查看。仓库里的 `device/SSH_On.sh` 卡片会在屏幕上
直接打出 IP。第一次连接会提示确认 host key，输入 `yes`。

## 停止

书库点 **K7 SSH Off**，或者连上以后执行 `kill $(pidof dropbear)`。

## 排错

`status.txt` 会依次记录：

- `MISS /mnt/us/ssh_kit/...` → 文件没拷全
- `dropbear self-test rc=126/127` → `/mnt/us` 不可执行，脚本会自动
  stage 到 `/tmp` 再跑
- `Illegal instruction` / `Exec format error` → 内核/ABI 不兼容（理论上
  不该发生，静态 ABI5）
- `netstat: no :22` → dropbear 没起来，看 `dropbear.log`
- 能连上但认证失败 → 检查 `/var/ssh/authorized_keys` 的权限（必须 600）
  和内容是不是你自己的公钥

日志：`/mnt/us/ssh_kit/status.txt`、`/mnt/us/ssh_kit/dropbear.log`

## 注意

- 深度休眠时 Wi-Fi 会断，SSH 掉线；按电源键唤醒后重连即可。
- 只监听 Wi-Fi、只认公钥；不要在不可信网络里长期开着。
- 验证 SSH 可用之后，再考虑开机自启（要写 `/etc/upstart`，属于下一阶段，
  按本项目的原则仍应只写 `/mnt/us` 之外的临时机制——重启即恢复）。
