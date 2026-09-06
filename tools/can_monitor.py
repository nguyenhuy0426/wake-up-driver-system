#!/usr/bin/env python3
"""Giải mã frame DMS trên vcan0/can0 để mắt người kiểm chứng được.

Không phụ thuộc python-can: chỉ dùng `socket` chuẩn với PF_CAN raw, nên chạy
được cả trên host lẫn trên chính thiết bị.

    python3 tools/can_monitor.py vcan0
    python3 tools/can_monitor.py can0 --id 0x18FFD010 --count 100
    python3 tools/can_monitor.py --selftest      # không cần interface

Layout 8 byte phải khớp `native/include/dms/can_codec.h`. Hai bản cài đặt CRC
ở hai ngôn ngữ là chỗ dễ trôi khỏi nhau nhất, nên `--selftest` đối chiếu với
vector sinh ra từ chính bản C++.
"""
from __future__ import annotations

import argparse
import socket
import struct
import sys
import time

CAN_FRAME_FMT = "=IB3x8s"          # can_id, can_dlc, pad, data
CAN_FRAME_SIZE = struct.calcsize(CAN_FRAME_FMT)
CAN_EFF_FLAG = 0x80000000
CAN_EFF_MASK = 0x1FFFFFFF
DEFAULT_CAN_ID = 0x18FFD010

STATE_NAMES = {
    0: "CALIBRATING", 1: "OK", 2: "ATTENTION",
    3: "WARNING", 4: "CRITICAL", 0xFF: "FAULT",
}
FLAG_NAMES = ((0x01, "yawn"), (0x02, "head_down"),
              (0x04, "gaze_off"), (0x08, "calibrated"))


def crc8(data: bytes, can_id: int) -> int:
    """CRC-8 SAE J1850 (poly 0x1D, init 0xFF, xorout 0xFF) phủ cả CAN ID.

    Phủ ID để một frame giả mạo ID khác không lọt qua — khớp `dms::Crc8`.
    """
    crc = 0xFF
    for b in can_id.to_bytes(4, "big") + data:
        crc ^= b
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1D) & 0xFF if crc & 0x80 else (crc << 1) & 0xFF
    return crc ^ 0xFF


def decode(payload: bytes, can_id: int) -> dict:
    """Giải mã 8 byte. `crc_ok=False` vẫn trả về các trường để soi frame hỏng."""
    if len(payload) != 8:
        raise ValueError(f"cần đúng 8 byte, nhận {len(payload)}")
    return {
        "state": payload[0],
        "state_name": STATE_NAMES.get(payload[0], f"?{payload[0]}"),
        "perclos_pct": payload[1],
        "fps": payload[2] / 4.0,          # ×4, không phải ×10 (M12)
        "seq": payload[3],
        "flags": payload[4],
        "pitch_deg": int.from_bytes(payload[5:6], "big", signed=True),
        "yaw_deg": int.from_bytes(payload[6:7], "big", signed=True),
        "crc_ok": payload[7] == crc8(payload[:7], can_id),
    }


def format_flags(flags: int) -> str:
    on = [name for bit, name in FLAG_NAMES if flags & bit]
    return ",".join(on) if on else "-"


def seq_gap(prev: int | None, cur: int) -> int:
    """Số frame mất giữa hai seq liên tiếp (cuộn vòng 0-255). 0 nghĩa là liền."""
    if prev is None:
        return 0
    return (cur - prev - 1) % 256


def open_socket(iface: str) -> socket.socket:
    sock = socket.socket(socket.PF_CAN, socket.SOCK_RAW, socket.CAN_RAW)
    sock.bind((iface,))
    return sock


HEADER = (f"{'time':>9}  {'state':<11} {'PERC':>5} {'fps':>6} {'seq':>4} "
          f"{'pitch':>6} {'yaw':>5}  {'flags':<24} crc")


def monitor(iface: str, want_id: int | None, count: int) -> int:
    """Đọc và in tới khi đủ `count` frame (0 = vô hạn). Trả mã thoát."""
    try:
        sock = open_socket(iface)
    except OSError as exc:
        print(f"không mở được '{iface}': {exc}", file=sys.stderr)
        print("gợi ý: sudo modprobe vcan && sudo ip link add dev vcan0 type vcan "
              "&& sudo ip link set up vcan0", file=sys.stderr)
        return 1

    print(HEADER)
    print("-" * len(HEADER))
    t0, prev_seq, n_bad, n_seen = time.monotonic(), None, 0, 0
    with sock:
        while count == 0 or n_seen < count:
            raw = sock.recv(CAN_FRAME_SIZE)
            can_id, dlc, data = struct.unpack(CAN_FRAME_FMT, raw)
            can_id &= CAN_EFF_MASK if can_id & CAN_EFF_FLAG else 0x7FF
            if want_id is not None and can_id != want_id:
                continue
            if dlc != 8:
                print(f"  !! dlc={dlc}, không phải frame DMS (id=0x{can_id:X})")
                continue
            d = decode(data[:8], can_id)
            n_seen += 1
            gap = seq_gap(prev_seq, d["seq"])
            prev_seq = d["seq"]
            if not d["crc_ok"]:
                n_bad += 1
            print(f"{time.monotonic() - t0:9.3f}  {d['state_name']:<11} "
                  f"{d['perclos_pct']:4d}% {d['fps']:6.2f} {d['seq']:4d} "
                  f"{d['pitch_deg']:6d} {d['yaw_deg']:5d}  "
                  f"{format_flags(d['flags']):<24} "
                  f"{'OK' if d['crc_ok'] else 'FAIL'}")
            if gap:
                print(f"  !! seq nhảy cóc: mất {gap} frame")
    print(f"\n{n_seen} frame, {n_bad} sai CRC")
    return 1 if n_bad else 0


# Vector sinh từ chính `dms::Encode` (native/src/can/codec.cpp). Nếu selftest
# đỏ thì một trong hai bản cài đặt đã trôi — sửa, đừng cập nhật vector.
GOLDEN = [
    (0x18FFD010, bytes([0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x49])),
    (0x18FFD010, bytes([0x04, 0x2A, 0x30, 0x07, 0x09, 0xF4, 0x19, 0x7C])),
    (0x18FFD010, bytes([0x03, 0x14, 0x3C, 0x01, 0x08, 0x00, 0x00, 0x9E])),
    (0x123,      bytes([0xFF, 0x64, 0xFF, 0xFF, 0xFF, 0x80, 0x7F, 0xAD])),
]


def selftest() -> int:
    fails = []
    for can_id, frame in GOLDEN:
        d = decode(frame, can_id)
        if not d["crc_ok"]:
            fails.append(f"CRC lệch bản C++ trên id=0x{can_id:X} frame={frame.hex()}")
        # Đổi một byte thì CRC phải phát hiện, nếu không nó vô dụng.
        tampered = bytes([frame[0] ^ 0x01]) + frame[1:]
        if decode(tampered, can_id)["crc_ok"]:
            fails.append(f"CRC không bắt được sửa byte trên id=0x{can_id:X}")
        # CRC phủ ID: cùng payload, ID khác thì phải FAIL.
        if decode(frame, can_id ^ 0x1)["crc_ok"]:
            fails.append(f"CRC không phủ CAN ID trên id=0x{can_id:X}")

    d = decode(GOLDEN[1][1], GOLDEN[1][0])
    checks = [("state", d["state_name"], "CRITICAL"), ("perclos", d["perclos_pct"], 42),
              ("fps", d["fps"], 12.0), ("seq", d["seq"], 7),
              ("pitch", d["pitch_deg"], -12), ("yaw", d["yaw_deg"], 25),
              ("flags", format_flags(d["flags"]), "yawn,calibrated")]
    fails += [f"{n}: {got!r} != {want!r}" for n, got, want in checks if got != want]
    fails += [f"seq_gap{a}: {seq_gap(*a)} != {w}"
              for a, w in [((None, 5), 0), ((5, 6), 0), ((5, 9), 3), ((254, 1), 2)]
              if seq_gap(*a) != w]

    for f in fails:
        print(f"FAIL  {f}", file=sys.stderr)
    print("selftest FAIL" if fails else "selftest OK")
    return 1 if fails else 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("iface", nargs="?", default="vcan0", help="vcan0 / can0")
    ap.add_argument("--id", type=lambda s: int(s, 0), default=DEFAULT_CAN_ID,
                    help=f"chỉ hiện ID này (mặc định 0x{DEFAULT_CAN_ID:X}); "
                         "dùng --all để bỏ lọc")
    ap.add_argument("--all", action="store_true", help="hiện mọi CAN ID")
    ap.add_argument("--count", type=int, default=0, help="dừng sau N frame (0 = mãi)")
    ap.add_argument("--selftest", action="store_true",
                    help="đối chiếu CRC/decode với vector từ bản C++, không cần bus")
    args = ap.parse_args(argv)

    if args.selftest:
        return selftest()
    try:
        return monitor(args.iface, None if args.all else args.id, args.count)
    except KeyboardInterrupt:
        print()
        return 0


if __name__ == "__main__":
    sys.exit(main())
