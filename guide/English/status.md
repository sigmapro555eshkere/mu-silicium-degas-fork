# Xiaomi 14T Linux port status

[Home](../../README.md) · **English** · [Русский](../Russian/status.md)

Device: **Xiaomi 14T (`degas`, MediaTek MT6897)**. Updated **10 December 2026** from the port test log.

The results describe development images tested on the phone. For this checkout of the firmware, the RELEASE build and boot image packaging were verified on the host. A hardware boot of that exact package is pending.

| Component | Result |
| --- | --- |
| UEFI and Fedora | The **LINUX** entry boots Fedora 45 to `multi-user.target` and to a Plasma Mobile session. |
| Internal UFS and packages | Fedora mounts its Btrfs root filesystem read-write from internal UFS. DNF installed `tree` from a local repository. |
| Display and touch | The built-in display and FT3683 touchscreen work in Plasma Mobile. The display was tested at 120 Hz. |
| GPU | Mali-G615 hardware OpenGL works in KWin through Panthor and Mesa. |
| Physical buttons | Power and both volume buttons were tested in Fedora. |
| USB device mode | USB networking and SSH work. |
| Wi-Fi | Association, DHCP and HTTPS were tested. WLAN came up after a control reboot. |
| LTE mobile data | NetworkManager and ModemManager established an LTE connection and transferred HTTPS traffic. Radio initialization depended on the boot path in earlier tests. |
| Bluetooth | The controller came up after reboot. BLE scanning and classic Bluetooth pairing worked. Bluetooth audio remains unverified. |
| GNSS | Fedora received valid NMEA sentences via the HyperOS GNSS userspace. Satellite reception and a position fix remain unverified. |
| Audio | Both built-in speakers and microphone recording via PipeWire were confirmed after reboot. |
| Battery | The BQ28Z610 reports capacity and voltage. UPower and Plasma show the charge level. |
| Vibration | The AW86927 motor was tested in Fedora. |
| Waydroid | Android 13 reached boot completion with software rendering. The container obtained an IP address and reached its gateway. |

The port log does not confirm calls or SMS, cameras, NFC, fingerprint reading, USB host mode, charging control or system suspend and resume.
