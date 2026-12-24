/* SPDX-License-Identifier: Apache-2.0
 * 中文：诊断端口和嵌套scope均属调用线程。/ English: diagnostic ports and nested scopes belong to the calling thread. */
#include "pn_profile.h"
static _Thread_local pn_profile_clock_fn clock_port;
static _Thread_local pn_profile_emit_fn emit_port;
static _Thread_local void *port_ctx;
// 分配器只访问线程自有的计数，不保留调用者的栈地址。/ Keep allocator counters thread-owned, never retaining caller stack addresses.
static _Thread_local pn_profile_workspace_t *workspace;
static _Thread_local unsigned depth,generation;
void pn_profile_bind(pn_profile_workspace_t *storage,pn_profile_clock_fn clock,pn_profile_emit_fn emit,void *ctx){
    if(depth)return;
    workspace=clock && emit?storage:NULL;
    clock_port=workspace?clock:NULL;emit_port=workspace?emit:NULL;port_ctx=workspace?ctx:NULL;
}
#ifndef ESP_PLATFORM
void pn_profile_port(pn_profile_clock_fn clock,pn_profile_emit_fn emit,void *ctx){
    static _Thread_local pn_profile_workspace_t storage;
    pn_profile_bind(&storage,clock,emit,ctx);
}
#endif
uint64_t pn_profile_time(void){return clock_port && emit_port?clock_port(port_ctx):0;}
void pn_profile_observe(pn_pool_t *pool,const char *phase,pn_status_t status,uint64_t elapsed,const pn_profile_io_t *io){
    if(!clock_port || !emit_port)return;
    pn_profile_event_t e={.phase=phase,.elapsed_us=elapsed,.status=status,.pool=pool,.begin_bytes=pool?pool->used:0,.end_bytes=pool?pool->used:0,.peak_bytes=pool?pool->used:0};
    if(io)e.io=*io;
    emit_port(port_ctx,&e);
}
void pn_profile_file(pn_pool_t *pool,const char *phase,pn_status_t status,const char *resource){
    if(!clock_port || !emit_port)return;
    pn_profile_event_t event={.phase=phase,.status=status,.pool=pool,.resource=resource};
    if(pool)event.begin_bytes=event.end_bytes=event.peak_bytes=pool->used;
    emit_port(port_ctx,&event);
}
void pn_profile_position(pn_pool_t *pool,const char *phase,pn_status_t status,const pn_profile_position_t *position){
    if(!clock_port || !emit_port)return;
    pn_profile_event_t event={.phase=phase,.status=status,.pool=pool,.position=position};
    emit_port(port_ctx,&event);
}
void pn_profile_begin(pn_profile_span_t *s,pn_pool_t *pool,const char *phase){
    *s=(pn_profile_span_t){0};if(!workspace || depth>=sizeof workspace->peaks/sizeof workspace->peaks[0])return;
    s->slot=depth++;s->token=++generation;
    s->pool=pool;s->phase=phase;s->started=clock_port(port_ctx);s->begin_bytes=pool?pool->used:0;s->peak_bytes=s->begin_bytes;s->attempts=pool?pool->attempts:0;s->active=true;
    workspace->peaks[s->slot]=(pn_profile_peak_t){(uintptr_t)pool,s->begin_bytes,s->token};
}
void pn_profile_allocation(pn_pool_t *pool){
    for(unsigned i=0;i<depth;i++){
        pn_profile_peak_t *peak=&workspace->peaks[i];
        if(peak->owner==(uintptr_t)pool && pool->used>peak->peak)peak->peak=pool->used;
    }
}
void pn_profile_end(pn_profile_span_t *s,pn_status_t status){
    if(!s->active || s->slot>=depth || workspace->peaks[s->slot].token!=s->token)return;
    // 外层结束时丢弃未配对的子项，旧令牌不可关闭复用槽。/ Retire abandoned children with their parent and reject stale tokens after reuse.
    uint64_t end=clock_port(port_ctx);depth=s->slot;s->peak_bytes=workspace->peaks[depth].peak;s->active=false;
    pn_cache_snapshot(s->pool);
    pn_profile_event_t event={.phase=s->phase,.elapsed_us=end>=s->started?end-s->started:0,.status=status,.begin_bytes=s->begin_bytes,.end_bytes=s->pool?s->pool->used:0,.peak_bytes=s->peak_bytes,.attempts=s->pool?s->pool->attempts-s->attempts:0,.pool=s->pool};emit_port(port_ctx,&event);
}
void pn_profile_jpeg(pn_pool_t *pool,pn_status_t status,const pn_profile_jpeg_t *j){
    if(!emit_port)return;
    pn_profile_event_t e={.phase="image.jpeg.summary",.pool=pool,.elapsed_us=j->total_us,.status=status,.jpeg=j};
    emit_port(port_ctx,&e);
}

#include "pn_dual_trace.h"
#if PN_DUAL_DIAG
atomic_bool pn_dual_enabled;
_Thread_local const char *pn_origin;
_Thread_local uint64_t pn_anchor;
void pn_dual_memory(pn_pool_t *p,const char *where){
    if(!pn_dual_enabled || !p)return;
    pn_cache_snapshot(p);
    printf("PNMEM %s used=%zu reserved=%zu net=%zu largest=%zu shared=%zu\n",where,p->used,p->reserved,pn_pool_available(p),pn_pool_largest(p),p->cache_limit);
    for(unsigned i=0;i<PN_CACHE_COUNT;i++)printf("PNCLASS %u %zu/%zu denied=%zu evicted=%zu\n",i,p->cache_stats[i].bytes,p->cache_caps[i],p->cache_stats[i].denied,p->cache_stats[i].evictions);
}
#endif
