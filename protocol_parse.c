#include "protocol_parse.h"

typedef enum {
    PARSE_STATE_WAIT_HEAD1 = 0,  /* 等待帧头第 1 字节 0xAA */
    PARSE_STATE_WAIT_HEAD2,      /* 等待帧头第 2 字节 0x55 */
    PARSE_STATE_WAIT_LEN,        /* 等待 LEN 低字节 */
    PARSE_STATE_WAIT_LEN_H,      /* 等待 LEN 高字节 */
    PARSE_STATE_WAIT_CMD,        /* 等待 CMD 低字节 */
    PARSE_STATE_WAIT_CMD_H,      /* 等待 CMD 高字节 */
    PARSE_STATE_WAIT_DATA,       /* 接收 DATA（LEN 字节） */
    PARSE_STATE_WAIT_CRC1,       /* 暂存 CRC 低字节 */
    PARSE_STATE_WAIT_CRC2,       /* 收 CRC 高字节，并统一计算+校验 CRC */
    PARSE_STATE_WAIT_TAIL1,      /* 等待帧尾 0x0D */
    PARSE_STATE_WAIT_TAIL2,      /* 等待帧尾 0x0A */
    PARSE_STATE_FRAME_READY,     /* 收齐一帧，可投递 */
    PARSE_STATE_ERROR            /* 校验失败/帧错误，停机等待上层复位 */
} parse_state_t;

/* 解析层对上只暴露 len / cmd / payload，不使用 head / crc */
struct proto_parse_t
{
    uint16_t  len;                     /* DATA 长度 */
    uint16_t  cmd;                     /* 命令字 */
    uint8_t   payload[FRAME_MAX_DATA]; /* 有效载荷（与 proto_frame_t.data 对应） */
    uint16_t  rec_len;                 /* 已接收 payload 字节数 */
    uint16_t  crc_recv;                /* 收到的 CRC16（小端，跨调用暂存低字节） */

    proto_frame_t *frame;              /* 预留：目前未使用 */
    bool frameValidFlag;               /* 预留：目前未使用（先复位再回调，回调期间不再置位） */
    proto_parse_cb_t cb;
    proto_parse_err_cb_t err_cb;
    void *user;                        /* 透传给 cb / err_cb 的上下文 */
    parse_state_t state;
    parse_err_t err;                   /* 最近一次错误码；正常为 PARSE_ERR_NONE */
};

static struct proto_parse_t proto_parse;  /* 静态存储期，自动零初始化 */

/* ------------------------------------------------------------------
 * CRC16 假设：初值 0xFFFF、多项式 0xA001（反射，Modbus 常用），
 * 覆盖范围 LEN(2) + CMD(2) + DATA。若协议文档多项式不同，只改这两个宏。
 * ------------------------------------------------------------------ */
#define PROTO_CRC_INIT  0xFFFFu
#define PROTO_CRC_POLY  0xA001u

static uint16_t proto_crc16_update(uint16_t crc, uint8_t byte)
{
    crc ^= byte;
    for (int i = 0; i < 8; ++i) {
        if (crc & 0x0001u) {
            crc = (uint16_t)((crc >> 1) ^ PROTO_CRC_POLY);
        } else {
            crc >>= 1;
        }
    }
    return crc;
}

/* 对已收齐的 LEN + CMD + DATA 一次性计算 CRC16 */
static uint16_t proto_crc16_calc(uint16_t len, uint16_t cmd, const uint8_t *data)
{
    uint16_t crc = PROTO_CRC_INIT;
    crc = proto_crc16_update(crc, (uint8_t)(len & 0xFFu));
    crc = proto_crc16_update(crc, (uint8_t)(len >> 8));
    crc = proto_crc16_update(crc, (uint8_t)(cmd & 0xFFu));
    crc = proto_crc16_update(crc, (uint8_t)(cmd >> 8));
    for (uint16_t i = 0; i < len; ++i) {
        crc = proto_crc16_update(crc, data[i]);
    }
    return crc;
}

/* ------------------------------------------------------------------
 * 状态跳转：清现场 + 回到 WAIT_HEAD1，不通知上层。
 * 既用于 proto_parse_create 初始化，也用于上层显式恢复。
 * ------------------------------------------------------------------ */
void proto_parse_reset(proto_parse_handle h)
{
    if (NULL == h) return;
    h->len = 0;
    h->cmd = 0;
    h->rec_len = 0;
    h->crc_recv = 0;
    h->frameValidFlag = false;
    h->err = PARSE_ERR_NONE;
    h->state = PARSE_STATE_WAIT_HEAD1;
}

/* ------------------------------------------------------------------
 * 动作：只记录 h->err 并通知上层，绝不修改 h->state。
 * ------------------------------------------------------------------ */
static void proto_parse_Error(proto_parse_handle h, parse_err_t err)
{
    if (NULL == h) return;
    h->err = err;
    if (h->err_cb) h->err_cb(h, err, h->user);
}

/* 组合入口：所有出错点统一走这里 —— 先切到停机错误态，再通知上层。
 * 注意顺序：先切状态再通知，这样 err_cb 内调用 proto_parse_reset 可以生效，
 * 不会被随后的 state 赋值覆盖。 */
static void proto_parse_fail(proto_parse_handle h, parse_err_t err)
{
    h->state = PARSE_STATE_ERROR;
    proto_parse_Error(h, err);
}

proto_parse_handle proto_parse_create(proto_parse_cb_t cb)
{
    return proto_parse_create_ex(cb, NULL, NULL);
}

proto_parse_handle proto_parse_create_ex(proto_parse_cb_t cb,
                                         proto_parse_err_cb_t err_cb,
                                         void *user)
{
    memset(&proto_parse, 0, sizeof(struct proto_parse_t));
    proto_parse.cb = cb;
    proto_parse.err_cb = err_cb;
    proto_parse.user = user;
    proto_parse_reset(&proto_parse);
    return &proto_parse;
}

void proto_parse_set_err_cb(proto_parse_handle h, proto_parse_err_cb_t err_cb, void *user)
{
    if (NULL == h) return;
    h->err_cb = err_cb;
    h->user = user;
}

parse_err_t proto_parse_get_err(proto_parse_handle h)
{
    return (NULL == h) ? PARSE_ERR_NONE : h->err;
}

const char *proto_parse_err_str(parse_err_t err)
{
    switch (err) {
    case PARSE_ERR_NONE:    return "none";
    case PARSE_ERR_HEAD2:   return "head2 mismatch";
    case PARSE_ERR_LEN:     return "len overflow";
    case PARSE_ERR_CRC:     return "crc mismatch";
    case PARSE_ERR_TAIL1:   return "tail1 mismatch";
    case PARSE_ERR_TAIL2:   return "tail2 mismatch";
    case PARSE_ERR_STATE:   return "invalid state";
    case PARSE_ERR_TIMEOUT: return "timeout";
    default:                return "unknown";
    }
}

int8_t proto_parse_input(proto_parse_handle h, uint8_t *pdata, uint16_t size)
{
    if (NULL == h || NULL == pdata || 0 == size) return 0;

    uint16_t index = 0;
    while (index < size)
    {
        uint8_t b = pdata[index++];

        switch (h->state)
        {
            case PARSE_STATE_WAIT_HEAD1:
                if (FRAME_HEAD1 == b) {
                    h->state = PARSE_STATE_WAIT_HEAD2;
                }
                break;

            case PARSE_STATE_WAIT_HEAD2:
                if (FRAME_HEAD2 == b) {
                    h->state = PARSE_STATE_WAIT_LEN;
                } else {
                    proto_parse_fail(h, PARSE_ERR_HEAD2);
                }
                break;

            case PARSE_STATE_WAIT_LEN:       /* LEN 低字节 */
                h->len = (uint16_t)b;
                h->state = PARSE_STATE_WAIT_LEN_H;
                break;

            case PARSE_STATE_WAIT_LEN_H:     /* LEN 高字节 */
                h->len |= (uint16_t)b << 8;
                if (h->len > FRAME_MAX_DATA) {
                    proto_parse_fail(h, PARSE_ERR_LEN);
                    break;
                }
                h->state = PARSE_STATE_WAIT_CMD;
                break;

            case PARSE_STATE_WAIT_CMD:       /* CMD 低字节 */
                h->cmd = (uint16_t)b;
                h->state = PARSE_STATE_WAIT_CMD_H;
                break;

            case PARSE_STATE_WAIT_CMD_H:     /* CMD 高字节 */
                h->cmd |= (uint16_t)b << 8;
                h->rec_len = 0;
                h->state = (0 == h->len) ? PARSE_STATE_WAIT_CRC1
                                         : PARSE_STATE_WAIT_DATA;
                break;

            case PARSE_STATE_WAIT_DATA: //暂时耦合，字节消费行为 + 下一状态切换，写在同一个 case 里
                h->payload[h->rec_len++] = b; /* 行为：消费字节 */
                if (h->rec_len >= h->len) {    /* 切换：下一状态 */
                    h->state = PARSE_STATE_WAIT_CRC1;
                }
                break;

            case PARSE_STATE_WAIT_CRC1:      /* 暂存 CRC 低字节（小端） */
                h->crc_recv = (uint16_t)b;
                h->state = PARSE_STATE_WAIT_CRC2;
                break;

            case PARSE_STATE_WAIT_CRC2:      /* 统一计算 CRC 并与收到的两字节比对 */
                h->crc_recv |= (uint16_t)b << 8;
                if (h->crc_recv != proto_crc16_calc(h->len, h->cmd, h->payload)) {
                    proto_parse_fail(h, PARSE_ERR_CRC);
                    break;
                }
                h->state = PARSE_STATE_WAIT_TAIL1;
                break;

            case PARSE_STATE_WAIT_TAIL1:
                if (FRAME_TAIL1 == b) {
                    h->state = PARSE_STATE_WAIT_TAIL2;
                } else {
                    proto_parse_fail(h, PARSE_ERR_TAIL1);
                }
                break;

            case PARSE_STATE_WAIT_TAIL2:
                if (FRAME_TAIL2 == b) {
                    /* 先组装帧（值拷贝），再复位，最后回调：
                     * 回调期间 h 已处于 WAIT_HEAD1 干净态，可安全重入 proto_parse_input。 */
                    proto_frame_t frame;
                    frame.head1 = FRAME_HEAD1;
                    frame.head2 = FRAME_HEAD2;
                    frame.len   = h->len;
                    frame.cmd   = h->cmd;
                    memcpy(frame.data, h->payload, h->len);
                    frame.crc   = h->crc_recv;
                    frame.tail1 = FRAME_TAIL1;
                    frame.tail2 = FRAME_TAIL2;
                    proto_parse_reset(h);
                    if (h->cb) h->cb(h, frame, h->user);
                } else {
                    proto_parse_fail(h, PARSE_ERR_TAIL2);
                }
                break;

            case PARSE_STATE_FRAME_READY:
                proto_parse_reset(h);
                break;

            case PARSE_STATE_ERROR:
                /* 停机态：忽略后续字节，等上层调用 proto_parse_reset（或在 err_cb 内复位） */
                return -1;

            default:
                proto_parse_fail(h, PARSE_ERR_STATE);
                break;
        }

        /* 统一错误出口：仅限未被 err_cb 复位的停机态；通知已在 proto_parse_fail 内完成 */
        if (PARSE_STATE_ERROR == h->state) {
            return -1;
        }
    }
    return 0;
}
