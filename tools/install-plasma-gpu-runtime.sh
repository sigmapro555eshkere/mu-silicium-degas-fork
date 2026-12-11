#!/bin/bash
set -euo pipefail

if (( $# != 1 || EUID != 0 )); then
    echo "Usage: sudo $0 DIRECTORY_OF_SIGNED_MESA_RPMS" >&2
    exit 2
fi

overlay=$(cd -- "$(dirname -- "$0")/../distro/plasma-mobile-files" && pwd)
version=26.3.1
runtime=/opt/degas-mesa-$version
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/payload"
for component in filesystem dri-drivers libgbm libEGL libGL vulkan-drivers; do
    package=mesa-$component-$version-1.fc46.aarch64.rpm
    if [[ ! -r "$1/$package" ]]; then
        printf 'Missing required Mesa package: %s\n' "$1/$package" >&2
        exit 1
    fi
    install -m 0600 "$1/$package" "$work/$package"
    rpmkeys --checksig --verbose "$work/$package" > "$work/signature"
    grep -Eq 'OpenPGP .*signature, .*: OK$' "$work/signature"
    if [[ "$component" == vulkan-drivers ]]; then
        rpm2cpio "$work/$package" | (
            cd "$work/payload"
            cpio --extract --make-directories --quiet --no-absolute-filenames ./usr/lib64/libvulkan_panfrost.so
        )
        test -s "$work/payload/usr/lib64/libvulkan_panfrost.so"
        continue
    fi
    rpm2cpio "$work/$package" | (cd "$work/payload"; cpio --extract --make-directories --quiet --no-absolute-filenames)
done

install -d -m 0755 "$runtime/lib64"
cp -a --remove-destination "$work/payload/usr/lib64/." "$runtime/lib64/"
install -d -m 0755 "$runtime/share/vulkan/icd.d"
cat > "$work/panvk-degas.json" <<EOF
{
    "file_format_version": "1.0.1",
    "ICD": {
        "api_version": "1.4.363",
        "library_arch": "64",
        "library_path": "$runtime/lib64/libvulkan_panfrost.so"
    }
}
EOF
install -m 0644 "$work/panvk-degas.json" "$runtime/share/vulkan/icd.d/panvk-degas.json"

install -D -m 0644 "$overlay/etc/xdg/plasma-workspace/env/degas-mesa.sh" \
    /etc/xdg/plasma-workspace/env/degas-mesa.sh
install -D -m 0755 "$overlay/usr/libexec/degas-kwin-gpu" /usr/libexec/degas-kwin-gpu
install -D -m 0644 "$overlay/etc/systemd/user/plasma-kwin_wayland.service.d/90-degas-gpu.conf" \
    /etc/systemd/user/plasma-kwin_wayland.service.d/90-degas-gpu.conf
install -D -m 0644 "$overlay/etc/systemd/user/plasma-kwin_wayland.service.d/91-degas-frame-pacing.conf" \
    /etc/systemd/user/plasma-kwin_wayland.service.d/91-degas-frame-pacing.conf
install -D -m 0644 "$overlay/etc/systemd/user/plasma-kwin_wayland.service.d/92-degas-full-repaint.conf" \
    /etc/systemd/user/plasma-kwin_wayland.service.d/92-degas-full-repaint.conf
install -D -m 0644 "$overlay/etc/udev/rules.d/90-degas-gpu-autosuspend.rules" \
    /etc/udev/rules.d/90-degas-gpu-autosuspend.rules
