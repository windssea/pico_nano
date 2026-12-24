/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdint.h>
#ifndef PN_BODY_SNAP
#define PN_BODY_SNAP 1
#endif
/// 只在横排正文绘制出口对齐，保留排版坐标。/ Snap horizontal body paint only, preserving layout coordinates.
static inline int32_t pn_body_x(int32_t x){
    if(!PN_BODY_SNAP)return x;
    int64_t v=x,r=((v+(v<0?-32:32))/64)*64;
    return r>2147483584?2147483584:r<INT32_MIN?INT32_MIN:(int32_t)r;
}
/// 竖排只预热不变换的汉字。/ Only warm untransformed Han glyphs in vertical text.
static inline int pn_warmable(int vertical,uint32_t cp){
    return cp>=32 && cp!=127 && (!vertical || (cp>=0x4e00 && cp<=0x9fff));
}
