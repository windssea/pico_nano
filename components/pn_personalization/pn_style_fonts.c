/* SPDX-License-Identifier: Apache-2.0 */
#include "pn_style_fonts.h"
#include "pn_widgets.h"
#ifdef ESP_PLATFORM
#include "pn_sd_layout.h"
#include "pn_scan_dirs.h"
#endif

static pn_status_t key_for(const pn_font_reference_t *ref,pn_book_id_t *out){
    uint8_t bytes[36+PN_FONT_REFERENCE_PATH_MAX];
    memcpy(bytes,"PNTF",4);memcpy(bytes+4,ref->identity.sha256,32);
    size_t path=strlen(ref->path);memcpy(bytes+36,ref->path,path);
    return pn_identity_bytes(bytes,36+path,out);
}

static pn_status_t reference_io(pn_pool_t *pool,pn_media_t *state,const pn_media_lease_t *lease,const char *root,
                                const pn_book_id_t *key,pn_font_reference_t *ref,bool write){
    if(!state || !root || !*root)return PN_EMPTY;
    pn_journal_files_t files;pn_journal_io_t io;
    pn_status_t s=pn_font_preferences_files(&files,state,lease,root,key,&io);
    if(s!=PN_OK)return s;
    pn_font_preferences_t prefs={0};
    if(write){prefs.primary=*ref;return pn_font_preferences_save(&io,pool,key,&prefs);}
    s=pn_font_preferences_load(&io,pool,key,&prefs);
    if(s==PN_OK){
        pn_book_id_t actual;
        if(prefs.primary.kind!=PN_FONT_FILE || key_for(&prefs.primary,&actual)!=PN_OK || memcmp(key,&actual,sizeof actual))return PN_CORRUPT;
        *ref=prefs.primary;
    }
    return s;
}

void pn_style_fonts_close(pn_style_fonts_t *fonts){
    for(unsigned i=0;i<2;i++)(void)pn_font_asset_close(&fonts->assets[i]);
    *fonts=(pn_style_fonts_t){0};
}
void pn_style_fonts_suspend(pn_style_fonts_t *fonts){for(unsigned i=0;i<2;i++)pn_font_asset_suspend(&fonts->assets[i]);}
pn_status_t pn_style_fonts_validate(const pn_style_fonts_t *fonts){
    for(unsigned i=0;i<2;i++)if(fonts->assets[i].impl){
        pn_text_source_t source;pn_status_t s=pn_font_asset_source(&fonts->assets[i],&source);
        if(s==PN_OK && source.validate)s=source.validate(source.ctx);
        if(s!=PN_OK)return s;
    }
    return PN_OK;
}
pn_status_t pn_style_fonts_prepare(pn_style_fonts_t *fonts,const pn_style_t *style,pn_pool_t *pool,pn_media_t *media,const pn_media_lease_t *guard,pn_media_t *state,const pn_media_lease_t *lease,const char *root){
    const pn_book_id_t none={0};
    const pn_book_id_t *keys[]={&style->chapter_font,(style->quote_flags&PN_STYLE_QUOTE_ENABLED)?&style->quote_font:&none};
    for(unsigned i=0;i<2;i++){
        if(!memcmp(&fonts->keys[i],keys[i],sizeof none))continue;
        (void)pn_font_asset_close(&fonts->assets[i]);fonts->keys[i]=none;
        if(!pn_style_font_selected(keys[i]))continue;
        pn_font_reference_t ref,actual;
        pn_status_t s=reference_io(pool,state,lease,root,keys[i],&ref,false);
#ifdef ESP_PLATFORM
        if(s==PN_OK && !pn_sd_resource_path(ref.path,PN_SD_FONTS) && !pn_scan_dirs_path_allowed(PN_SCAN_CAT_FONTS,ref.path))s=PN_EMPTY;
#endif
        if(s==PN_OK)s=pn_font_asset_open(&fonts->assets[i],pool,media,guard,ref.path,ref.size,style->pixels);
        if(s==PN_OK)s=pn_font_asset_details(&fonts->assets[i],&actual,NULL);
        if(s==PN_OK && memcmp(&actual.identity,&ref.identity,sizeof ref.identity))s=PN_STALE_JOB;
        if(s!=PN_OK){
            (void)pn_font_asset_close(&fonts->assets[i]);
            if(s==PN_BUSY || s==PN_STALE_MEDIA || s==PN_CANCELLED || s==PN_NO_MEMORY)return s;
        }
        fonts->keys[i]=*keys[i];
    }
    return PN_OK;
}
void pn_style_fonts_effective(const pn_style_fonts_t *fonts,pn_style_t *style){
    if(!fonts->assets[0].impl)style->chapter_font=(pn_book_id_t){0};
    if(!fonts->assets[1].impl)style->quote_font=(pn_book_id_t){0};
}
static pn_status_t font_for(pn_style_fonts_t *fonts,unsigned role,pn_font_chain_t *chain,pn_font_t **out){
    if(role>=2 || !fonts->assets[role].impl)return PN_EMPTY;
    pn_status_t s=pn_font_asset_ensure(&fonts->assets[role],chain->primary->pixels,out);
    if(s==PN_OK)s=pn_font_weight(*out,pn_font_weight_level(chain->primary));
    if(s==PN_OK)s=pn_font_clarity(*out,pn_font_clarity_level(chain->primary));
    return s;
}
static pn_status_t choose_exact_styled(pn_style_fonts_t *fonts,unsigned role,pn_font_chain_t *chain,unsigned face,uint32_t cp,pn_font_choice_t *out){
    pn_font_choice_t choice={0};pn_status_t s=font_for(fonts,role,chain,&choice.font);
    if(s==PN_OK)s=pn_font_advance(choice.font,cp,&choice.advance_64);
    if(s==PN_EMPTY)return pn_font_chain_choose_exact(chain,face,cp,out);
    if(s==PN_OK)s=pn_font_vertical(choice.font,&choice.ascent,&choice.descent);
    if(s==PN_OK){choice.codepoint=cp;choice.ignored=false;*out=choice;}
    return s;
}
pn_status_t pn_style_fonts_choose(pn_style_fonts_t *fonts,unsigned role,pn_font_chain_t *chain,unsigned face,uint32_t cp,pn_font_choice_t *out){
    if(pn_font_codepoint_ignored(cp))return pn_font_chain_choose_face(chain,face,cp,out);
    pn_status_t s=choose_exact_styled(fonts,role,chain,face,cp,out);
    if(s!=PN_EMPTY)return s;
    uint32_t fallbacks[2];
    unsigned count=pn_font_codepoint_fallbacks(cp,fallbacks);
    for(unsigned i=0;i<count && s==PN_EMPTY;i++){
        s=choose_exact_styled(fonts,role,chain,face,fallbacks[i],out);
    }
    return s;
}
pn_status_t pn_style_fonts_draw(pn_style_fonts_t *fonts,unsigned role,pn_font_chain_t *chain,unsigned face,pn_frame_t *frame,uint32_t cp,int32_t x,int y,bool slant,bool prepared,uint8_t ink,int reverse_width){
    pn_font_choice_t choice;pn_status_t s=pn_style_fonts_choose(fonts,role,chain,face,cp,&choice);
    if(s!=PN_OK || choice.ignored)return s;
    uint32_t draw_cp=choice.codepoint;
    uint8_t saved=choice.font->ink;choice.font->ink=ink;
    if(slant)s=pn_font_draw_slanted(choice.font,frame,draw_cp,x,y,PN_FONT_GRAY,prepared);
    else s=prepared?pn_font_prerender(choice.font,frame,draw_cp,x,y,PN_FONT_GRAY):pn_font_draw(choice.font,frame,draw_cp,x,y,PN_FONT_GRAY);
    if(s==PN_OK && reverse_width>0){
        // 同一字形跨过墨块边界时仅反白左半区，保留原字距及斜体外伸。/ Clip the knockout at the ink boundary without changing glyph advances or italic overhang.
        pn_frame_t clipped=*frame;
        if(clipped.width>reverse_width)clipped.width=reverse_width;
        choice.font->ink=15;
        if(slant)s=pn_font_draw_slanted(choice.font,&clipped,draw_cp,x,y,PN_FONT_GRAY,prepared);
        else s=prepared?pn_font_prerender(choice.font,&clipped,draw_cp,x,y,PN_FONT_GRAY):pn_font_draw(choice.font,&clipped,draw_cp,x,y,PN_FONT_GRAY);
    }
    choice.font->ink=saved;return s;
}
pn_status_t pn_style_fonts_vertical(pn_style_fonts_t *fonts,unsigned role,pn_font_chain_t *chain,int *ascent,int *descent){
    pn_font_t *font;pn_status_t s=font_for(fonts,role,chain,&font);
    if(s==PN_EMPTY)return PN_OK;
    int a,d;if(s==PN_OK)s=pn_font_vertical(font,&a,&d);
    if(s==PN_OK){if(a>*ascent)*ascent=a;if(d>*descent)*descent=d;}
    return s;
}

static const char *leaf(const char *path){const char *p=strrchr(path,'/');return p?p+1:path;}
void pn_style_font_picker_labels(pn_style_font_picker_t *p,const pn_style_t *style){
    const pn_book_id_t *keys[]={&style->chapter_font,&style->quote_font};
    for(unsigned i=0;i<2;i++){
        const char *name=pn_style_face_label(i?style->quote_face:style->chapter_face);
        pn_font_reference_t ref;
        if(pn_style_font_selected(keys[i])){
            name="已选字体";pn_media_lease_t lease;
            if(p->state && pn_media_acquire(p->state,PN_MEDIA_READ,&lease)==PN_OK){
                if(reference_io(p->pool,p->state,&lease,p->root,keys[i],&ref,false)==PN_OK)name=leaf(ref.path);
                (void)pn_media_release(p->state,&lease);
            }
        }
        size_t n=strlen(name);if(n>=sizeof p->labels[i])n=sizeof p->labels[i]-1;
        while(n && ((unsigned char)name[n]&0xc0)==0x80)n--;
        memcpy(p->labels[i],name,n);p->labels[i][n]=0;
    }
}
void pn_style_font_picker_close(pn_style_font_picker_t *p){pn_free(p->page);p->page=NULL;}
pn_status_t pn_style_font_picker_page(pn_style_font_picker_t *p,int command){
    if(!p->pool || !p->images || !p->directory)return PN_OK;
    char cursor[PN_CATALOG_NAME_MAX]={0};
    if(p->page && p->page->count && command)strcpy(cursor,p->page->items[command==PN_STYLE_FONT_NEXT?p->page->count-1:0].name);
    if(!p->page){p->page=pn_alloc_tagged(p->pool,PN_MEM_UI,sizeof *p->page);if(!p->page)return PN_NO_MEMORY;*p->page=(pn_catalog_page_t){0};}
    pn_media_lease_t lease;pn_status_t s=pn_media_acquire(p->images,PN_MEDIA_READ,&lease);
    if(s==PN_OK){s=command==PN_STYLE_FONT_PREVIOUS?pn_catalog_font_page_before(p->images,&lease,p->directory,cursor,p->page):pn_catalog_font_page(p->images,&lease,p->directory,cursor,p->page);(void)pn_media_release(p->images,&lease);}
    return s==PN_EMPTY?PN_OK:s;
}
pn_status_t pn_style_font_picker_select(pn_style_font_picker_t *p,pn_style_t *style,unsigned role,int command){
    pn_book_id_t *key=role?&style->quote_font:&style->chapter_font;
    uint8_t *face=role?&style->quote_face:&style->chapter_face;
    if(command>=PN_STYLE_FONT_BODY && command<=PN_STYLE_FONT_CJK){*key=(pn_book_id_t){0};*face=(uint8_t)(command-PN_STYLE_FONT_BODY);return PN_OK;}
    if(!p->page || !p->state || command<PN_STYLE_FONT_ROW || (size_t)(command-PN_STYLE_FONT_ROW)>=p->page->count)return PN_EMPTY;
    const pn_catalog_item_t *item=&p->page->items[command-PN_STYLE_FONT_ROW];
    if(p->pool->protect_depth || p->pool->speculative)return PN_BUSY;
    if(item->size>=8u*1024*1024){
        (void)pn_cache_reclaim_pure(p->pool,1024u*1024);
        if(pn_pool_available(p->pool)<128u*1024 || pn_pool_largest(p->pool)<32u*1024)return PN_NO_MEMORY;
    }
    pn_media_lease_t media;pn_status_t s=pn_media_acquire(p->images,PN_MEDIA_READ,&media);
    if(s!=PN_OK)return s;
    pn_font_asset_t asset={0};pn_font_reference_t ref;pn_book_id_t selected;
    s=pn_font_asset_open(&asset,p->pool,p->images,&media,item->path,item->size,style->pixels);
    if(s==PN_OK)s=pn_font_asset_details(&asset,&ref,NULL);
    (void)pn_font_asset_close(&asset);(void)pn_media_release(p->images,&media);
    if(s==PN_OK)s=key_for(&ref,&selected);
    if(s!=PN_OK)return s;
    pn_media_lease_t lease;s=pn_media_acquire(p->state,PN_MEDIA_WRITE,&lease);
    if(s!=PN_OK)return s;
    pn_font_reference_t old;
    s=reference_io(p->pool,p->state,&lease,p->root,&selected,&old,false);
    if(s==PN_EMPTY)s=reference_io(p->pool,p->state,&lease,p->root,&selected,&ref,true);
    (void)pn_media_release(p->state,&lease);
    if(s==PN_OK){*key=selected;*face=PN_FONT_FACE_BODY;}
    return s;
}

pn_status_t pn_style_font_picker_render(const pn_style_font_picker_t *p,const pn_style_t *style,unsigned role,pn_font_t *font,pn_frame_t *frame,const char *notice){
    pn_status_t s=pn_w_header(font,frame,"< 返回",role?"选择引号字体":"选择标题字体",NULL);
    const pn_book_id_t *key=role?&style->quote_font:&style->chapter_font;
    unsigned face=role?style->quote_face:style->chapter_face;
    if(frame->width==1216 && frame->height==684){
        if(s==PN_OK)s=pn_font_size(font,24);
        for(unsigned i=0;s==PN_OK && i<3;i++)s=pn_w_button(font,frame,pn_style_face_label(i),32+(int)i*392,142,368,64,
            !pn_style_font_selected(key) && face==i?PN_W_SELECTED:0);
        if(s==PN_OK)s=pn_w_group(font,frame,"已安装字体",244);
        if(s==PN_OK && (!p->page || !p->page->count))s=pn_w_text_ex(font,frame,"暂无已安装字体",32,304,1152,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        for(size_t i=0;s==PN_OK && p->page && i<p->page->count && i<6u;i++){
            int x=32+(int)(i%2)*588,y=260+(int)(i/2)*96;
            s=pn_w_button(font,frame,p->page->items[i].name,x,y,564,82,
                pn_style_font_selected(key) && !strcmp(p->labels[role],p->page->items[i].name)?PN_W_SELECTED:0);
        }
        if(s==PN_OK && notice)s=pn_w_text_ex(font,frame,notice,32,568,1152,PN_ALIGN_LEFT,PN_UI_MUTED,false);
        if(s==PN_OK)s=pn_w_button(font,frame,"上一页",32,592,260,68,p->page && p->page->index?0:PN_W_DISABLED);
        if(s==PN_OK)s=pn_w_button(font,frame,"下一页",924,592,260,68,p->page && p->page->more?0:PN_W_DISABLED);
        return s;
    }
    if(s==PN_OK)s=pn_font_size(font,24);
    for(unsigned i=0;s==PN_OK && i<3;i++)s=pn_w_button(font,frame,pn_style_face_label(i),32+(int)i*212,150,196,72,
        !pn_style_font_selected(key) && face==i?PN_W_SELECTED:0);
    if(s==PN_OK)s=pn_w_group(font,frame,"已安装字体",282);
    if(s==PN_OK && (!p->page || !p->page->count))s=pn_w_text_ex(font,frame,"暂无已安装字体",32,347,620,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    for(size_t i=0;s==PN_OK && p->page && i<p->page->count;i++){
        int y=300+(int)i*107;
        s=pn_w_button(font,frame,p->page->items[i].name,32,y,620,92,
            pn_style_font_selected(key) && !strcmp(p->labels[role],p->page->items[i].name)?PN_W_SELECTED:0);
    }
    if(s==PN_OK && notice)s=pn_w_text_ex(font,frame,notice,32,1002,620,PN_ALIGN_LEFT,PN_UI_MUTED,false);
    if(s==PN_OK)s=pn_w_button(font,frame,"上一页",32,1086,300,80,p->page && p->page->index?0:PN_W_DISABLED);
    if(s==PN_OK)s=pn_w_button(font,frame,"下一页",352,1086,300,80,p->page && p->page->more?0:PN_W_DISABLED);
    return s;
}
int pn_style_font_picker_hit(const pn_style_font_picker_t *p,int x,int y){
    if(pn_w_settings_header_hit(x,y,false)==1)return PN_STYLE_FONT_BACK;
    if(pn_ui_landscape()){
        if(x<32 || x>=1184)return -1;
        if(y>=142 && y<206 && (x-32)%392<368)return PN_STYLE_FONT_BODY+(x-32)/392;
        if(!p->page)return -1;
        if(y>=592 && y<660){if(x<292 && p->page->index)return PN_STYLE_FONT_PREVIOUS;if(x>=924 && p->page->more)return PN_STYLE_FONT_NEXT;return -1;}
        for(size_t i=0;i<p->page->count && i<6u;i++){
            int rx=32+(int)(i%2)*588,ry=260+(int)(i/2)*96;
            if(x>=rx && x<rx+564 && y>=ry && y<ry+82)return PN_STYLE_FONT_ROW+(int)i;
        }
        return -1;
    }
    if(x<32 || x>=652)return -1;
    if(y>=150 && y<222 && (x-32)%212<196)return PN_STYLE_FONT_BODY+(x-32)/212;
    if(!p->page)return -1;
    if(y>=1086 && y<1166){if(x<332 && p->page->index)return PN_STYLE_FONT_PREVIOUS;if(x>=352 && p->page->more)return PN_STYLE_FONT_NEXT;}
    int row=(y-300)/107;
    return y>=300 && (y-300)%107<92 && (size_t)row<p->page->count?PN_STYLE_FONT_ROW+row:-1;
}

pn_status_t pn_style_font_entry(pn_font_t *font,pn_frame_t *frame,const char *label,const char *value,int x,int y){
    pn_w_round_stroke(frame,x,y,300,108,12,1.5f,9);
    pn_w_round_fill(frame,x+8,y+36,284,64,10,PN_UI_SURFACE);
    pn_w_round_stroke(frame,x+8,y+36,284,64,10,1.5f,9);
    pn_w_icon(frame,PN_ICON_CHEVRON,x+258,y+55,24,PN_UI_INK);
    pn_status_t s=pn_font_size(font,22);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,label,x+14,y+28,272,PN_ALIGN_CENTER,5,false);
    if(s==PN_OK)s=pn_font_size(font,24);
    if(s==PN_OK)s=pn_w_text_ex(font,frame,value,x+22,y+76,222,PN_ALIGN_LEFT,PN_UI_INK,true);
    return s;
}
