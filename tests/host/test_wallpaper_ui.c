/* 壁纸设置页：列表/预览/调整/应用/重开/失败路径。/ Wallpaper settings: list/preview/adjust/apply/reopen/failure paths. */
#define _POSIX_C_SOURCE 200809L
#include "pn_wallpaper_ui.h"
#include "pn_orientation.h"
#include "device_async.h"
#include "pn_tap.h"
#include <sys/stat.h>
#include <unistd.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int presents;static const char *capture;
static pn_status_t present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    (void)ctx;(void)profile;presents++;
    if(capture){FILE *f=fopen(capture,"wb");assert(f);fprintf(f,"P5\n%d %d\n15\n",frame->width,frame->height);for(int y=0;y<frame->height;y++)for(int x=0;x<frame->width;x++)fputc(pn_frame_get(frame,x,y),f);assert(!fclose(f));}
    return PN_OK;
}
static pn_status_t fail_present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){(void)ctx;(void)frame;(void)profile;return PN_IO;}
typedef struct {pn_wallpaper_ui_t *ui;pn_status_t failure;bool first;} busy_probe_t;
// 等待帧期间重复点击无效；取消回执不得开始保存。/ Repeated taps during the busy frame are ignored; a cancelled receipt must never start saving.
static pn_status_t busy_probe(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    busy_probe_t *p=ctx;
    if(!p->first){p->first=true;assert(pn_wallpaper_ui_hit(p->ui,600,1160)==-1);assert(pn_wallpaper_ui_event(p->ui,PN_WUI_APPLY,present,NULL)==PN_BUSY);return p->failure;}
    return present(NULL,frame,profile);
}
// 在等待帧或结果帧回执前注入完整点击，不靠等待或重试。/ Inject one complete tap before the loading or result receipt without sleeps or retries.
typedef struct {pn_device_async_t port;int frame,inject;bool cancel_result;} crop_probe_t;
static pn_status_t crop_present(void *ctx,const pn_frame_t *frame,pn_refresh_t profile){
    crop_probe_t *probe=ctx;
    if(++probe->frame==probe->inject){
        for(int i=0;i<4;i++){
            pn_device_input_event_t sample={.kind=PN_DASYNC_TOUCH,.valid=true,.count=i<2,.x=70,.y=pn_ui_landscape()?40:90};
            pn_async_event_t event={.bytes=sizeof sample,.view=atomic_load(&probe->port.input.view)};
            memcpy(event.payload,&sample,sizeof sample);
            assert(pn_async_send(&probe->port.input,&event)==PN_OK);
        }
    }
    if(probe->cancel_result && probe->frame==2)return PN_CANCELLED;
    return pn_device_async_present(&probe->port,frame,profile);
}
static void crop_cancel(pn_wallpaper_ui_t *ui,int command,int inject,bool cancel_result){
    crop_probe_t probe={.inject=inject,.cancel_result=cancel_result};
    pn_device_async_start(&probe.port,NULL,present,NULL,NULL);
    pn_device_async_view(&probe.port,PN_DASYNC_PREVIEW,false,0);
    assert(pn_wallpaper_ui_event(ui,command,crop_present,&probe)==(cancel_result?PN_CANCELLED:PN_OK) && probe.frame==2);
    assert(ui->presented!=cancel_result && probe.port.revision==(cancel_result?1u:2u));
    pn_device_async_view(&probe.port,PN_DASYNC_PREVIEW,false,0);
    pn_tap_t tap={0};int selected=-1;
    for(int i=0;i<4;i++){
        pn_device_input_event_t sample;
        assert(pn_device_async_take(&probe.port,&sample)==PN_OK);
        int hit=pn_wallpaper_ui_hit(ui,sample.x,sample.y);
        assert(pn_tap_feed(&tap,sample.count,hit,sample.valid,&selected)==(i==3));
    }
    assert(selected==PN_WUI_CANCEL && pn_wallpaper_ui_event(ui,selected,present,NULL)==PN_OK);
    assert(ui->active && ui->presented && ui->screen==PN_WUI_LIST);
}
int main(int argc,char **argv){
    assert(argc==4);const char *images=argv[1],*state=argv[2];char path[600],a[600],b[600];snprintf(a,sizeof a,"%s/lock.a",state);snprintf(b,sizeof b,"%s/lock.b",state);
    pn_pool_t pool;assert(!pn_pool_init(&pool,6u*1024u*1024u,NULL,NULL,NULL));
    pn_media_t sd,internal;pn_media_init(&sd);pn_media_init(&internal);assert(pn_media_attach(&sd,1)==PN_OK && pn_media_attach(&internal,2)==PN_OK);
    pn_wallpaper_store_t store;assert(pn_wallpaper_store_init(&store,&internal,a,b)==PN_OK);
    pn_wallpaper_ui_t ui={0};
    /* 打开：无记录显示系统默认，三张候选（含伪图片）。/ Open: no record shows the default; three candidates including a fake image. */
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,&store,present,NULL)==PN_OK && ui.active && ui.presented && ui.screen==PN_WUI_LIST);
    pn_lock_selection_t cur;assert(pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_DEFAULT);
    assert(pn_wallpaper_ui_hit(&ui,100,440)==PN_WUI_ROW && pn_wallpaper_ui_hit(&ui,400,440)==PN_WUI_ROW+1 && pn_wallpaper_ui_hit(&ui,500,440)==PN_WUI_ROW+2 && pn_wallpaper_ui_hit(&ui,100,750)==-1 && pn_wallpaper_ui_hit(&ui,235,500)==-1);
    assert(pn_wallpaper_ui_hit(&ui,100,240)==PN_WUI_WALLPAPER && pn_wallpaper_ui_hit(&ui,330,240)==PN_WUI_MASK && pn_wallpaper_ui_hit(&ui,100,320)==PN_WUI_DEFAULT && pn_wallpaper_ui_hit(&ui,500,320)==PN_WUI_ROTATION && pn_wallpaper_ui_hit(&ui,600,240)==PN_WUI_BOOKMARK && pn_wallpaper_ui_hit(&ui,100,60)==PN_WUI_BACK && pn_wallpaper_ui_hit(&ui,100,1120)==-1 && pn_wallpaper_ui_hit(&ui,600,1120)==-1);
    // 缩略图完整验证后统一呈现；空闲重画不再解码，关闭中途任务释放租约。/ Present thumbnails only after full validation; idle redraw never decodes again and closing a job releases its lease.
    char list_capture[600];snprintf(list_capture,sizeof list_capture,"%s-list.pgm",argv[3]);capture=list_capture;
    int was=presents;pn_status_t tick=PN_BUSY;unsigned ticks=0;
    while(tick==PN_BUSY && ticks++<10000)tick=pn_wallpaper_ui_tick(&ui,present,NULL);
    assert(tick==PN_OK && presents==was+1 && ticks>3 && pn_wallpaper_ui_tick(&ui,present,NULL)==PN_EMPTY);capture=NULL;
    pn_media_lease_t free_sd;assert(pn_media_acquire(&sd,PN_MEDIA_WRITE,&free_sd)==PN_OK);assert(pn_media_release(&sd,&free_sd)==PN_OK);
    /* 伪图片停留列表并提示，不改记录。/ A fake image stays on the list with a message and no record change. */
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_ROW+0,present,NULL)!=PN_OK && ui.screen==PN_WUI_LIST);
    FILE *none=fopen(a,"rb");assert(!none);
    /* 真图片：预览→铺满→右移→旋转→应用。/ Real image: preview → cover → shift right → rotate → apply. */
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_WALLPAPER,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_ROW+1,present,NULL)==PN_OK && ui.screen==PN_WUI_PREVIEW);
    assert(pn_wallpaper_ui_hit(&ui,100,800)==PN_WUI_FIT && pn_wallpaper_ui_hit(&ui,100,855)==-1 && pn_wallpaper_ui_hit(&ui,100,60)==PN_WUI_CANCEL && pn_wallpaper_ui_hit(&ui,600,60)==-1 && pn_wallpaper_ui_hit(&ui,600,1160)==PN_WUI_APPLY);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_LEFT,present,NULL)==PN_EMPTY);
    crop_cancel(&ui,PN_WUI_FIT,1,false);
    // 换图后结果帧被取消，仍须消费本次返回且不沿用前图。/ A cancelled result for another image still consumes its own Back.
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_ROW+2,present,NULL)==PN_OK);
    crop_cancel(&ui,PN_WUI_FIT,2,true);
    assert(!fopen(a,"rb") && !fopen(b,"rb"));
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_ROW+1,present,NULL)==PN_OK);
    busy_probe_t cancelled_preview={.ui=&ui,.failure=PN_CANCELLED};assert(pn_wallpaper_ui_event(&ui,PN_WUI_FIT,busy_probe,&cancelled_preview)==PN_CANCELLED && ui.screen==PN_WUI_PREVIEW && ui.presented && pn_wallpaper_ui_hit(&ui,500,900)==-1);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_FIT,present,NULL)==PN_OK && pn_wallpaper_ui_hit(&ui,500,900)==PN_WUI_RIGHT);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_RIGHT,present,NULL)==PN_OK && pn_wallpaper_ui_event(&ui,PN_WUI_ROTATE,present,NULL)==PN_OK);
    for(int i=0;i<4;i++)(void)pn_wallpaper_ui_event(&ui,PN_WUI_RIGHT,present,NULL);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_RIGHT,present,NULL)==PN_EMPTY);
    capture=argv[3];assert(pn_wallpaper_ui_present(&ui,present,NULL)==PN_OK);capture=NULL;
    for(unsigned i=0;i<2;i++){busy_probe_t probe={.ui=&ui,.failure=i?PN_CANCELLED:PN_IO};
        assert(pn_wallpaper_ui_event(&ui,PN_WUI_APPLY,busy_probe,&probe)==probe.failure && probe.first && ui.presented && ui.screen==PN_WUI_PREVIEW);
        assert(pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_DEFAULT);FILE *unwritten=fopen(a,"rb");assert(!unwritten);}
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_APPLY,present,NULL)==PN_OK && ui.last==PN_OK && ui.screen==PN_WUI_LIST);
    assert(pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_CUSTOM && cur.transform.fit==PN_WALLPAPER_COVER && cur.transform.shift==PN_WALLPAPER_SHIFT_MAX && cur.transform.rotation==1 && !cur.hint && strstr(cur.source,"b-photo.png") && cur.sequence==1);
    /* 记录可独立读回且位图有内容。/ The record reads back independently with bitmap content. */
    pn_media_lease_t lease;assert(pn_media_acquire(&internal,PN_MEDIA_READ,&lease)==PN_OK);uint8_t *px=malloc(PN_WALLPAPER_BYTES);pn_frame_t f;assert(px && pn_frame_bind(&f,px,PN_WALLPAPER_BYTES,684,1216));
    pn_lock_selection_t rec;assert(pn_wallpaper_load(&store,&lease,&rec,&f)==PN_OK && rec.mode==PN_LOCK_CUSTOM);unsigned dark=0;for(int y=0;y<1216;y+=8)for(int x=0;x<684;x+=8)dark+=pn_frame_get(&f,x,y)<8;assert(dark>0);
    assert(pn_media_release(&internal,&lease)==PN_OK);
    /* 取消预览不改记录。/ Cancelling a preview keeps the record. */
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_BOOKMARK,present,NULL)==PN_OK && ui.screen==PN_WUI_PREVIEW && pn_wallpaper_ui_hit(&ui,100,700)==-1);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_CANCEL,present,NULL)==PN_OK && pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_CUSTOM);
    /* 他人持有内部WRITE：一键重置失败，保留原锁屏和列表。/ Another WRITE holder: reset fails, retaining the old lock and list. */
    pn_media_lease_t writer;assert(pn_media_acquire(&internal,PN_MEDIA_WRITE,&writer)==PN_OK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_DEFAULT,present,NULL)==PN_BUSY && ui.last==PN_BUSY && ui.screen==PN_WUI_LIST);assert(pn_media_release(&internal,&writer)==PN_OK);
    assert(pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_CUSTOM);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_DEFAULT,present,NULL)==PN_OK && pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_DEFAULT && cur.sequence==2);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_BACK,present,NULL)==PN_OK && !ui.active);pn_wallpaper_ui_close(&ui);pn_wallpaper_ui_close(&ui);assert(!pool.used && !pool.live);
    /* 重开选中已保存图片时继承参数。/ Reopening and choosing the saved image inherits its parameters. */
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,&store,present,NULL)==PN_OK && pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_DEFAULT);pn_wallpaper_ui_close(&ui);
    // 预览后替换源文件必须拒绝提交，原记录不变。 / Replacing a source after preview must reject apply and retain the original selection.
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,&store,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_ROW+1,present,NULL)==PN_OK);
    snprintf(path,sizeof path,"%s/b-photo.png",images);struct stat original;assert(!stat(path,&original));FILE *changed=fopen(path,"ab");assert(changed && fputc(0,changed)!=EOF && !fclose(changed));
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_APPLY,present,NULL)==PN_STALE_MEDIA && ui.screen==PN_WUI_PREVIEW);
    assert(pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_DEFAULT);assert(!truncate(path,original.st_size));pn_wallpaper_ui_close(&ui);
    /* 无内部分区：可预览，应用UNSUPPORTED。/ No internal partition: previews work, apply returns UNSUPPORTED. */
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,NULL,present,NULL)==PN_OK && !pn_wallpaper_ui_current(&ui,&cur));
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_ROW+2,present,NULL)==PN_OK && pn_wallpaper_ui_event(&ui,PN_WUI_APPLY,present,NULL)==PN_UNSUPPORTED && ui.screen==PN_WUI_PREVIEW);pn_wallpaper_ui_close(&ui);
    /* 目录不存在：空列表仍可选内置模式。/ Missing directory: empty list, built-in modes still available. */
    snprintf(path,sizeof path,"%s/absent",images);assert(pn_wallpaper_ui_open(&ui,&pool,&sd,path,&store,present,NULL)==PN_OK && pn_wallpaper_ui_hit(&ui,100,500)==-1);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_DEFAULT,present,NULL)==PN_OK && pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_DEFAULT);pn_wallpaper_ui_close(&ui);
    /* 移除旧入口；PNG遮罩独立存储在 mask.a/b，应用遮罩不覆盖锁屏壁纸，重开继承参数并可单独关闭。
     * Removed legacy entries; PNG mask lives in mask.a/b independently of the lock wallpaper, preserving wallpaper on apply/reopen and supporting independent disable. */
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,&store,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_SIMPLE,present,NULL)==PN_EMPTY && pn_wallpaper_ui_event(&ui,PN_WUI_BOOK,present,NULL)==PN_EMPTY);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_WALLPAPER,present,NULL)==PN_OK && pn_wallpaper_ui_event(&ui,PN_WUI_ROW+1,present,NULL)==PN_OK && pn_wallpaper_ui_event(&ui,PN_WUI_APPLY,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_CUSTOM);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_MASK,present,NULL)==PN_OK && ui.screen==PN_WUI_LIST);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_ROW+1,present,NULL)==PN_OK && pn_wallpaper_ui_hit(&ui,100,1080)==-1);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_APPLY,present,NULL)==PN_OK);
    pn_lock_selection_t mcur;
    assert(pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_CUSTOM && pn_wallpaper_ui_mask(&ui,&mcur) && mcur.mode==PN_LOCK_MASK);
    char cached[1200];snprintf(cached,sizeof cached,"%s/" PN_WALLPAPER_MASK_CACHE,argv[2]);FILE *cache=fopen(cached,"rb");assert(cache);fclose(cache);
    pn_wallpaper_ui_close(&ui);
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,&store,present,NULL)==PN_OK && pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_CUSTOM && pn_wallpaper_ui_mask(&ui,&mcur) && mcur.mode==PN_LOCK_MASK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_MASK,present,NULL)==PN_OK && pn_wallpaper_ui_event(&ui,PN_WUI_ROW+1,present,NULL)==PN_OK && pn_wallpaper_ui_event(&ui,PN_WUI_CANCEL,present,NULL)==PN_OK && pn_wallpaper_ui_mask(&ui,&mcur) && mcur.mode==PN_LOCK_MASK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_DEFAULT,present,NULL)==PN_OK && pn_wallpaper_ui_mask(&ui,&mcur) && mcur.mode==PN_LOCK_DEFAULT && pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_CUSTOM);pn_wallpaper_ui_close(&ui);
    /* 新模式应用/重开/取消，仍使用原A/B事务。/ Apply, reopen and cancel the new mode through the existing A/B transaction. */
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,&store,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_BOOKMARK,present,NULL)==PN_OK && ui.screen==PN_WUI_PREVIEW);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_APPLY,present,NULL)==PN_OK && pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_BOOKMARK);pn_wallpaper_ui_close(&ui);
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,&store,present,NULL)==PN_OK && pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_BOOKMARK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_BOOKMARK,present,NULL)==PN_OK && pn_wallpaper_ui_event(&ui,PN_WUI_CANCEL,present,NULL)==PN_OK && pn_wallpaper_ui_current(&ui,&cur) && cur.mode==PN_LOCK_BOOKMARK);pn_wallpaper_ui_close(&ui);
    // 解码中关闭释放READ租约；换类型/换页不提交任何暂定像素。/ Closing during decode releases READ leases; type/page changes never commit provisional pixels.
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,&store,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_WALLPAPER,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_tick(&ui,present,NULL)==PN_BUSY);
    assert(pn_wallpaper_ui_tick(&ui,present,NULL)==PN_BUSY);
    assert(pn_media_acquire(&sd,PN_MEDIA_WRITE,&free_sd)==PN_BUSY);pn_wallpaper_ui_close(&ui);
    assert(pn_media_acquire(&sd,PN_MEDIA_WRITE,&free_sd)==PN_OK && pn_media_release(&sd,&free_sd)==PN_OK);
    /* 呈现失败不标记presented。/ A failed presentation leaves presented false. */
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,&store,fail_present,NULL)==PN_OK && !ui.presented);assert(pn_wallpaper_ui_present(&ui,present,NULL)==PN_OK && ui.presented);pn_wallpaper_ui_close(&ui);
    /* V2 锁屏与唤醒双页签模式（Tab 1 壁纸与遮罩）：验证页签命中、切换请求、预览返回保持双页签与全屏热区互不重叠。
     * V2 Lock & Wake tabbed mode (Tab 1 Wallpaper & Mask): verify tabs, switch request, preview return retention, and disjoint hit scan. */
    assert(pn_wallpaper_ui_open_tabbed(&ui,&pool,&sd,images,&store,true,present,NULL,NULL)==PN_OK && ui.active && ui.presented && ui.screen==PN_WUI_LIST);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_WALLPAPER,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_hit(&ui,186,162)==PN_WUI_TAB_LOCK && pn_wallpaper_ui_hit(&ui,496,162)==PN_WUI_TAB_WALLPAPER);
    {
        static const int wui_cmds[]={
            PN_WUI_BACK,PN_WUI_TAB_LOCK,PN_WUI_TAB_WALLPAPER,
            PN_WUI_WALLPAPER,PN_WUI_MASK,PN_WUI_BOOKMARK,
            PN_WUI_DEFAULT,PN_WUI_ROTATION,
            PN_WUI_ROW,PN_WUI_ROW+1,PN_WUI_ROW+2,
        };
        enum { NW=(int)(sizeof wui_cmds/sizeof wui_cmds[0]) };
        int mx0[NW],mx1[NW],my0[NW],my1[NW];
        for(int i=0;i<NW;i++){mx0[i]=9999;mx1[i]=-1;my0[i]=9999;my1[i]=-1;}
        for(int y=0;y<1216;y+=2)for(int x=0;x<684;x+=2){
            int h=pn_wallpaper_ui_hit(&ui,x,y);if(h<0)continue;
            int found=-1;for(int i=0;i<NW;i++)if(wui_cmds[i]==h){found=i;break;}
            assert(found>=0);
            if(x<mx0[found])mx0[found]=x;
            if(x>mx1[found])mx1[found]=x;
            if(y<my0[found])my0[found]=y;
            if(y>my1[found])my1[found]=y;
        }
        for(int i=0;i<NW;i++){
            assert(mx0[i]>=0 && mx1[i]<684 && my0[i]>=0 && my1[i]<1216);
            assert(mx1[i]-mx0[i]+2>=36 && my1[i]-my0[i]+2>=36);
            if(wui_cmds[i]==PN_WUI_TAB_LOCK || wui_cmds[i]==PN_WUI_TAB_WALLPAPER)assert(my1[i]-my0[i]+2>=72);
        }
        for(int i=0;i<NW;i++)for(int j=i+1;j<NW;j++)assert(mx1[i]<mx0[j]||mx1[j]<mx0[i]||my1[i]<my0[j]||my1[j]<my0[i]);
    }
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_TAB_WALLPAPER,present,NULL)==PN_OK && ui.request==0);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_ROW+1,present,NULL)==PN_OK && ui.screen==PN_WUI_PREVIEW);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_CANCEL,present,NULL)==PN_OK && ui.screen==PN_WUI_LIST && pn_wallpaper_ui_hit(&ui,186,162)==PN_WUI_TAB_LOCK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_TAB_LOCK,present,NULL)==PN_OK && ui.request==PN_WUI_TAB_LOCK && !ui.active);
    pn_wallpaper_ui_close(&ui);
    // 旧遮罩先由两个方向继承；本方向提交和取消都不改变另一侧。/ Both directions inherit the legacy mask until independently applied; cancelling changes neither.
    pn_wallpaper_store_t old_masks;
    pn_lock_selection_t old_mask={.mode=PN_LOCK_MASK,.transform={PN_WALLPAPER_COVER,1,2}};
    snprintf(old_mask.source,sizeof old_mask.source,"%s/b-photo.png",images);
    assert(pn_wallpaper_mask_store_init(&store,&old_masks)==PN_OK);
    assert(pn_media_acquire(&internal,PN_MEDIA_WRITE,&lease)==PN_OK);
    assert(pn_wallpaper_save(&old_masks,&lease,&old_mask,NULL)==PN_OK);
    assert(pn_media_release(&internal,&lease)==PN_OK);
    for(int hand=0;hand<2;hand++){
        pn_ui_set_orientation(hand?PN_ORIENT_LANDSCAPE_L:PN_ORIENT_LANDSCAPE_R);
        assert(pn_wallpaper_ui_open_tabbed(&ui,&pool,&sd,images,&store,true,present,NULL,NULL)==PN_OK);
        assert(pn_wallpaper_ui_event(&ui,PN_WUI_WALLPAPER,present,NULL)==PN_OK);
        assert(pn_wallpaper_ui_hit(&ui,32,60)==PN_WUI_BACK && pn_wallpaper_ui_hit(&ui,90,40)==-1);
        assert(pn_wallpaper_ui_hit(&ui,90,180)==PN_WUI_TAB_LOCK && pn_wallpaper_ui_hit(&ui,90,250)==PN_WUI_TAB_WALLPAPER);
        assert(pn_wallpaper_ui_hit(&ui,90,220)==-1 && pn_wallpaper_ui_hit(&ui,90,360)==-1);
        assert(pn_wallpaper_ui_hit(&ui,292,146)==PN_WUI_WALLPAPER && pn_wallpaper_ui_hit(&ui,428,146)==PN_WUI_MASK);
        assert(pn_wallpaper_ui_hit(&ui,416,146)==-1 && pn_wallpaper_ui_hit(&ui,430,340)==-1);
        assert(pn_wallpaper_ui_hit(&ui,292,340)==PN_WUI_ROW && pn_wallpaper_ui_hit(&ui,442,340)==PN_WUI_ROW+1);
        assert(pn_wallpaper_ui_hit(&ui,320,610)==-1 && pn_wallpaper_ui_hit(&ui,1100,610)==-1);
        pn_wallpaper_ui_close(&ui);
    }
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_R);
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,&store,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_mask(&ui,&mcur) && mcur.transform.rotation==1 && mcur.transform.shift==2);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_MASK,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_ROW+1,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_CONTAIN,present,NULL)==PN_OK);
    crop_cancel(&ui,PN_WUI_COVER,2,false);
    assert(pn_wallpaper_ui_mask(&ui,&mcur) && mcur.transform.rotation==1 && mcur.transform.shift==2);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_ROW+1,present,NULL)==PN_OK);
    // 旧顶栏、按钮间隔和隐藏偏移都不能提交。/ Former header, spacing and hidden offsets must not submit.
    assert(pn_wallpaper_ui_hit(&ui,848,44)==-1 && pn_wallpaper_ui_hit(&ui,800,500)==-1);
    assert(pn_wallpaper_ui_hit(&ui,672,548)==PN_WUI_APPLY && pn_wallpaper_ui_hit(&ui,1183,623)==PN_WUI_APPLY);
    assert(pn_wallpaper_ui_hit(&ui,671,548)==-1 && pn_wallpaper_ui_hit(&ui,1184,623)==-1 && pn_wallpaper_ui_hit(&ui,800,624)==-1);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_CONTAIN,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_hit(&ui,850,330)==-1 && pn_wallpaper_ui_hit(&ui,930,585)==PN_WUI_APPLY);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_COVER,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_hit(&ui,850,330)==PN_WUI_LEFT && pn_wallpaper_ui_hit(&ui,930,585)==PN_WUI_APPLY);
    for(int angle=0;angle<4;angle++){
        int command=pn_wallpaper_ui_hit(&ui,820+angle*95,209);
        assert(command==PN_WUI_ANGLE+angle && pn_wallpaper_ui_event(&ui,command,present,NULL)==PN_OK);
    }
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_CANCEL,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_mask(&ui,&mcur) && mcur.transform.rotation==1 && mcur.transform.shift==2);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_ROW+1,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_ANGLE+2,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_APPLY,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_mask(&ui,&mcur) && mcur.transform.rotation==2 && mcur.transform.shift==0);
    pn_wallpaper_ui_close(&ui);
    pn_ui_set_orientation(PN_ORIENT_LANDSCAPE_L);
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,&store,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_mask(&ui,&mcur) && mcur.mode==PN_LOCK_MASK && mcur.transform.rotation==2);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_BOOKMARK,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_hit(&ui,848,44)==-1 && pn_wallpaper_ui_hit(&ui,930,585)==PN_WUI_APPLY && pn_wallpaper_ui_hit(&ui,900,420)==-1);
    assert(pn_wallpaper_ui_event(&ui,PN_WUI_CANCEL,present,NULL)==PN_OK);
    pn_wallpaper_ui_close(&ui);
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    assert(pn_wallpaper_ui_open(&ui,&pool,&sd,images,&store,present,NULL)==PN_OK);
    assert(pn_wallpaper_ui_mask(&ui,&mcur) && mcur.mode==PN_LOCK_DEFAULT);
    pn_wallpaper_ui_close(&ui);
    /* 打开时每个分配点失败都完全回收。/ Every allocation failure while opening fully recovers. */
    pn_pool_t probe;assert(!pn_pool_init(&probe,6u*1024u*1024u,NULL,NULL,NULL));assert(pn_wallpaper_ui_open(&ui,&probe,&sd,images,&store,present,NULL)==PN_OK);size_t attempts=probe.attempts;pn_wallpaper_ui_close(&ui);
    for(size_t fail=1;fail<=attempts;fail++){assert(!pn_pool_init(&probe,6u*1024u*1024u,NULL,NULL,NULL));probe.fail_at=fail;pn_status_t s=pn_wallpaper_ui_open(&ui,&probe,&sd,images,&store,present,NULL);if(s==PN_OK)pn_wallpaper_ui_close(&ui);else assert(!ui.impl);assert(!probe.used && !probe.live);}
    // 旧开关记录升级，横竖及两种类别的角度互不覆盖。/ Migrate old flags without coupling orientations or image types.
    {
        pn_media_lease_t rw={0};pn_journal_files_t files;pn_journal_io_t io;
        snprintf(a,sizeof a,"%s/rotation.a",state);snprintf(b,sizeof b,"%s/rotation.b",state);
        assert(pn_media_acquire(&internal,PN_MEDIA_WRITE,&rw)==PN_OK);
        assert(pn_journal_files_init(&files,&internal,&rw,a,b,&io)==PN_OK);
        const uint8_t old[]={'P','N','W','R',1,3};
        assert(pn_journal_save(&io,old,sizeof old)==PN_OK);
        pn_wallpaper_rotation_t r;
        assert(pn_wallpaper_rotation_load(&store,&rw,&r)==PN_OK && r.flags==3 && !r.angles);
        // 旧候选的角度在分离日志前仍可读取。/ Read candidate angles before splitting the journal.
        const uint8_t candidate[]={'P','N','W','R',2,3,12};
        assert(!pn_journal_save(&io,candidate,sizeof candidate));
        assert(!pn_wallpaper_rotation_load(&store,&rw,&r) && r.flags==3 && r.angles==12);
        assert(pn_media_release(&internal,&rw)==PN_OK);
        for(int k=0;k<4;k++)assert(pn_wallpaper_rotation_change(&store,(k&1)?2:1,k>=2,k,&r)==PN_OK);
        assert(pn_wallpaper_rotation_change(&store,2,false,-1,&r)==PN_OK && r.flags==1);
        assert(pn_wallpaper_rotation_change(&store,1,true,4,&r)==PN_INVALID);
        assert(pn_media_acquire(&internal,PN_MEDIA_READ,&rw)==PN_OK);
        assert(pn_wallpaper_rotation_load(&store,&rw,&r)==PN_OK && r.flags==1);
        for(int k=0;k<4;k++)assert(pn_wallpaper_rotation_angle(r,k>=2,(k&1)!=0)==k);
        // 先绑定新读租约，再检查原版日志。/ Rebind to the new read lease before checking the stock journal.
        assert(!pn_journal_files_init(&files,&internal,&rw,a,b,&io));
        pn_record_t record;
        assert(!pn_journal_load(&io,&record) && record.size==6 && record.payload[4]==1 && record.payload[5]==1);
        assert(pn_media_release(&internal,&rw)==PN_OK);
    }
    free(px);assert(!pool.used && !pool.live);printf("wallpaper ui ok presents=%d attempts=%zu\n",presents,attempts);return 0;
}
