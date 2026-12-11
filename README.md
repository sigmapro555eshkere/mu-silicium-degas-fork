<img align="right" src="assets/xiaomi-14t.png" width="270" alt="Xiaomi 14T">

# Fedora Linux on Xiaomi 14T

**English** · [Русский](README.ru-RU.md)

This experimental port boots Fedora 45 from internal UFS storage on the Xiaomi 14T (`degas`, MediaTek MT6897). The modified Mu Silicium UEFI adds a **LINUX** menu entry that hands off to the EFI stub of the ARM64 Linux kernel.

On the phone, Fedora reaches a Plasma Mobile session with working touch input and Vulkan acceleration on the Mali-G615 through [Zink and PanVK](distro/README.md). Wi-Fi and LTE data, Bluetooth scanning and pairing, stereo speakers and the built-in microphone have also been tested.

- [Hardware and project status](guide/English/status.md)
- [Build the Linux UEFI firmware](LINUX.md)
- [Linux kernel sources](https://github.com/sigmapro555eshkere/linux-degas)

The firmware is based on [soundrust5's Xiaomi 14T UEFI port](https://github.com/soundrust5/Port-woa-uefi-Xiaomi-14T). The firmware assembled from this repository passed build and packaging checks on the host. The hardware results above and in the status page come from the development images tested on the phone.

<br clear="both">
