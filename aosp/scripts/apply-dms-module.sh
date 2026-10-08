#!/bin/bash
# Áp module dmsd vào cây AOSP.
#
# Cây AOSP nằm ngoài git của repo này và `repo sync` xoá sạch mọi thứ lạ, nên
# bản trong $AOSP luôn là BẢN SAO — repo này là nguồn sự thật duy nhất. Script
# idempotent: chạy lại bao nhiêu lần cũng ra cùng một trạng thái.
#
# Script CHỈ chép và sửa makefile. Nó KHÔNG build: `m dmsd` chạy lại
# soong_build, một tiến trình Go đơn luồng cấp 27–32 GB, và máy phát triển
# hiện tại có 14 GB.
set -euo pipefail

AOSP=${AOSP:-/home/huynn/aosp/source}
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
SRC="$REPO/aosp/device/brcm/rpi4/dms"
FRAG="$REPO/aosp/device/dms_product_packages.fragment"
DEST="$AOSP/device/brcm/rpi4/dms"
MK="$AOSP/device/brcm/rpi4/aosp_rpi4_car.mk"
MARK='# DMS: driver monitoring daemon'

[ -d "$AOSP" ] || { echo "không thấy cây AOSP: $AOSP" >&2; exit 1; }
[ -f "$MK" ]   || { echo "không thấy $MK" >&2; exit 1; }
[ -f "$FRAG" ] || { echo "không thấy $FRAG" >&2; exit 1; }

# Soong chỉ nhìn thấy tệp NẰM TRONG thư mục module, nên `srcs: ["src/**/*.cpp"]`
# đòi một bản sao thật của native/{src,include} — symlink ra ngoài cây sẽ không
# được glob.
#
# Mỗi tệp model khai trong Android.bp phải tồn tại, nếu không `m dmsd` vỡ. Kiểm
# TRƯỚC khi chép, để lỗi nói đúng nguyên nhân thay vì hiện ra sau đó ở Soong.
# .tflite bị .gitignore chặn (nhị phân, sinh lại được), nên máy mới clone sẽ
# thiếu — đó là tình huống bình thường, không phải hỏng.
NEED_MODELS=(metrics.json eye_state_int8.tflite yawn_int8.tflite blazeface.tflite face_mesh.tflite)
missing=()
for m in "${NEED_MODELS[@]}"; do
  [ -f "$REPO/native/models/$m" ] || missing+=("$m")
done
if [ ${#missing[@]} -gt 0 ]; then
  echo "thiếu model: ${missing[*]}" >&2
  echo "lấy lại bằng: unzip ml/notebooks/dms_artifacts.zip -d native/models/" >&2
  echo "(hoặc chạy lại ml/notebooks/kaggle_p100_train.ipynb trên Kaggle)" >&2
  exit 1
fi

mkdir -p "$DEST"
cp "$SRC/Android.bp" "$SRC/dmsd.rc" "$DEST/"

# rm -rf trước khi chép: `cp -r` chỉ GHI ĐÈ, không xoá. Một tệp bị đổi tên
# trong repo sẽ còn lại bản cũ trong $DEST và tiếp tục được glob vào build —
# lỗi loại đó cực khó truy vì mã nguồn trên đĩa build không khớp repo nữa.
rm -rf "$DEST/sepolicy" "$DEST/src" "$DEST/include" "$DEST/models" \
       "$DEST/app" "$DEST/vhal"
cp -r "$SRC/sepolicy" "$DEST/sepolicy"
# DMS-08: app chẩn đoán + file override khai lại DDAW là READ_WRITE.
cp -r "$SRC/app" "$DEST/app"
cp -r "$SRC/vhal" "$DEST/vhal"
cp -r "$REPO/native/src" "$DEST/src"
cp -r "$REPO/native/include" "$DEST/include"
mkdir -p "$DEST/models"
for m in "${NEED_MODELS[@]}"; do
  cp "$REPO/native/models/$m" "$DEST/models/$m"
done

# Nối khối product, có rào BEGIN/END. Rào là bắt buộc chứ không phải trang trí:
# nếu chỉ tìm marker rồi "xoá tới hết tệp", một dòng do người khác thêm vào sau
# khối sẽ biến mất im lặng mỗi lần chạy lại script.
BEGIN='# >>> DMS BEGIN (aosp/scripts/apply-dms-module.sh) <<<'
END='# >>> DMS END <<<'

if grep -qF "$BEGIN" "$MK"; then
  if ! grep -qF "$END" "$MK"; then
    echo "$MK có rào BEGIN nhưng thiếu rào END — sửa tay rồi chạy lại" >&2
    exit 1
  fi
  # Xoá đúng đoạn giữa hai rào, không đụng gì khác.
  sed -i "\|^$BEGIN\$|,\|^$END\$|d" "$MK"
  echo "đang cập nhật khối DMS trong $(basename "$MK")"
else
  echo "đang thêm khối DMS vào $(basename "$MK")"
fi

{
  printf '\n%s\n' "$BEGIN"
  # Bỏ phần chú thích mở đầu của fragment (nó nói về chính fragment), nhưng
  # GIỮ chú thích bên trong khối: lý do chọn SYSTEM_EXT_PRIVATE_SEPOLICY_DIRS
  # phải đọc được ngay tại nơi nó có hiệu lực.
  sed -n "/^$MARK\$/,\$p" "$FRAG"
  printf '%s\n' "$END"
} >> "$MK"

echo "xong. Kiểm bằng:"
echo "  tail -25 $MK"
echo "  ls $DEST"
echo "KHÔNG build ở đây: 'm dmsd' cần 27–32 GB RAM cho soong_build."
