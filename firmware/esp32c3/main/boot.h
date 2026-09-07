// boot.h — DMS-13: chính sách khởi động của actuator, tách thuần tuý để test.
//
// app_main TRẢ VỀ là xoá task cuối cùng còn sống: còi im, đèn tắt, và không
// còn ai gọi wd_check nên 120 s ân hạn của watchdog cũng vô nghĩa. Với một
// thiết bị mà công việc duy nhất là kêu khi mất giám sát, "im lặng vì chính
// mình hỏng" là chế độ hỏng tệ nhất có thể.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "alert.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DMS_BOOT_MAX_ATTEMPTS    5U
#define DMS_BOOT_BACKOFF_BASE_MS 100U
#define DMS_BOOT_BACKOFF_MAX_MS  1600U

typedef enum {
    BOOT_ACTION_RUN,     // khởi tạo xong, vào vòng lặp chính
    BOOT_ACTION_RETRY,   // hỏng tạm thời, dọn tài nguyên rồi thử lại
    BOOT_ACTION_FAULT,   // hỏng dai dẳng: kêu FAULT mãi, không được im
} boot_action_t;

boot_action_t boot_decide(bool init_ok, uint8_t attempts_done,
                          uint8_t max_attempts);

// Chờ luỹ thừa 2 có trần. attempts_done = 0 nghĩa là chưa thử lần nào nên
// không chờ. Trần chặn cả tràn số lẫn việc chờ vô hạn.
uint32_t boot_backoff_ms(uint8_t attempts_done, uint32_t base_ms,
                         uint32_t max_ms);

// Mẫu cảnh báo khi actuator tự chẩn đoán là hỏng. Cùng tín hiệu fail-safe
// với mất heartbeat: tài xế phải biết là KHÔNG CÓ AI đang giám sát.
alert_pattern_t boot_fault_pattern(void);

#ifdef __cplusplus
}
#endif
