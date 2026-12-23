/* SPDX-License-Identifier: Apache-2.0 */
#include "pn_scene.h"

bool pn_scene_font_idle(const pn_scene_t *s){
    return s && !s->reader && !s->hot && !s->opening && !s->overlay && !s->borrowed &&
           !s->settings && !s->scope && !s->face;
}
bool pn_scene_commit(pn_scene_t *last,pn_scene_t s,const pn_pool_t *p){
    if(!last || !p || p->speculative || p->reclaiming || p->protect_depth ||
       p->used>p->limit || p->reserved>p->limit-p->used || p->reserved!=s.quota)return false;
    size_t bytes=0,live=0;
    for(unsigned i=0;i<PN_MEM_COUNT;i++){
        if(p->memory[i].used>p->used-bytes || p->memory[i].live>p->live-live)return false;
        bytes+=p->memory[i].used;live+=p->memory[i].live;
    }
    if(bytes!=p->used || live!=p->live)return false;
    if((s.first_confirmed || s.suspended) && !s.reader)return false;
    if(s.index_gate && (!s.opening || !s.reader))return false;
    if(s.tf_exclusive && (s.reader || s.hot || s.opening || s.settings || s.borrowed))return false;
    if(s.released && s.tf_exclusive)return false;
    if(s.probe && s.radio!=PN_RF_SCAN && s.radio!=PN_RF_PROBE)return false;
    if((s.kind==PN_SCENE_TRANSFER || s.kind==PN_SCENE_ONLINE || s.radio==PN_RF_OTA) && !s.quota)return false;
    if(last->tf_exclusive && last->kind!=s.kind && !s.released)return false;
    *last=s;return true;
}
bool pn_scene_grant(pn_pool_t *p,pn_quota_t *q,size_t ui,size_t minimum,size_t maximum){
    size_t free=pn_pool_available(p);
    if(free<=ui || free-ui<minimum || minimum>maximum)return false;
    return pn_pool_grant(p,free-ui<maximum?free-ui:maximum,q);
}
