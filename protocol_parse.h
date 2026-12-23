#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#define FRAME_HEAD1      0xAA
#define FRAME_HEAD2      0x55
#define FRAME_TAIL1      0x0D
#define FRAME_TAIL2      0x0A
#define FRAME_MAX_DATA   255

typedef enum {
    PARSE_ERR_NONE  = 0,   /* 无错误（保留 0，便于用 if(err) 判断） */
    PARSE_ERR_HEAD2,       /* 0xAA 后不是 0x55，帧头同步失败 */
    PARSE_ERR_LEN,         /* LEN > FRAME_MAX_DATA，帧长非法/溢出 */
    PARSE_ERR_CRC,         /* CRC16 校验不匹配 */
    PARSE_ERR_TAIL1,       /* 帧尾第 1 字节不是 0x0D */
    PARSE_ERR_TAIL2,       /* 帧尾第 2 字节不是 0x0A */
    PARSE_ERR_STATE,       /* 状态机处于非法状态 */
    PARSE_ERR_TIMEOUT      /* 可选：收帧超时（需定时器支持，暂不用可删） */
} parse_err_t;

/* 完整帧结构体（内存对齐需注意，建议按字节序列化收发） */
typedef struct {
    uint8_t  head1;                  /* 0xAA */
    uint8_t  head2;                  /* 0x55 */
    uint16_t  len;                    /* DATA 长度 */
    uint16_t  cmd;                    /* 命令字 */
    uint8_t  data[FRAME_MAX_DATA];   /* 原始数据 */
    uint16_t crc;                    /* CRC16，小端 */
    uint8_t  tail1;                  /* 0x0D */
    uint8_t  tail2;                  /* 0x0A */
} proto_frame_t;

typedef struct  proto_parse_t* proto_parse_handle;
/* 回调约定：帧就绪时先复位解析状态机（回到 WAIT_HEAD1）再调用 cb，
 * 因此 cb 内可安全重入 proto_parse_input；frame 为值拷贝，不依赖 h 内部缓冲。 */
typedef void (*proto_parse_cb_t)     (proto_parse_handle h, proto_frame_t frame, void *user);
typedef void (*proto_parse_err_cb_t) (proto_parse_handle h, parse_err_t err, void *user);

/* 创建解析实例（cb: 帧就绪回调；err_cb: 错误回调；user: 透传给两个回调的上下文） */
proto_parse_handle proto_parse_create(proto_parse_cb_t cb);
proto_parse_handle proto_parse_create_ex(proto_parse_cb_t cb,
                                         proto_parse_err_cb_t err_cb,
                                         void *user);
void proto_parse_set_err_cb(proto_parse_handle h, proto_parse_err_cb_t err_cb, void *user);

/* 复位解析状态机：清现场 + err 置 PARSE_ERR_NONE + 回到 WAIT_HEAD1 */
void proto_parse_reset(proto_parse_handle h);
parse_err_t proto_parse_get_err(proto_parse_handle h);
const char *proto_parse_err_str(parse_err_t err);

/* 返回 0: 本批输入处理完毕；-1: 进入 PARSE_STATE_ERROR 停机态 */
int8_t proto_parse_input(proto_parse_handle h, uint8_t *pdata, uint16_t size);
