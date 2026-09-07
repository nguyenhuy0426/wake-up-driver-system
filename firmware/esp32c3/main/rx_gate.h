// rx_gate.h — DMS-03: cổng tin cậy cho khung CAN trước khi cho ăn watchdog.
//
// CRC chỉ chứng minh khung KHÔNG BỊ HỎNG trên đường truyền. Nó không chứng
// minh khung đến TỪ dmsd, cũng không chứng minh nội dung có nghĩa: thuật toán
// CRC-8 J1850 là công khai, ai ghi được lên bus cũng tính được.
//
// GIỚI HẠN ĐÃ BIẾT: bộ đếm tuần tự tăng dần KHÔNG phải cơ chế chống giả mạo.
// Nó chặn phát lại nguyên văn và khung lạc hậu, chứ không chặn được kẻ tấn
// công tự sinh chuỗi seq hợp lệ. Chống giả mạo thật cần MAC có khoá chia sẻ
// (SecOC / CAN-FD authenticated) — nằm ngoài phạm vi bản vá này và phải được
// giải quyết trước khi lên xe thật.
//
// Không có header ESP nào ở đây: file này biên dịch cả cho test trên host.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "dms_codec.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RX_ACCEPT = 0,
    RX_REJECT_ID,      // không phải ID của luồng DMS
    RX_REJECT_STATE,   // trạng thái không có trong giao thức
    RX_REJECT_FLAGS,   // bit cờ chưa được định nghĩa
    RX_REJECT_RANGE,   // số đo nằm ngoài dải vật lý
    RX_REJECT_SEQ,     // phát lại, lạc hậu, hoặc nhảy quá xa
    RX_VERDICT_COUNT,
} rx_verdict_t;

// Hàng đợi RX sâu 16 khung, và ở 15 fps thì mất quá 16 khung đã là quá
// timeout watchdog. Trần càng rộng thì cửa sổ phát lại khung cũ càng rộng.
#define DMS_RX_MAX_SEQ_GAP 16U

// Dải hợp lệ của số đo. Ngoài dải này thì hoặc dmsd hỏng, hoặc khung là giả.
#define DMS_RX_MAX_PERCLOS_PCT 100U
#define DMS_RX_MAX_FPS_X4      240U   // 60 fps
#define DMS_RX_MAX_ANGLE_DEG   90

typedef struct {
    uint8_t  last_seq;
    uint32_t last_accept_ms;
    bool     synced;
    uint32_t resync_after_ms;   // = timeout watchdog
    uint8_t  max_seq_gap;
    uint32_t rejects[RX_VERDICT_COUNT];
} rx_gate_t;

void rx_gate_init(rx_gate_t *g, uint32_t resync_after_ms, uint8_t max_seq_gap);

// Chỉ RX_ACCEPT mới được đi tiếp tới wd_feed(). Trạng thái cổng chỉ thay đổi
// khi chấp nhận: khung bị loại không được gia hạn mốc thời gian, nếu không kẻ
// tấn công chỉ cần bơm rác liên tục là chặn được việc đồng bộ lại.
rx_verdict_t rx_gate_check(rx_gate_t *g, uint32_t can_id,
                           const dms_payload_t *p, uint32_t now_ms);

// Tên ngắn cho log; luôn khác NULL.
const char *rx_verdict_name(rx_verdict_t v);

#ifdef __cplusplus
}
#endif
