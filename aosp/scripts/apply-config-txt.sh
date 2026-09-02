#!/bin/bash
# Áp phần config.txt của DMS vào cây AOSP.
#
# config.txt nằm ngoài git của repo này, nên một lần `repo sync` là sửa đổi biến
# mất im lặng — bus CAN chết mà không ai biết vì sao. Script này idempotent: chạy
# lại bao nhiêu lần cũng được, và tự sửa giá trị oscillator cũ nếu còn sót.
set -euo pipefail

CFG=${1:-/home/huynn/aosp/source/device/brcm/rpi4/boot/config.txt}
FRAG="$(dirname "$0")/../device/dms_config_txt.fragment"

[ -f "$CFG" ]  || { echo "không thấy $CFG" >&2; exit 1; }
[ -f "$FRAG" ] || { echo "không thấy $FRAG" >&2; exit 1; }

# Fragment là nguồn sự thật duy nhất cho giá trị overlay. Viết lại con số ở đây
# nữa thì hai chỗ sẽ trôi khỏi nhau, và cái trôi mất chính là thứ ADR-0004 nói
# là hỏng im lặng.
WANT=$(grep '^dtoverlay=mcp2515-can0' "$FRAG")
[ -n "$WANT" ] || { echo "fragment không có dòng dtoverlay=mcp2515-can0" >&2; exit 1; }

# SPI phải bật, kể cả khi cây gốc ship dòng này ở dạng comment.
sed -i 's/^#[[:space:]]*dtparam=spi=on[[:space:]]*$/dtparam=spi=on/' "$CFG"
grep -q '^dtparam=spi=on$' "$CFG" || printf '\n# SPI\ndtparam=spi=on\n' >> "$CFG"

if grep -qF "$WANT" "$CFG"; then
  echo "config.txt đã đúng, không đụng gì."
else
  # Xoá mọi dòng overlay mcp2515 cũ (kể cả bản 16 MHz sai) rồi chèn lại từ fragment.
  sed -i '/^dtoverlay=mcp2515-can0/d' "$CFG"
  sed -i '/^# DMS: MCP2515 CAN controller/d' "$CFG"
  {
    printf '\n# DMS: MCP2515 CAN controller — xem ADR-0004\n'
    printf '%s\n' "$WANT"
  } >> "$CFG"
  echo "đã áp overlay MCP2515 8 MHz vào $CFG"
fi

grep -n 'dtparam=spi=on\|mcp2515' "$CFG"
