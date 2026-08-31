// test_dms_codec.c — codec vectors and roundtrip vs host C++ codec.
// Hard-coded CRC values were derived independently with a throwaway Python
// script implementing CRC-8 SAE J1850 (poly 0x1D, init 0xFF, xorout 0xFF)
// over the big-endian CAN-ID bytes 18 FF D0 10 then payload bytes 0..6.
#include <stdio.h>
#include <string.h>

#include "dms_codec.h"

static int g_checks;
static int g_fails;

#define CHECK(cond)                                                       \
    do {                                                                  \
        ++g_checks;                                                       \
        if (!(cond)) {                                                    \
            ++g_fails;                                                    \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                 \
    } while (0)

// Payload {state=2, perclos=42, fps_x4=60, seq=7, flags=0b1011, pitch=-15, yaw=20}
// -> CRC 0x8E (python-derived).
static const uint8_t VECTOR_A[8] = {0x02, 0x2A, 0x3C, 0x07, 0x0B, 0xF1, 0x14, 0x8E};
// Same payload with state=3 (kWarning, plan Task 4.1 vector) -> CRC 0xD3.
static const uint8_t VECTOR_B[8] = {0x03, 0x2A, 0x3C, 0x07, 0x0B, 0xF1, 0x14, 0xD3};
// All-zero payload -> CRC 0x14 (python-derived).
static const uint8_t VECTOR_ZERO[8] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x14};

static void make_payload_a(dms_payload_t *p)
{
    p->state = 2;
    p->perclos_pct = 42;
    p->fps_x4 = 60;
    p->seq = 7;
    p->flags = 0x0B; // 0b1011: yawn, head_down, calibrated
    p->pitch_deg = -15;
    p->yaw_deg = 20;
}

static void test_hardcoded_vector_decodes(void)
{
    dms_payload_t p;
    CHECK(dms_decode(VECTOR_A, DMS_CAN_ID, &p));
    CHECK(p.state == 2);
    CHECK(p.perclos_pct == 42);
    CHECK(p.fps_x4 == 60);
    CHECK(p.seq == 7);
    CHECK(p.flags == 0x0B);
    CHECK(p.pitch_deg == -15);
    CHECK(p.yaw_deg == 20);

    dms_payload_t q;
    CHECK(dms_decode(VECTOR_B, DMS_CAN_ID, &q));
    CHECK(q.state == 3); // kWarning in the native enum
    CHECK(q.pitch_deg == -15);

    dms_payload_t z;
    CHECK(dms_decode(VECTOR_ZERO, DMS_CAN_ID, &z));
    CHECK(z.state == DMS_STATE_CALIBRATING);
}

static void test_crc_function_matches_vectors(void)
{
    CHECK(dms_crc8(VECTOR_A, 7, DMS_CAN_ID) == 0x8E);
    CHECK(dms_crc8(VECTOR_B, 7, DMS_CAN_ID) == 0xD3);
    CHECK(dms_crc8(VECTOR_ZERO, 7, DMS_CAN_ID) == 0x14);
}

static void test_encode_matches_hardcoded_vector(void)
{
    dms_payload_t p;
    make_payload_a(&p);
    uint8_t out[8];
    dms_encode(&p, DMS_CAN_ID, out);
    CHECK(memcmp(out, VECTOR_A, 8) == 0);

    p.state = 3;
    dms_encode(&p, DMS_CAN_ID, out);
    CHECK(memcmp(out, VECTOR_B, 8) == 0);
}

static void test_roundtrip_extremes(void)
{
    dms_payload_t in = {
        .state = DMS_STATE_CRITICAL,
        .perclos_pct = 100,
        .fps_x4 = 255,
        .seq = 255,
        .flags = 0xFF,
        .pitch_deg = -128,
        .yaw_deg = 127,
    };
    uint8_t out[8];
    dms_payload_t rt;
    dms_encode(&in, DMS_CAN_ID, out);
    CHECK(dms_decode(out, DMS_CAN_ID, &rt));
    CHECK(memcmp(&in, &rt, sizeof(in)) == 0);

    in.perclos_pct = 0;
    in.pitch_deg = 127;
    in.yaw_deg = -128;
    in.seq = 0;
    dms_encode(&in, DMS_CAN_ID, out);
    CHECK(dms_decode(out, DMS_CAN_ID, &rt));
    CHECK(memcmp(&in, &rt, sizeof(in)) == 0);
}

static void test_decode_rejects_corrupted_byte6(void)
{
    uint8_t f[8];
    memcpy(f, VECTOR_A, 8);
    f[6] ^= 0xFF; // flip yaw
    dms_payload_t p;
    CHECK(!dms_decode(f, DMS_CAN_ID, &p));
}

static void test_decode_rejects_corrupted_byte2(void)
{
    uint8_t f[8];
    memcpy(f, VECTOR_A, 8);
    f[2] ^= 0xFF; // flip fps (plan Task 4.1 vector corruption)
    dms_payload_t p;
    CHECK(!dms_decode(f, DMS_CAN_ID, &p));
}

static void test_decode_rejects_wrong_can_id(void)
{
    dms_payload_t p;
    CHECK(!dms_decode(VECTOR_A, 0x18FFD011U, &p));
    CHECK(!dms_decode(VECTOR_A, 0x18FFD000U, &p));
}

static void test_decode_rejects_null(void)
{
    dms_payload_t p;
    CHECK(!dms_decode(NULL, DMS_CAN_ID, &p));
    CHECK(!dms_decode(VECTOR_A, DMS_CAN_ID, NULL));
}

static void test_fps_scaling(void)
{
    CHECK(dms_decode_fps(0) == 0.0f);
    CHECK(dms_decode_fps(60) == 15.0f);
}

int main(void)
{
    test_hardcoded_vector_decodes();
    test_crc_function_matches_vectors();
    test_encode_matches_hardcoded_vector();
    test_roundtrip_extremes();
    test_decode_rejects_corrupted_byte6();
    test_decode_rejects_corrupted_byte2();
    test_decode_rejects_wrong_can_id();
    test_decode_rejects_null();
    test_fps_scaling();

    printf("test_dms_codec: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
