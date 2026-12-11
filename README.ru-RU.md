<img align="right" src="assets/xiaomi-14t.png" width="270" alt="Xiaomi 14T">

# Fedora Linux на Xiaomi 14T

[English](README.md) · **Русский**

Экспериментальный порт загружает Fedora 45 с внутреннего накопителя UFS на Xiaomi 14T (`degas`, MediaTek MT6897). Пункт **LINUX** в модифицированной Mu Silicium UEFI передаёт управление EFI stub ядра Linux для ARM64.

На телефоне Fedora загружается до сеанса Plasma Mobile с работающим тачскрином и ускорением Vulkan на Mali-G615 через [Zink и PanVK](distro/README.md). Также проверены передача данных по Wi-Fi и LTE, сканирование и сопряжение Bluetooth, стереодинамики и встроенный микрофон.

- [Статус проекта и оборудования](guide/Russian/status.md)
- [Сборка UEFI для Linux (на английском)](LINUX.md)
- [Исходники ядра Linux](https://github.com/sigmapro555eshkere/linux-degas)

За основу взят [порт UEFI для Xiaomi 14T от soundrust5](https://github.com/soundrust5/Port-woa-uefi-Xiaomi-14T). Для прошивки из этого репозитория проверены сборка и упаковка на хосте. Статус оборудования основан на прогонах экспериментальных образов на телефоне.

<br clear="both">
