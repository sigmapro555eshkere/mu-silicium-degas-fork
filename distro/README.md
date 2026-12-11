# Fedora 45 Plasma Mobile on degas

These files apply to an existing Fedora 45 ARM64 development installation
with the degas kernel, Plasma Mobile and the project's CCCI radio units.

## Graphics

Put the signed Fedora `26.3.1-1.fc46.aarch64` RPMs for
`mesa-filesystem`, `mesa-dri-drivers`, `mesa-libgbm`, `mesa-libEGL`,
`mesa-libGL` and `mesa-vulkan-drivers` in one directory. The system needs
the matching trusted Fedora signing key and the Vulkan loader.

```sh
sudo tools/install-plasma-gpu-runtime.sh /path/to/signed-mesa-rpms
systemctl --user daemon-reload
```

Sign in again. KWin and OpenGL clients use Zink on Mesa PanVK by default.
Native Vulkan clients use PanVK directly. The Mali-G615 PanVK support in this
build is experimental. The tested session exposed OpenGL 2.1 and OpenGL ES 2.0
through Zink.

```sh
qdbus-qt6 org.kde.KWin /KWin org.kde.KWin.supportInformation | grep 'OpenGL renderer string'
```

The expected renderer is `zink Vulkan 1.4(Mali-G615 MC6 (MESA_PANVK))`.
To return to Panfrost, rename
`/opt/degas-mesa-26.3.1/share/vulkan/icd.d/panvk-degas.json` and sign in again.

## Radio startup

Install the radio drop-ins on an existing setup where
`/sys/kernel/ccci/md_en` is provided by the built-in CCCI utility.

```sh
cd distro/plasma-mobile-files/etc/systemd/system
for file in */20-md1-available.conf; do
    sudo install -D -m 0644 "$file" "/etc/systemd/system/$file"
done
sudo systemctl daemon-reload
```

The modem preparation service checks MD1 before touching the guard file or
loading modules. When LK supplies no MD1 image, modem and WLAN initialization
are skipped for that boot. A warm reboot can restore the LK handoff. The
existing guard still protects against reusing a partially initialized modem.
