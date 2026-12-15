/* SPDX-License-Identifier: Apache-2.0
 * 无设备测试，断言任何写、擦除及伪装的读都到不了总线。/ Offline tests reject writes, erases and malformed reads before bus dispatch.
 */
#include "main/allow.h"
#include <assert.h>
#include <stdio.h>

int main(void){
    unsigned refused=0;
    const unsigned destructive[]={24,25,26,27,28,29,32,33,35,36,38,42,52,53,56};
    for(unsigned app=0;app<2;app++){
        for(unsigned op=0;op<256;op++){
            assert(!ro_allow(op,0,false,true,512,512,app));
            assert(!ro_allow(op,0,false,false,512,512,app));
            refused+=2;
        }
        for(unsigned j=0;j<sizeof destructive/sizeof destructive[0];j++){
            unsigned op=destructive[j];
            assert(!ro_allow(op,0,false,false,0,0,app));
            assert(!ro_allow(op,17,true,true,512,512,app));
            assert(!ro_allow(op,~0u,false,false,0,0,app));
            refused+=3;
        }
    }
    assert(!ro_allow(6,0,false,false,0,0,false));
    assert(!ro_allow(6,2,false,false,0,0,true));
    assert(!ro_allow(18,0,true,true,65536,512,false));
    assert(!ro_allow(17,0,true,true,512,512,true));
    assert(!ro_allow(17,0,true,false,512,512,false));
    assert(ro_allow(17,8,true,true,512,512,false));
    assert(ro_allow(18,8,true,true,32768,512,false));
    assert(ro_allow(51,0,true,true,8,8,true));
    assert(ro_allow(6,0,false,false,0,0,true));
    printf("%u rejected requests, 4 allowed controls\n",refused+5);
}
