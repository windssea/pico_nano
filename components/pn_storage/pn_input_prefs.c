/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：PNIP v1/v2/v3载荷：魔数、版本、标志，共6字节；v3仅用于翻页样式3（水波纹），旧固件读到会退回默认。
 * English: PNIP v1/v2/v3 payload: magic, version and flags, six bytes total; v3 is used only for turn style 3 (ripple), which older firmware reads as defaults.
 */
#include "pn_input_prefs.h"
#include "pn_layout_profiles.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
pn_status_t pn_input_prefs_files(pn_journal_files_t *files,pn_media_t *media,const pn_media_lease_t *lease,const char *root,pn_journal_io_t *io){
    if(!root || !*root)return PN_INVALID;
    char a[PN_JOURNAL_PATH_MAX],b[PN_JOURNAL_PATH_MAX];int n=snprintf(a,sizeof a,"%s/input.a",root);
    if(n<0 || (size_t)n>=sizeof a)return PN_LIMIT;
    n=snprintf(b,sizeof b,"%s/input.b",root);
    if(n<0 || (size_t)n>=sizeof b)return PN_LIMIT;
    return pn_journal_files_init(files,media,lease,a,b,io);
}
pn_status_t pn_input_prefs_load(const pn_journal_io_t *io,uint8_t *flags){
    if(!io || !flags)return PN_INVALID;
    pn_record_t record;pn_status_t status=pn_journal_load(io,&record);
    if(status!=PN_OK)return status;
    if(record.size!=6 || memcmp(record.payload,"PNIP",4))return PN_CORRUPT;
    if(record.payload[4]<1 || record.payload[4]>3)return PN_UNSUPPORTED;
    bool ripple=(record.payload[5]&PN_INPUT_TURN_MASK)==PN_INPUT_TURN_MASK;
    if((record.payload[4]==1 && (record.payload[5]&~PN_INPUT_FLAGS_ALL)) || ripple!=(record.payload[4]==3))return PN_UNSUPPORTED;
    *flags=record.payload[5];return PN_OK;
}
pn_status_t pn_input_prefs_save(const pn_journal_io_t *io,uint8_t flags){
    if(!io)return PN_INVALID;
    uint8_t version=(flags&PN_INPUT_TURN_MASK)==PN_INPUT_TURN_MASK?3:2;
    uint8_t payload[6]={'P','N','I','P',version,flags};return pn_journal_save(io,payload,sizeof payload);
}

pn_status_t pn_index_prefs_files(pn_journal_files_t *files,pn_media_t *media,const pn_media_lease_t *lease,const char *root,pn_journal_io_t *io){
    if(!root || !*root)return PN_INVALID;
    char a[PN_JOURNAL_PATH_MAX],b[PN_JOURNAL_PATH_MAX];int n=snprintf(a,sizeof a,"%s/indexing.a",root),m=snprintf(b,sizeof b,"%s/indexing.b",root);
    if(n<0 || m<0 || (size_t)n>=sizeof a || (size_t)m>=sizeof b)return PN_LIMIT;
    return pn_journal_files_init(files,media,lease,a,b,io);
}
pn_status_t pn_index_prefs_load(const pn_journal_io_t *io,bool *wait){
    if(!io || !wait)return PN_INVALID;
    pn_record_t r;pn_status_t s=pn_journal_load(io,&r);if(s!=PN_OK)return s;
    if(r.size!=6 || memcmp(r.payload,"PNIX",4))return PN_CORRUPT;
    if(r.payload[4]!=1)return PN_UNSUPPORTED;
    if(r.payload[5]>1)return PN_CORRUPT;
    *wait=r.payload[5]!=0;return PN_OK;
}
pn_status_t pn_index_prefs_save(const pn_journal_io_t *io,bool wait){
    bool previous;pn_status_t s=pn_index_prefs_load(io,&previous);if(s!=PN_OK && s!=PN_EMPTY)return s;
    const uint8_t payload[6]={'P','N','I','X',1,wait?1:0};return pn_journal_save(io,payload,sizeof payload);
}

pn_status_t pn_turn_dir_prefs_files(pn_journal_files_t *files,pn_media_t *media,const pn_media_lease_t *lease,const char *root,pn_journal_io_t *io){
    if(!root || !*root)return PN_INVALID;
    char a[PN_JOURNAL_PATH_MAX],b[PN_JOURNAL_PATH_MAX];int n=snprintf(a,sizeof a,"%s/turn_dir.a",root),m=snprintf(b,sizeof b,"%s/turn_dir.b",root);
    if(n<0 || m<0 || (size_t)n>=sizeof a || (size_t)m>=sizeof b)return PN_LIMIT;
    return pn_journal_files_init(files,media,lease,a,b,io);
}
pn_status_t pn_turn_dir_prefs_load(const pn_journal_io_t *io,bool *vertical){
    if(!io || !vertical)return PN_INVALID;
    pn_record_t r;pn_status_t s=pn_journal_load(io,&r);if(s!=PN_OK)return s;
    if(r.size!=6 || memcmp(r.payload,"PNTD",4))return PN_CORRUPT;
    if(r.payload[4]!=1)return PN_UNSUPPORTED;
    if(r.payload[5]>1)return PN_CORRUPT;
    *vertical=r.payload[5]!=0;return PN_OK;
}
pn_status_t pn_turn_dir_prefs_save(const pn_journal_io_t *io,bool vertical){
    bool previous;pn_status_t s=pn_turn_dir_prefs_load(io,&previous);if(s!=PN_OK && s!=PN_EMPTY)return s;
    const uint8_t payload[6]={'P','N','T','D',1,vertical?1:0};return pn_journal_save(io,payload,sizeof payload);
}

pn_status_t pn_auto_lock_prefs_files(pn_journal_files_t *files,pn_media_t *media,const pn_media_lease_t *lease,const char *root,pn_journal_io_t *io){
    if(!root || !*root)return PN_INVALID;
    char a[PN_JOURNAL_PATH_MAX],b[PN_JOURNAL_PATH_MAX];int n=snprintf(a,sizeof a,"%s/auto_lock.a",root),m=snprintf(b,sizeof b,"%s/auto_lock.b",root);
    if(n<0 || m<0 || (size_t)n>=sizeof a || (size_t)m>=sizeof b)return PN_LIMIT;
    return pn_journal_files_init(files,media,lease,a,b,io);
}
pn_status_t pn_auto_lock_prefs_load(const pn_journal_io_t *io,uint16_t *minutes){
    if(!io || !minutes)return PN_INVALID;
    pn_record_t r;pn_status_t s=pn_journal_load(io,&r);if(s!=PN_OK)return s;
    if(r.size!=8 || memcmp(r.payload,"PNAL",4))return PN_CORRUPT;
    if(r.payload[4]!=1 || r.payload[5]!=0)return PN_UNSUPPORTED;
    uint16_t val=(uint16_t)((uint16_t)r.payload[6] | ((uint16_t)r.payload[7]<<8));
    if(val>PN_AUTO_LOCK_MAX_MIN)return PN_CORRUPT;
    *minutes=val;return PN_OK;
}
pn_status_t pn_auto_lock_prefs_save(const pn_journal_io_t *io,uint16_t minutes){
    if(!io || minutes>PN_AUTO_LOCK_MAX_MIN)return PN_INVALID;
    uint16_t previous=PN_AUTO_LOCK_DEFAULT_MIN;
    pn_status_t s=pn_auto_lock_prefs_load(io,&previous);
    if(s!=PN_OK && s!=PN_EMPTY)return s;
    const uint8_t payload[8]={'P','N','A','L',1,0,(uint8_t)(minutes&0xffu),(uint8_t)(minutes>>8)};
    return pn_journal_save(io,payload,sizeof payload);
}

enum { LEGACY_SBAR_FONT_SMALL=18, LEGACY_SBAR_MARGIN_MAX=24, V3_SBAR_MARGIN_MAX=200 };

static pn_status_bar_prefs_t global_sbar={
    .enabled=0,.position=PN_SBAR_POS_DUAL,.font_px=PN_SBAR_FONT_DEFAULT,.progress_bar=PN_SBAR_PROG_BOOK,.margin_px=8,.bottom_margin_px=8,
    .slots={PN_SBAR_SLOT_TIME,PN_SBAR_SLOT_NONE,PN_SBAR_SLOT_NONE,PN_SBAR_SLOT_NONE,PN_SBAR_SLOT_BATTERY},
    .bottom_slots={PN_SBAR_SLOT_CHAPTER,PN_SBAR_SLOT_NONE,PN_SBAR_SLOT_NONE,PN_SBAR_SLOT_NONE,PN_SBAR_SLOT_PROGRESS}
};
static pn_status_bar_prefs_t book_sbar;
static bool has_book_sbar=false;
static bool active_return_bar=false;
static const pn_status_bar_prefs_t *effective_sbar(void){return has_book_sbar?&book_sbar:&global_sbar;}
pn_status_bar_prefs_t pn_status_bar_prefs_default(void){
    return (pn_status_bar_prefs_t){
        .enabled=0,.position=PN_SBAR_POS_DUAL,.font_px=PN_SBAR_FONT_DEFAULT,.progress_bar=PN_SBAR_PROG_BOOK,.margin_px=8,.bottom_margin_px=8,
        .slots={PN_SBAR_SLOT_TIME,PN_SBAR_SLOT_NONE,PN_SBAR_SLOT_NONE,PN_SBAR_SLOT_NONE,PN_SBAR_SLOT_BATTERY},
        .bottom_slots={PN_SBAR_SLOT_CHAPTER,PN_SBAR_SLOT_NONE,PN_SBAR_SLOT_NONE,PN_SBAR_SLOT_NONE,PN_SBAR_SLOT_PROGRESS}
    };
}
pn_status_t pn_status_bar_prefs_validate(const pn_status_bar_prefs_t *p){
    if(!p)return PN_INVALID;
    if(p->enabled>1u || p->position>PN_SBAR_POS_DUAL || p->font_px<PN_SBAR_FONT_MIN || p->font_px>PN_SBAR_FONT_MAX ||
        p->progress_bar>PN_SBAR_PROG_OFF || p->margin_px>PN_SBAR_MARGIN_MAX || (p->margin_px&1u) ||
        p->bottom_margin_px>PN_SBAR_MARGIN_MAX || (p->bottom_margin_px&1u))return PN_INVALID;
    const int offsets[]={p->top_left_px,p->top_right_px,p->bottom_left_px,p->bottom_right_px};
    for(unsigned i=0;i<4;i++)
        if(offsets[i]<PN_SBAR_SIDE_MIN || offsets[i]>PN_SBAR_SIDE_MAX || offsets[i]%2)return PN_INVALID;
    for(unsigned i=0;i<PN_SBAR_SLOTS;i++)if(p->slots[i]>=PN_SBAR_SLOT_COUNT || p->bottom_slots[i]>=PN_SBAR_SLOT_COUNT)return PN_INVALID;
    return PN_OK;
}
pn_status_t pn_status_bar_prefs_files(pn_journal_files_t *files,pn_media_t *media,const pn_media_lease_t *lease,const char *root,pn_journal_io_t *io){
    return pn_layout_part_files(files,media,lease,root,NULL,PN_LAYOUT_BARS,io);
}
pn_status_t pn_status_bar_book_files(pn_journal_files_t *files,pn_media_t *media,const pn_media_lease_t *lease,const char *root,const pn_book_id_t *book,pn_journal_io_t *io){
    return book?pn_layout_part_files(files,media,lease,root,book,PN_LAYOUT_BARS,io):PN_INVALID;
}
pn_status_t pn_status_bar_clear_files(const pn_journal_files_t *files){
    if(!files || !files->media)return PN_INVALID;
    pn_status_t status=pn_media_validate(files->media,&files->lease);
    if(status!=PN_OK)return status;
    for(int i=0;i<2;i++){
        if(!files->paths[i][0])continue;
        if(remove(files->paths[i])!=0 && errno!=ENOENT)return PN_IO;
    }
    return PN_OK;
}
pn_status_t pn_status_bar_prefs_load(const pn_journal_io_t *io,pn_status_bar_prefs_t *prefs){
    if(!io || !prefs)return PN_INVALID;
    pn_record_t r;pn_status_t s=pn_journal_load(io,&r);if(s!=PN_OK)return s;
    if(r.size<16 || memcmp(r.payload,"PNSB",4))return PN_CORRUPT;
    uint8_t ver=r.payload[4];
    if(r.payload[5]!=0 || ver<1 || ver>7)return PN_UNSUPPORTED;
    if(r.size!=(ver==1?16u:ver==7?26u:ver==6?25u:ver==5?23u:21u))return PN_CORRUPT;
    uint8_t font_px=r.payload[8];
    // 旧档按实际绘制字号迁移。/ Migrate old choices using their actual rendered sizes.
    if(ver<3){
        if(font_px>1 || r.payload[10]>LEGACY_SBAR_MARGIN_MAX)return PN_CORRUPT;
        font_px=font_px?PN_SBAR_FONT_DEFAULT:LEGACY_SBAR_FONT_SMALL;
    }
    if(ver==3 && r.payload[10]>V3_SBAR_MARGIN_MAX)return PN_CORRUPT;
    pn_status_bar_prefs_t def=pn_status_bar_prefs_default();
    pn_status_bar_prefs_t v={
        .enabled=r.payload[6],.position=r.payload[7],.font_px=font_px,
        .progress_bar=r.payload[9],.margin_px=ver>=4?2u*r.payload[10]:r.payload[10],
        .slots={r.payload[11],r.payload[12],r.payload[13],r.payload[14],r.payload[15]},
        .bottom_slots={def.bottom_slots[0],def.bottom_slots[1],def.bottom_slots[2],def.bottom_slots[3],def.bottom_slots[4]}
    };
    // 旧记录的屏边距同时用于上下栏。/ Older records used the same edge spacing for both bars.
    v.bottom_margin_px=ver>=7?2u*r.payload[25]:v.margin_px;
    if(ver>=2)memcpy(v.bottom_slots,r.payload+16,PN_SBAR_SLOTS);
    else if(!v.enabled){v.position=PN_SBAR_POS_DUAL;}
    // 旧版共有偏移按原画面复制到上下两栏。/ Copy legacy shared offsets to both rows to preserve their appearance.
    if(ver>=5){
        v.top_left_px=(int)r.payload[21]-PN_SBAR_SIDE_BASE;
        v.top_right_px=(int)r.payload[22]-PN_SBAR_SIDE_BASE;
        v.bottom_left_px=ver>=6?(int)r.payload[23]-PN_SBAR_SIDE_BASE:v.top_left_px;
        v.bottom_right_px=ver>=6?(int)r.payload[24]-PN_SBAR_SIDE_BASE:v.top_right_px;
    }
    if(pn_status_bar_prefs_validate(&v)!=PN_OK)return PN_CORRUPT;
    *prefs=v;return PN_OK;
}
pn_status_t pn_status_bar_prefs_save(const pn_journal_io_t *io,const pn_status_bar_prefs_t *prefs){
    if(!io || pn_status_bar_prefs_validate(prefs)!=PN_OK)return PN_INVALID;
    pn_status_bar_prefs_t prev;pn_status_t s=pn_status_bar_prefs_load(io,&prev);
    if(s!=PN_OK && s!=PN_EMPTY)return s;
    // 旧固件能表达的配置继续写 v2，其余写实际像素。/ Keep v2 for settings older firmware can represent, and store pixels otherwise.
    bool split=prefs->top_left_px!=prefs->bottom_left_px || prefs->top_right_px!=prefs->bottom_right_px;
    bool sides=prefs->top_left_px || prefs->top_right_px;
    bool split_edge=prefs->margin_px!=prefs->bottom_margin_px;
    bool legacy=!split_edge && !split && !sides && prefs->margin_px<=LEGACY_SBAR_MARGIN_MAX && (prefs->font_px==LEGACY_SBAR_FONT_SMALL || prefs->font_px==PN_SBAR_FONT_DEFAULT);
    uint8_t font=legacy?(prefs->font_px==PN_SBAR_FONT_DEFAULT):prefs->font_px;
    // v4 的边距字节以 2 px 为单位，保留原插槽位置。/ v4 encodes edge spacing in 2 px units at the same offset.
    uint8_t version=split_edge?7:split?6:sides?5:legacy?2:prefs->margin_px>V3_SBAR_MARGIN_MAX?4:3;
    uint8_t margin=(uint8_t)(version>=4?prefs->margin_px/2:prefs->margin_px);
    // v6 在原上栏两字节后追加下栏的绝对留白。/ v6 appends the lower row absolute insets after the upper pair.
    const uint8_t payload[26]={'P','N','S','B',version,0,prefs->enabled,prefs->position,font,prefs->progress_bar,margin,
        prefs->slots[0],prefs->slots[1],prefs->slots[2],prefs->slots[3],prefs->slots[4],
        prefs->bottom_slots[0],prefs->bottom_slots[1],prefs->bottom_slots[2],prefs->bottom_slots[3],prefs->bottom_slots[4],
        (uint8_t)(PN_SBAR_SIDE_BASE+prefs->top_left_px),(uint8_t)(PN_SBAR_SIDE_BASE+prefs->top_right_px),
        (uint8_t)(PN_SBAR_SIDE_BASE+prefs->bottom_left_px),(uint8_t)(PN_SBAR_SIDE_BASE+prefs->bottom_right_px),
        (uint8_t)(prefs->bottom_margin_px/2)};
    return pn_journal_save(io,payload,version>=6?(size_t)version+19u:sides?23u:21u);
}
void pn_status_bar_set_active(const pn_status_bar_prefs_t *prefs){
    if(!prefs){global_sbar=pn_status_bar_prefs_default();return;}
    if(pn_status_bar_prefs_validate(prefs)==PN_OK)global_sbar=*prefs;
}
pn_status_bar_prefs_t pn_status_bar_active(void){return *effective_sbar();}
pn_status_bar_prefs_t pn_status_bar_global(void){return global_sbar;}
void pn_status_bar_set_book_override(const pn_status_bar_prefs_t *prefs){
    if(!prefs){has_book_sbar=false;return;}
    if(pn_status_bar_prefs_validate(prefs)==PN_OK){book_sbar=*prefs;has_book_sbar=true;}
}
bool pn_status_bar_has_book_override(void){return has_book_sbar;}
void pn_status_bar_set_return_bar(bool active){active_return_bar=active;}
bool pn_status_bar_return_bar(void){return active_return_bar;}
void pn_status_bar_insets(bool hide_bars,int *top_px,int *bottom_px){
    const pn_status_bar_prefs_t *eff=effective_sbar();
    int top=0,bot=0;
    if(!hide_bars){
        int text_h=pn_status_bar_text_height(eff->font_px)+4;
        int prog_h=eff->progress_bar!=PN_SBAR_PROG_OFF?6:0;
        if(!eff->enabled){top=32;bot=72;}
        else if(eff->position==PN_SBAR_POS_DUAL){
            top=(int)eff->margin_px+text_h;
            bot=(int)eff->bottom_margin_px+text_h+prog_h;
        }else if(eff->position==PN_SBAR_POS_TOP){
            top=(int)eff->margin_px+text_h+prog_h;
        }else if(eff->position==PN_SBAR_POS_BOTTOM){
            bot=(int)eff->bottom_margin_px+text_h+prog_h;
        }
    }
    // 当处于跳转/摘录预览态且当前模式无底部栏（上方单栏、关闭状态栏或隐藏上下栏）时，在屏幕底部留出独立返回条空间，避免遮挡正文。
    // When return-to-origin is active without a bottom bar (top-only, off, or hide_bars), reserve bottom height for the return strip so it never covers prose.
    if(active_return_bar && (hide_bars || (eff->enabled && (eff->position==PN_SBAR_POS_TOP || eff->position==PN_SBAR_POS_OFF)))){
        if(bot<PN_RETURN_BAR_HEIGHT)bot=PN_RETURN_BAR_HEIGHT;
    }
    if(top_px)*top_px=top;
    if(bottom_px)*bottom_px=bot;
}

pn_gesture_prefs_t pn_gesture_prefs_default(void){
    pn_gesture_prefs_t g={0};
    g.slots[PN_GSLOT_SWIPE_UP]=PN_GACT_TOC;
    g.slots[PN_GSLOT_SWIPE_DOWN]=PN_GACT_TOOLBAR;
    g.slots[PN_GSLOT_TOP_DOWN]=PN_GACT_TOOLBAR;
    g.tap_zone=PN_TAP_ZONE_LR;
    g.key_map=PN_KEY_MAP_DEFAULT;
    g.long_press_mode=PN_LP_MENU;
    g.auto_turn_sec=PN_AUTO_TURN_DEFAULT_SEC;
    g.key2_short_action=0;
    g.key2_long_action=PN_KEY2_LONG_LOCK;
    g.swipe_turn=PN_SWIPE_TURN_LR;
    g.shake_turn=0;
    g.shake_sensitivity=PN_SHAKE_SENS_MED;
    return g;
}
pn_status_t pn_gesture_prefs_validate(const pn_gesture_prefs_t *p){
    if(!p)return PN_INVALID;
    for(unsigned i=0;i<PN_GSLOT_COUNT;i++)if(p->slots[i]>=PN_GACT_COUNT)return PN_INVALID;
    if(p->tap_zone>=PN_TAP_ZONE_COUNT || p->key_map>=PN_KEY_MAP_COUNT || p->long_press_mode>=PN_LP_COUNT)return PN_INVALID;
    if(p->auto_turn_sec<PN_AUTO_TURN_MIN_SEC || p->auto_turn_sec>PN_AUTO_TURN_MAX_SEC || p->key2_short_action>4u || p->key2_long_action>=PN_KEY2_LONG_COUNT)return PN_INVALID;
    if(p->swipe_turn>=PN_SWIPE_TURN_COUNT || p->double_tap_wake>1u || p->root_ripple>1u || p->middle_hold_wake>1u || p->shake_turn>1u || p->shake_sensitivity>=PN_SHAKE_SENS_COUNT)return PN_INVALID;
    return PN_OK;
}
pn_status_t pn_gesture_prefs_files(pn_journal_files_t *files,pn_media_t *media,const pn_media_lease_t *lease,const char *root,pn_journal_io_t *io){
    if(!root || !*root)return PN_INVALID;
    char a[PN_JOURNAL_PATH_MAX],b[PN_JOURNAL_PATH_MAX];int n=snprintf(a,sizeof a,"%s/gestures.a",root),m=snprintf(b,sizeof b,"%s/gestures.b",root);
    if(n<0 || m<0 || (size_t)n>=sizeof a || (size_t)m>=sizeof b)return PN_LIMIT;
    return pn_journal_files_init(files,media,lease,a,b,io);
}
pn_status_t pn_gesture_prefs_load(const pn_journal_io_t *io,pn_gesture_prefs_t *prefs){
    if(!io || !prefs)return PN_INVALID;
    pn_record_t r;pn_status_t s=pn_journal_load(io,&r);if(s!=PN_OK)return s;
    if(r.size<20 || memcmp(r.payload,"PNGS",4))return PN_CORRUPT;
    uint8_t ver=r.payload[4];
    if(ver<1 || ver>5 || r.payload[5]!=0)return PN_UNSUPPORTED;
    if((ver==1 && r.size!=20) || (ver==2 && r.size!=24) || (ver==3 && r.size!=25) || (ver==4 && r.size!=26) || (ver==5 && r.size!=27))return PN_CORRUPT;
    pn_gesture_prefs_t v=pn_gesture_prefs_default();
    for(unsigned i=0;i<PN_GSLOT_COUNT;i++)v.slots[i]=r.payload[6+i];
    v.tap_zone=r.payload[15];v.key_map=r.payload[16];v.long_press_mode=r.payload[17];
    v.auto_turn_sec=r.payload[18];v.key2_short_action=(ver<3 && r.payload[19]==5)?0:r.payload[19];
    if(ver>=2){
        v.swipe_turn=r.payload[20];
        v.shake_turn=r.payload[21];
        v.shake_sensitivity=r.payload[22];
        v.double_tap_wake=r.payload[23]; // v2 原保留字节写零 / Earlier v2 writers stored zero here.
    }
    if(ver>=3)v.middle_hold_wake=r.payload[24];
    if(ver>=4)v.root_ripple=r.payload[25];
    if(ver>=5)v.key2_long_action=r.payload[26];
    if(pn_gesture_prefs_validate(&v)!=PN_OK)return PN_CORRUPT;
    *prefs=v;return PN_OK;
}
pn_status_t pn_gesture_prefs_save(const pn_journal_io_t *io,const pn_gesture_prefs_t *prefs){
    if(!io || pn_gesture_prefs_validate(prefs)!=PN_OK)return PN_INVALID;
    pn_gesture_prefs_t prev;pn_status_t s=pn_gesture_prefs_load(io,&prev);
    if(s!=PN_OK && s!=PN_EMPTY)return s;
    // PNGS v5（27 字节）：兼容读取 v1–v4（旧记录自动回退为锁屏），新增阅读正文长按中键动作。
    // PNGS v5 (27 bytes): backwards-compatible with v1–v4 (legacy records default to lock), adding reading-body KEY2 long-press action.
    uint8_t payload[27]={'P','N','G','S',5,0};
    for(unsigned i=0;i<PN_GSLOT_COUNT;i++)payload[6+i]=prefs->slots[i];
    payload[15]=prefs->tap_zone;payload[16]=prefs->key_map;payload[17]=prefs->long_press_mode;
    payload[18]=prefs->auto_turn_sec;payload[19]=prefs->key2_short_action;
    payload[20]=prefs->swipe_turn;payload[21]=prefs->shake_turn;payload[22]=prefs->shake_sensitivity;payload[23]=prefs->double_tap_wake;payload[24]=prefs->middle_hold_wake;payload[25]=prefs->root_ripple;payload[26]=prefs->key2_long_action;
    return pn_journal_save(io,payload,sizeof payload);
}
