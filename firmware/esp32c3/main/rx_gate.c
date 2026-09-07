// rx_gate.c — xem rx_gate.h cho lý do tồn tại và giới hạn đã biết.
#include "rx_gate.h"

static bool state_is_defined(uint8_t state)
{
    switch (state) {
    case DMS_STATE_CALIBRATING:
    case DMS_STATE_OK:
    case DMS_STATE_ATTENTION:
    case DMS_STATE_WARNING:
    case DMS_STATE_CRITICAL:
    case DMS_STATE_FAULT:
        return true;
    default:
        return false;
    }
}

static bool angle_is_plausible(int8_t deg)
{
    return deg >= -DMS_RX_MAX_ANGLE_DEG && deg <= DMS_RX_MAX_ANGLE_DEG;
}

static bool in_range(const dms_payload_t *p)
{
    return p->perclos_pct <= DMS_RX_MAX_PERCLOS_PCT &&
           p->fps_x4 <= DMS_RX_MAX_FPS_X4 &&
           angle_is_plausible(p->pitch_deg) &&
           angle_is_plausible(p->yaw_deg);
}

// Đúng khi khung mới hơn khung đã nhận, và không xa quá trần cho phép.
// Số học vòng quanh 8 bit: khung phát lại từ quá khứ cho hiệu số lớn.
static bool seq_advances(const rx_gate_t *g, uint8_t seq)
{
    const uint8_t gap = (uint8_t)(seq - g->last_seq);
    return gap != 0 && gap <= g->max_seq_gap;
}

void rx_gate_init(rx_gate_t *g, uint32_t resync_after_ms, uint8_t max_seq_gap)
{
    for (int i = 0; i < RX_VERDICT_COUNT; ++i) {
        g->rejects[i] = 0;
    }
    g->last_seq = 0;
    g->last_accept_ms = 0;
    g->synced = false;
    g->resync_after_ms = resync_after_ms;
    g->max_seq_gap = max_seq_gap;
}

static rx_verdict_t reject(rx_gate_t *g, rx_verdict_t v)
{
    ++g->rejects[v];
    return v;
}

rx_verdict_t rx_gate_check(rx_gate_t *g, uint32_t can_id,
                           const dms_payload_t *p, uint32_t now_ms)
{
    if (can_id != DMS_CAN_ID) {
        return reject(g, RX_REJECT_ID);
    }
    if (!state_is_defined(p->state)) {
        return reject(g, RX_REJECT_STATE);
    }
    if ((p->flags & (uint8_t)~(DMS_FLAG_YAWN | DMS_FLAG_HEAD_DOWN |
                               DMS_FLAG_GAZE_OFF | DMS_FLAG_CALIBRATED)) != 0) {
        return reject(g, RX_REJECT_FLAGS);
    }
    if (!in_range(p)) {
        return reject(g, RX_REJECT_RANGE);
    }

    // dmsd khởi động lại thì seq quay về 0. Chỉ đồng bộ lại khi khung cuối
    // được chấp nhận đã cũ hơn timeout watchdog — tức là đúng thời điểm
    // heartbeat vốn đã coi như mất, nên việc này không mở thêm cửa sổ nào.
    const bool stale = (uint32_t)(now_ms - g->last_accept_ms) >= g->resync_after_ms;
    if (g->synced && !stale && !seq_advances(g, p->seq)) {
        return reject(g, RX_REJECT_SEQ);
    }

    g->last_seq = p->seq;
    g->last_accept_ms = now_ms;
    g->synced = true;
    return RX_ACCEPT;
}

const char *rx_verdict_name(rx_verdict_t v)
{
    switch (v) {
    case RX_ACCEPT:        return "accept";
    case RX_REJECT_ID:     return "id";
    case RX_REJECT_STATE:  return "state";
    case RX_REJECT_FLAGS:  return "flags";
    case RX_REJECT_RANGE:  return "range";
    case RX_REJECT_SEQ:    return "seq";
    default:               return "?";
    }
}
