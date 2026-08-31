#!/bin/bash
set -euo pipefail
K=/home/huynn/aosp/kernel
D=$K/common/arch/arm64/configs/android_rpi4_defconfig
grep -q '^CONFIG_CAN=y' "$D" || {
  sed -i '/^# CONFIG_CAN is not set$/d' "$D"
  cat "$(dirname "$0")/../kernel/dms_can.fragment" >> "$D"
}
cd "$K"
# Kleaf/Bazel. build/build.sh KHÔNG tồn tại trong cây này.
# --config=local: sandbox processwrapper không thấy ../vendor/brcm/rpi4 firmware
# (CONFIG_EXTRA_FIRMWARE_DIR) — bắt buộc chạy unsandboxed.
# --jobs=4: máy chỉ có 14GB RAM (~2GB free) — parallelism thận trọng.
tools/bazel build --config=local --jobs=4 //common:rpi4
