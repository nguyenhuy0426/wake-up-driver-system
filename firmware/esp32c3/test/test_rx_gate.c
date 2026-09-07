// test_rx_gate.c — DMS-03: khung CAN phải được TIN mới được cho ăn watchdog.
#include <stdio.h>
#include <string.h>

#include "dms_codec.h"
#include "rx_gate.h"

static int g_checks;
static int g_fails;

#define CHECK(cond)                                                         \
    do {                                                                    \
        ++g_checks;                                                         \
        if (!(cond)) {                                                      \
            ++g_fails;                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                   \
    } while (0)

static dms_payload_t good_payload(uint8_t seq)
{
    dms_payload_t p;
    memset(&p, 0, sizeof(p));
    p.state = DMS_STATE_OK;
    p.perclos_pct = 12;
    p.fps_x4 = 60;          // 15 fps
    p.seq = seq;
    p.flags = DMS_FLAG_CALIBRATED;
    p.pitch_deg = -3;
    p.yaw_deg = 5;
    return p;
}

static void gate(rx_gate_t *g)
{
    rx_gate_init(g, /*resync_after_ms=*/1000, DMS_RX_MAX_SEQ_GAP);
}

static void test_accepts_a_well_formed_first_frame(void)
{
    rx_gate_t g;
    gate(&g);
    dms_payload_t p = good_payload(7);
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_ACCEPT);
}

// Đúng kịch bản audit: phát lại y hệt khung seq=7 với CRC hợp lệ. Trước đây
// nó đi thẳng vào wd_feed và giữ ESP32 ở WD_OK / ALERT_SILENT vô thời hạn.
static void test_rejects_replay_of_the_same_sequence(void)
{
    rx_gate_t g;
    gate(&g);
    dms_payload_t p = good_payload(7);
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_ACCEPT);
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1050) == RX_REJECT_SEQ);
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1100) == RX_REJECT_SEQ);
    CHECK(g.rejects[RX_REJECT_SEQ] == 2);
}

// Kịch bản audit thứ hai: state=42 không tồn tại trong bảng trạng thái. CRC
// đúng không có nghĩa là nội dung có nghĩa.
static void test_rejects_states_outside_the_protocol(void)
{
    rx_gate_t g;
    gate(&g);
    dms_payload_t p = good_payload(1);
    p.state = 42;
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_REJECT_STATE);
    p.state = 5;                       // ngay sát CRITICAL nhưng không tồn tại
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_REJECT_STATE);
    p.state = 0xFE;
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_REJECT_STATE);
}

static void test_accepts_every_state_the_protocol_defines(void)
{
    const uint8_t states[] = { DMS_STATE_CALIBRATING, DMS_STATE_OK,
                               DMS_STATE_ATTENTION,   DMS_STATE_WARNING,
                               DMS_STATE_CRITICAL,    DMS_STATE_FAULT };
    for (size_t i = 0; i < sizeof(states) / sizeof(states[0]); ++i) {
        rx_gate_t g;
        gate(&g);
        dms_payload_t p = good_payload(1);
        p.state = states[i];
        CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_ACCEPT);
    }
}

static void test_rejects_undefined_flag_bits(void)
{
    rx_gate_t g;
    gate(&g);
    dms_payload_t p = good_payload(1);
    p.flags = 0x10;                    // bit chưa được định nghĩa
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_REJECT_FLAGS);
    p.flags = 0xFF;
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_REJECT_FLAGS);
}

static void test_rejects_out_of_range_measurements(void)
{
    rx_gate_t g;
    dms_payload_t p;

    gate(&g);
    p = good_payload(1);
    p.perclos_pct = 101;               // PERCLOS là phần trăm
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_REJECT_RANGE);

    gate(&g);
    p = good_payload(1);
    p.fps_x4 = 255;                    // 63.75 fps: camera không chạy nổi
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_REJECT_RANGE);

    gate(&g);
    p = good_payload(1);
    p.pitch_deg = 120;                 // cổ người không gập được ngần đó
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_REJECT_RANGE);

    gate(&g);
    p = good_payload(1);
    p.yaw_deg = -120;
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_REJECT_RANGE);
}

static void test_rejects_frames_from_another_id(void)
{
    rx_gate_t g;
    gate(&g);
    dms_payload_t p = good_payload(1);
    CHECK(rx_gate_check(&g, DMS_CAN_ID + 1, &p, 1000) == RX_REJECT_ID);
    CHECK(g.rejects[RX_REJECT_ID] == 1);
}

static void test_tolerates_dropped_frames_but_not_a_jump_backwards(void)
{
    rx_gate_t g;
    gate(&g);
    dms_payload_t p = good_payload(100);
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_ACCEPT);

    // Hàng đợi RX sâu 16 khung; mất vài khung là bình thường trên bus bận.
    p.seq = 104;
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1100) == RX_ACCEPT);

    // Khung cũ phát lại: khoảng cách vòng quanh vượt trần nên bị loại.
    p.seq = 101;
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1150) == RX_REJECT_SEQ);
}

// dmsd khởi động lại thì seq quay về 0. Nếu cổng không đồng bộ lại, ESP32 sẽ
// loại vĩnh viễn mọi khung của phiên mới — mất báo động thật, đúng loại lỗi
// mà DMS-03 đang cố ngăn.
static void test_resyncs_after_the_heartbeat_was_already_lost(void)
{
    rx_gate_t g;
    gate(&g);
    dms_payload_t p = good_payload(200);
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_ACCEPT);

    p.seq = 0;
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1500) == RX_REJECT_SEQ);

    // Sau khi im lặng quá timeout watchdog, heartbeat coi như đã mất rồi:
    // đồng bộ lại không mở thêm cửa sổ tấn công nào.
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 2001) == RX_ACCEPT);
    p.seq = 1;
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 2050) == RX_ACCEPT);
}

static void test_a_rejected_frame_never_advances_the_gate(void)
{
    rx_gate_t g;
    gate(&g);
    dms_payload_t p = good_payload(10);
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1000) == RX_ACCEPT);

    dms_payload_t bad = good_payload(11);
    bad.state = 42;
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &bad, 1100) == RX_REJECT_STATE);

    // Khung hỏng không được làm mốc thời gian trôi: nếu nó gia hạn
    // last_accept_ms thì kẻ tấn công chỉ cần bơm rác để chặn resync.
    p.seq = 11;
    CHECK(rx_gate_check(&g, DMS_CAN_ID, &p, 1200) == RX_ACCEPT);
}

int main(void)
{
    test_accepts_a_well_formed_first_frame();
    test_rejects_replay_of_the_same_sequence();
    test_rejects_states_outside_the_protocol();
    test_accepts_every_state_the_protocol_defines();
    test_rejects_undefined_flag_bits();
    test_rejects_out_of_range_measurements();
    test_rejects_frames_from_another_id();
    test_tolerates_dropped_frames_but_not_a_jump_backwards();
    test_resyncs_after_the_heartbeat_was_already_lost();
    test_a_rejected_frame_never_advances_the_gate();
    printf("test_rx_gate: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
