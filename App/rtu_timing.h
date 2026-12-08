#ifndef NODE_RTU_TIMING_H
#define NODE_RTU_TIMING_H
#include <stdint.h>
/* 19,200 baud, 1 start + 8 data + parity + 1 stop bit. Round up to TIM2 ticks. */
enum { RTU_CHAR_US = 573, RTU_T15_US = 860, RTU_T35_US = 2006 };
typedef enum { GAP_CONTINUE, GAP_INVALID, GAP_NEW_FRAME } RtuGap;
static inline RtuGap rtu_gap(uint16_t last_end_us, uint16_t start_us)
{
    uint16_t gap = (uint16_t)(start_us - last_end_us);
    if (gap >= RTU_T35_US) return GAP_NEW_FRAME;
    return gap >= RTU_T15_US ? GAP_INVALID : GAP_CONTINUE;
}
#endif
