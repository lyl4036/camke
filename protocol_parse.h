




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

/* 完整帧结构体（内存对齐需注意，建议按字节序列化收发） */
typedef struct {
    uint8_t  head1;                  /* 0xAA */
    uint8_t  head2;                  /* 0x55 */
    uint16_t  len;                    /* DATA 长度 */
    uint16_t  cmd;                    /* 命令字 */
    uint8_t  data[FRAME_MAX_DATA];   /* 载荷 */
    uint16_t crc;                    /* CRC16，小端 */
    uint8_t  tail1;                  /* 0x0D */
    uint8_t  tail2;                  /* 0x0A */
} proto_frame_t;
typedef struct  proto_parse_t* proto_parse_handle;
typedef void (*proto_parse_cb_t) (proto_parse_handle h,proto_frame_t frame,void *user);


//这是解析层对上是不用crc 和头的
struct  proto_parse_t
{

    

    uint16_t  len;                    /* DATA 长度 */
    uint16_t  cmd;                    /* 命令字 */
    uint8_t  data[FRAME_MAX_DATA];   /* 载荷 */
    proto_frame_t *frame;

    bool frameValidFlag;
    proto_parse_cb_t cb;
    void  *user ; // 为什么要这个
    parse_state_t state;
    uint16_t index;

}
typedef enum {
    PARSE_STATE_WAIT_HEAD1 = 0,  /* 等待帧头第 1 字节 0xAA */
    PARSE_STATE_WAIT_HEAD2,      /* 等待帧头第 2 字节 0x55 */
    PARSE_STATE_WAIT_LEN,        /* 等待长度字段 LEN */
    PARSE_STATE_WAIT_CMD,        /* 等待命令字 CMD */
    PARSE_STATE_WAIT_DATA,       /* 接收 DATA（LEN 字节） */
    PARSE_STATE_WAIT_CRC1,       /* 等待 CRC 低字节 */
    PARSE_STATE_WAIT_CRC2,       /* 等待 CRC 高字节 */
    PARSE_STATE_WAIT_TAIL1,      /* 等待帧尾 0x0D */
    PARSE_STATE_WAIT_TAIL2,      /* 等待帧尾 0x0A */
    PARSE_STATE_FRAME_READY,     /* 收齐一帧，可投递 */
    PARSE_STATE_ERROR            /* 校验失败/帧错误 */
} parse_state_t;

proto_parse_handle proto_parse_create(proto_parse_cb_t cb)
{

}

proto_parse_input( proto_parse_handle h ,uin8_t *pdata,uint16_t  size)
{
    if(NULL == h || NULL == || pdata size >0) return 0;
    uint16_t index = 0;
    while(index < size)
    {
        switch (h->state)
        {
            case PARSE_STATE_WAIT_HEAD1:
            {
                if(PARSE_STATE_WAIT_HEAD1 == pdata[i])
                {
                    h->state = PARSE_STATE_WAIT_HEAD2;
                }
                break;
            }
            case PARSE_STATE_WAIT_HEAD2:
            {
                if(PARSE_STATE_WAIT_HEAD2 == pdata[i])
                {
                    h->state = PARSE_STATE_WAIT_LEN;
                }
            }
            case PARSE_STATE_WAIT_LEN:
            {
                
                
                if(index + pdata[i] >FRAME_MAX_DATA) 
                {
                    break;
                }
                index += pdata[i];// 如何 处理越界
                h->state = PARSE_STATE_WAIT_CMD;
                break;
            }
            case PARSE_STATE_WAIT_CMD:
            {
                h->cmd = pdata[i];
            }

        }
    }

}