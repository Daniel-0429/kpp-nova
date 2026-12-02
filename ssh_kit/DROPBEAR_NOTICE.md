# Dropbear SSH — 版权与来源 / Attribution

本目录下的 `dropbear` 与 `dropbearkey` 是 **Dropbear SSH** 的静态编译版本
（`SSH-2.0-dropbear_2026.94`），用于在越狱 Kindle 7 上提供 SSH 服务端。

- 作者：Matt Johnston <matt@ucc.asn.au>
- 主页：<https://matt.ucc.asn.au/dropbear/>
- 源码：<https://github.com/mkj/dropbear>
- 许可：MIT / GPLv2 双许可（Dropbear 允许分发二进制）
- 构建：静态链接，ARM EABI5（soft-float），不依赖设备上的 glibc

```sh
# 重新编译一份（在你的电脑上）：
git clone https://github.com/mkj/dropbear
cd dropbear && git checkout dropbear_2026.94
./configure --host=arm-linux-gnueabi
make PROGRAMS="dropbear dbclient dropbearkey"
```

这些二进制**不是 Amazon 固件内容**，与本仓库其余部分的许可证一致地
以 MIT 许可分发（dropbear 自身代码版权归 Matt Johnston）。
