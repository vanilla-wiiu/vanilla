#!/bin/bash

set -e

# Main build
make -C /buildroot O=/build

LINUX_BUILD_DIR="$(make -s -C /buildroot O=/build printvars VARS=LINUX_DIR |
    sed -n 's/^LINUX_DIR=//p')"

# Copy initramfs
mkdir -p /install/bootloader/ini
mkdir -p /install/switchroot/vanilla/data
mv /build/images/rootfs.cpio.uboot /install/switchroot/vanilla/initramfs

# Copy icons
cp /vanilla/gui/res/switch/bootlogo_vanilla.bmp /install/switchroot/vanilla/
cp /vanilla/gui/res/switch/icon_vanilla_hue.bmp /install/switchroot/vanilla/

# Copy bootloader ini
cp /vanilla/gui/res/switch/vanilla.ini /install/bootloader/ini/

# Create U-Boot image of kernel
# Image.gz and zImage are both gzip compressed kernel data and are identical. Use Image.gz because buildroot doesn't support zImage on aarch64 for some reason.
/build/host/bin/mkimage -A arm64 -O linux -T kernel -C gzip -a 0x80200000 -e 0x80200000 -d /build/images/Image.gz /install/switchroot/vanilla/uImage

# Create combined device tree

wget https://android.googlesource.com/platform/system/libufdt/+archive/refs/heads/master/utils.tar.gz
tar xvf utils.tar.gz --exclude tests --exclude README.md
cp src/mkdtboimg.py /build/host/bin/mkdtimg
chmod +x /build/host/bin/mkdtimg
rm -rf utils.tar.gz src

/build/host/bin/mkdtimg create /install/switchroot/vanilla/nx-plat.dtimg --page_size=1000 \
        "$LINUX_BUILD_DIR/arch/arm64/boot/dts/tegra210-odin.dtb" --id=0x4F44494E \
		"$LINUX_BUILD_DIR/arch/arm64/boot/dts/tegra210b01-odin.dtb" --id=0x4F44494E --rev=0xb01 \
		"$LINUX_BUILD_DIR/arch/arm64/boot/dts/tegra210b01-vali.dtb" --id=0x56414C49 \
		"$LINUX_BUILD_DIR/arch/arm64/boot/dts/tegra210b01-fric.dtb" --id=0x46524947

# Copy default config
cp /vanilla/gui/res/switch/config.xml /install/switchroot/vanilla/data/config.xml.default

# Copy support files
cp /vanilla/gui/res/switch/bl31.bin /install/switchroot/vanilla/
cp /vanilla/gui/res/switch/bl33.bin /install/switchroot/vanilla/
/build/host/bin/mkimage -A arm64 -T script -d /vanilla/gui/res/switch/boot.txt /install/switchroot/vanilla/boot.scr
