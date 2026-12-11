/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：64byte排版载荷的编码与内容身份校验。
 * English: 64-byte typesetting payload encoding and content-identity validation.
 * 冻结：无页码，不修改进度或字体源。
 * Frozen: no page numbers, progress changes or font-source mutations.
 */
#include "pn_style.h"
#include "pn_layout_profiles.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
enum { LEGACY_VERTICAL_MAX=200, PNTS_DOUBLE_MARGIN_UNITS=0x100, PNTS_VERTICAL_RL=0x200 };
static bool large_margins(const pn_style_t *s){
    return s->margin_top>LEGACY_VERTICAL_MAX || s->margin_bottom>LEGACY_VERTICAL_MAX ||
           s->bg_margin_top>LEGACY_VERTICAL_MAX || s->bg_margin_bottom>LEGACY_VERTICAL_MAX;
}
static unsigned get(const uint8_t *p){return p[0]|((unsigned)p[1]<<8);}
static void put(uint8_t *p,unsigned v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);}
static bool type_options_load(pn_style_t *s,unsigned bits){
    unsigned scale=bits>>9;
    if(scale>13)return false;
    s->chapter_style=(uint8_t)(bits&1u);s->chapter_italic=(uint8_t)((bits>>1)&1u);
    s->chapter_face=(uint8_t)((bits>>2)&3u);s->quote_flags=(uint8_t)((bits>>4)&7u);
    s->quote_face=(uint8_t)((bits>>7)&3u);s->quote_scale_percent=scale?(uint8_t)(80+(scale-1)*5):0;
    return true;
}
// 外部背景把字形样式压入头部，按旧记录使用的扩展长度保留文件名空间。/ Pack typography into the external-paper header so the legacy extension length still determines filename capacity.
static unsigned external_type_options(unsigned bits){
    return (bits&3u)+4u*((bits>>2)&3u)+12u*((bits>>4)&7u)+96u*((bits>>7)&3u)+288u*(bits>>9);
}
static bool external_type_load(pn_style_t *s,unsigned code){
    if(code>=4032u)return false;
    unsigned bits=code%4u;code/=4u;
    bits|=(code%3u)<<2;code/=3u;
    bits|=(code%8u)<<4;code/=8u;
    bits|=(code%3u)<<7;code/=3u;
    return type_options_load(s,bits|(code<<9));
}
pn_style_t pn_style_default(int pixels){return (pn_style_t){.pixels=(uint16_t)pixels,.line_percent=145,.gap_percent=40,.indent_em=2,.margin=32,.gl_before_clear=12,.reading_line_shade=1};}
const char *pn_style_face_label(unsigned face){return face==1?"备用优先":face==2?"内置中文":"跟随正文";}
pn_status_t pn_style_adjust_type(pn_style_t *s,unsigned field,bool increase){
    if(!s)return PN_INVALID;
    switch(field){
        case 0:
            do{
                s->chapter_style=(uint8_t)((s->chapter_style+(increase?1u:PN_CHAPTER_STYLE_COUNT-1u))%PN_CHAPTER_STYLE_COUNT);
            }while(!pn_chapter_style_available(s->chapter_style));
            break;
        case 1:s->chapter_face=(uint8_t)((s->chapter_face+(increase?1u:2u))%3u);break;
        case 2:s->chapter_italic^=1u;break;
        case 3:s->quote_flags^=PN_STYLE_QUOTE_ENABLED;break;
        case 4:{int value=(s->quote_scale_percent?s->quote_scale_percent:100)+(increase?5:-5);
            if(value<80 || value>140)return PN_EMPTY;
            s->quote_scale_percent=(uint8_t)(value==100?0:value);break;}
        case 5:s->quote_flags^=PN_STYLE_QUOTE_BOLD;break;
        case 6:s->quote_flags^=PN_STYLE_QUOTE_ITALIC;break;
        case 7:s->quote_face=(uint8_t)((s->quote_face+(increase?1u:2u))%3u);break;
        default:return PN_INVALID;
    }
    return PN_OK;
}
static bool reference_valid(const pn_style_t *s){
    if(!s)return false;
    uint8_t zero[32]={0};
    if(s->background!=PN_READING_BACKGROUND_EXTERNAL){char empty[PN_BACKGROUND_NAME_MAX]={0};return !memcmp(s->background_name,empty,sizeof empty) && !memcmp(s->background_identity.sha256,zero,32);}
    if(!memchr(s->background_name,0,sizeof s->background_name) || !s->background_name[0] || !memcmp(s->background_identity.sha256,zero,32) || !strcmp(s->background_name,".") || !strcmp(s->background_name,".."))return false;
    for(const unsigned char *p=(const unsigned char *)s->background_name;*p;p++)if(*p<32 || *p==127 || strchr("/\\:",*p))return false;
    for(size_t i=strlen(s->background_name)+1;i<sizeof s->background_name;i++)if(s->background_name[i])return false;
    return true;
}
static bool bg_margin_valid(int px,int lower,int upper){
    return px>=lower && px<=upper && px%2==0;
}
pn_status_t pn_style_validate(const pn_style_t *s){
    if(!s)return PN_INVALID;
    if(!pn_chapter_style_available(s->chapter_style) || s->chapter_italic>1 || s->chapter_face>2 || s->quote_flags>7 || s->quote_face>2 ||
        (s->quote_scale_percent && (s->quote_scale_percent<80 || s->quote_scale_percent>140 || s->quote_scale_percent%5)))return PN_INVALID;
    int left=pn_style_margin_left(s),right=pn_style_margin_right(s);
    int top=s->margin_top,bottom=s->margin_bottom;
    if(s->hide_images>1 || s->hide_bars>1 || s->pixels<28 || s->pixels>PN_STYLE_BODY_MAX_PIXELS || s->line_percent<100 || s->line_percent>220 || s->gap_percent>100 || s->indent_em>2)return PN_INVALID;
    if(left<0 || left>160 || (left&1) || right<0 || right>160 || (right&1) || pn_style_body_width(s)<200)return PN_INVALID;
    if(top<0 || top>PN_STYLE_VERTICAL_MARGIN_MAX || (top&1) || bottom<0 || bottom>PN_STYLE_VERTICAL_MARGIN_MAX || (bottom&1))return PN_INVALID;
    if(!bg_margin_valid(s->bg_margin_top,PN_STYLE_BG_VERTICAL_MIN,PN_STYLE_VERTICAL_MARGIN_MAX) ||
       !bg_margin_valid(s->bg_margin_bottom,PN_STYLE_BG_VERTICAL_MIN,PN_STYLE_VERTICAL_MARGIN_MAX) ||
       !bg_margin_valid(s->bg_margin_left,PN_STYLE_BG_HORIZONTAL_MIN,160) ||
       !bg_margin_valid(s->bg_margin_right,PN_STYLE_BG_HORIZONTAL_MIN,160))return PN_INVALID;
    if(684-(int)s->bg_margin_left-(int)s->bg_margin_right<120 || 1216-(int)s->bg_margin_top-(int)s->bg_margin_bottom<200)return PN_INVALID;
    if(s->gl_before_clear>30 || s->tracking_percent<-20 || s->tracking_percent>50 || s->reading_line>3 || s->reading_line_offset<-8 || s->reading_line_offset>8 || s->reading_line_offset%2 || s->reading_line_shade>3 || s->weight<PN_WEIGHT_MIN || s->weight>PN_WEIGHT_MAX || s->clarity>3 || (s->background>PN_READING_BACKGROUND_LEGACY_MAX && s->background!=PN_READING_BACKGROUND_EXTERNAL) || !reference_valid(s))return PN_INVALID;
    if(s->reading_line_thickness_extra>2 || s->reading_line_follow>1 || (s->chapter_scale_percent && (s->chapter_scale_percent<100 || s->chapter_scale_percent>180 || (s->chapter_scale_percent%5))) || s->chapter_align>3 || s->chapter_bold>1 || s->chapter_gap>3 || s->footer_title_mode>3 || (s->footer_font_pixels && (s->footer_font_pixels<20 || s->footer_font_pixels>30 || (s->footer_font_pixels&1))))return PN_INVALID;
    if((s->reading_line_dash && (s->reading_line_dash<4 || s->reading_line_dash>40 || (s->reading_line_dash&1))) || (s->reading_line_gap && (s->reading_line_gap<4 || s->reading_line_gap>40 || (s->reading_line_gap&1))))return PN_INVALID;
    return PN_OK;
}
// 保留四个原幅值字节，用紧随其后的保留字节保存符号位。/ Keep the four magnitude bytes and use the following reserved byte for signs.
static void save_bg_margins(uint8_t *bytes,const pn_style_t *s,unsigned unit){
    const int values[]={s->bg_margin_top,s->bg_margin_bottom,s->bg_margin_left,s->bg_margin_right};
    for(unsigned i=0;i<4;i++){
        int magnitude=values[i];
        if(magnitude<0){bytes[4]|=(uint8_t)(1u<<i);magnitude=-magnitude;}
        bytes[i]=(uint8_t)(magnitude/(i<2?(int)unit:1));
    }
}
static bool load_bg_margins(const uint8_t *bytes,pn_style_t *s,unsigned unit){
    int16_t *values[]={&s->bg_margin_top,&s->bg_margin_bottom,&s->bg_margin_left,&s->bg_margin_right};
    if(bytes[4]&0xf0u)return false;
    for(unsigned i=0;i<4;i++){
        int magnitude=bytes[i]*(i<2?(int)unit:1);
        bool negative=(bytes[4]&(1u<<i))!=0;
        if(negative && !magnitude)return false;
        *values[i]=(int16_t)(negative?-magnitude:magnitude);
    }
    return true;
}
pn_status_t pn_style_save(const pn_journal_io_t *io,const pn_book_id_t *book,const pn_style_t *s){
    if(!book || pn_style_validate(s)!=PN_OK || s->hide_images>1)return PN_INVALID;
    // 默认配置沿用schema 4..14；启用实线阅读线或自定义虚线长度/间隔时写schema 15（内置背景84B）或16（外部背景256B）。
    // Keep schemas 4..14 when guide v3 extensions are unused; write schema 15 (84 B built-in) or 16 (256 B external) for solid guides or custom dash/gap.
    bool extended=pn_style_has_extended_layout(s);
    bool ext_v2=pn_style_has_extended_v2(s);
    unsigned type_options=pn_style_type_options(s)&0x1fffu;
    bool font_refs=pn_style_font_selected(&s->chapter_font) || pn_style_font_selected(&s->quote_font);
    bool ext_v3=pn_style_has_extended_v3(s);
    uint8_t bytes[PN_JOURNAL_PAYLOAD_MAX]={0};memcpy(bytes,"PNTS",4);
    unsigned version=ext_v3?(s->background==PN_READING_BACKGROUND_EXTERNAL?16u:15u):ext_v2?(s->background==PN_READING_BACKGROUND_EXTERNAL?14u:13u):extended?(s->background==PN_READING_BACKGROUND_EXTERNAL?12u:11u):s->hide_images?(s->background==PN_READING_BACKGROUND_EXTERNAL?10u:9u):s->background==PN_READING_BACKGROUND_EXTERNAL?8u:s->background?7u:s->clarity?6u:s->weight?5u:4u;
    bool type_external=(type_options || font_refs) && s->background==PN_READING_BACKGROUND_EXTERNAL;
    if(type_external){
        unsigned variant=ext_v3?3u:ext_v2?2u:extended?1u:0u;
        version=variant?10u+2u*variant:8u;
        put(bytes+4,font_refs?20:18);
        put(bytes+6,(external_type_options(type_options)<<4)|(variant<<2)|(s->hide_images?1u:0u)|(s->hide_bars?2u:0u));
    }else if(type_options || font_refs){version=15;put(bytes+4,font_refs?19:17);}
    else put(bytes+4,version);
    if(!type_external){
        if(version==11 || version==13 || version==15)put(bytes+6,(s->background&0xffu)|(s->hide_images?0x100u:0u)|(s->hide_bars?0x200u:0u));
        else if(version==12 || version==14 || version==16)put(bytes+6,(s->hide_images?0x1u:0u)|(s->hide_bars?0x2u:0u));
        else put(bytes+6,s->background|(s->hide_images?0x100u:0u));
    }
    memcpy(bytes+8,book->sha256,32);
    put(bytes+40,s->pixels);put(bytes+42,s->line_percent);put(bytes+44,s->gap_percent);put(bytes+46,s->indent_em);put(bytes+48,s->margin);put(bytes+50,s->gl_before_clear);put(bytes+52,(uint16_t)s->tracking_percent);
    put(bytes+54,s->reading_line);put(bytes+56,(uint16_t)s->reading_line_offset);put(bytes+58,s->reading_line_shade);if(s->weight){
        // 整档继续写旧值；细分步使用独立编码，旧书保存的笔画粗细可精确恢复。/ Keep legacy whole levels on disk and tag fractional steps separately.
        int stored=s->weight%PN_WEIGHT_COARSE_STEP?0x100+s->weight:s->weight/PN_WEIGHT_COARSE_STEP;
        put(bytes+60,(uint16_t)stored);
    }if(s->clarity)put(bytes+62,s->clarity);
    unsigned margin_unit=large_margins(s)?2u:1u;
    size_t size=64;
    if(version==11 || version==13 || version==15){
        bytes[64]=(uint8_t)(s->margin_top/margin_unit);bytes[65]=(uint8_t)(s->margin_bottom/margin_unit);bytes[66]=(uint8_t)pn_style_margin_right(s);
        save_bg_margins(bytes+67,s,margin_unit);
        size=72;
        if(version==13 || version==15){
            bytes[72]=s->reading_line_thickness_extra;bytes[73]=s->reading_line_follow;
            bytes[74]=s->chapter_scale_percent;bytes[75]=s->chapter_align;bytes[76]=s->chapter_bold;bytes[77]=s->chapter_gap;
            bytes[78]=s->footer_title_mode;bytes[79]=s->footer_font_pixels;
            size=80;
            if(version==15){
                bytes[80]=s->reading_line_dash;bytes[81]=s->reading_line_gap;
                put(bytes+82,type_options);
                size=84;
            }
        }
    }else if(version==12 || version==14 || version==16){
        size_t name_len=strlen(s->background_name);
        size_t name_off=version==16?114u:version==14?112u:104u;
        size_t name_cap=PN_JOURNAL_LEGACY_SIZE-name_off;
        if(name_len>=name_cap)return PN_LIMIT;
        memcpy(bytes+64,s->background_identity.sha256,32);
        bytes[96]=(uint8_t)(s->margin_top/margin_unit);bytes[97]=(uint8_t)(s->margin_bottom/margin_unit);bytes[98]=(uint8_t)pn_style_margin_right(s);
        save_bg_margins(bytes+99,s,margin_unit);
        if(version==14 || version==16){
            bytes[104]=s->reading_line_thickness_extra;bytes[105]=s->reading_line_follow;
            bytes[106]=s->chapter_scale_percent;bytes[107]=s->chapter_align;bytes[108]=s->chapter_bold;bytes[109]=s->chapter_gap;
            bytes[110]=s->footer_title_mode;bytes[111]=s->footer_font_pixels;
            if(version==16){bytes[112]=s->reading_line_dash;bytes[113]=s->reading_line_gap;}
        }
        memcpy(bytes+name_off,s->background_name,name_len);
        size=PN_JOURNAL_LEGACY_SIZE;
    }else if(s->background==PN_READING_BACKGROUND_EXTERNAL){memcpy(bytes+64,s->background_identity.sha256,32);memcpy(bytes+96,s->background_name,strlen(s->background_name));size=PN_JOURNAL_LEGACY_SIZE;}
    if(font_refs){
        memcpy(bytes+size,s->chapter_font.sha256,32);memcpy(bytes+size+32,s->quote_font.sha256,32);size+=64;
    }
    // 扩展版本在阅读线灰阶的高字节存样式，保留外部背景文件名容量。/ The extended version uses the shade high byte to preserve external paper name capacity.
    if(s->chapter_style>PN_CHAPTER_RAIL){put(bytes+4,get(bytes+4)+4u);bytes[59]=s->chapter_style;}
    // 大边距版本按双像素编码四个纵向值，保留外部背景文件名及字体摘要容量。/ Flag 2 px units for the four vertical fields without shrinking external names or font references.
    if(s->vertical)put(bytes+4,get(bytes+4)|PNTS_VERTICAL_RL);
    if(margin_unit==2)put(bytes+4,get(bytes+4)|PNTS_DOUBLE_MARGIN_UNITS);
    return pn_journal_save(io,bytes,size);
}
pn_status_t pn_style_load(const pn_journal_io_t *io,const pn_book_id_t *book,pn_style_t *s){
    if(!book || !s)return PN_INVALID;
    pn_record_t record;pn_status_t status=pn_journal_load(io,&record);if(status!=PN_OK)return status;
    const uint8_t *p=record.payload;if(record.size<64 || memcmp(p,"PNTS",4))return PN_CORRUPT;
    unsigned version=get(p+4),header=get(p+6);
    bool vertical=(version&PNTS_VERTICAL_RL)!=0;version&=~PNTS_VERTICAL_RL;
    unsigned margin_unit=(version&PNTS_DOUBLE_MARGIN_UNITS)?2u:1u;version&=~PNTS_DOUBLE_MARGIN_UNITS;
    if((version<1 || version>24) || (version<7 && header!=0))return PN_UNSUPPORTED;
    bool decorated=version>=21;
    if(decorated){
        if(p[59]<=PN_CHAPTER_RAIL || p[59]>=PN_CHAPTER_STYLE_COUNT)return PN_CORRUPT;
        version-=4;
    }
    bool font_refs=version>=19;if(font_refs)version-=2;
    bool typography=version==17,type_external=version==18;
    unsigned external_code=0;
    if(typography)version=15;
    if(type_external){unsigned variant=(header>>2)&3u;version=variant?10u+2u*variant:8u;external_code=header>>4;header&=3u;}
    if(margin_unit==2 && version<11)return PN_CORRUPT;
    if(version==9 && ((header&~0x1ffu) || !(header&0x100u)))return PN_UNSUPPORTED;
    if((version==11 || version==13 || version==15) && (header&~0x3ffu))return PN_UNSUPPORTED;
    if((version==12 || version==14 || version==16) && (header&~0x3u))return PN_UNSUPPORTED;
    size_t expected_size=(version==8 || version==10 || version==12 || version==14 || version==16)?PN_JOURNAL_LEGACY_SIZE:version==15?84:version==13?80:version==11?72:64;
    if(record.size!=expected_size+(font_refs?64:0))return PN_CORRUPT;
    for(unsigned i=version==1?52:version==2?54:version==3?58:version==4?60:version==5?62:64;i<64;i++)if(p[i])return PN_UNSUPPORTED;
    if(memcmp(p+8,book->sha256,32))return PN_STALE_JOB;
    int offset=version>=3?(int)get(p+56):0;if(offset>=32768)offset-=65536;
    int tracking=version>=2?(int)get(p+52):0;if(version>=13 && tracking>=32768)tracking-=65536;
    if(version<13 && tracking>50)return PN_CORRUPT;
    bool external_flags=type_external || version==12 || version==14 || version==16;
    uint16_t background=(uint16_t)(external_flags?PN_READING_BACKGROUND_EXTERNAL:(version==11 || version==13 || version==15)?(header&255u):version==9?(header&255u):version>=7?header:0);
    uint16_t hide_images=(uint16_t)(external_flags?(header&1u):(version==11 || version==13 || version==15)?((header>>8)&1u):(version>=9));
    uint16_t hide_bars=(uint16_t)(external_flags?((header>>1)&1u):(version==11 || version==13 || version==15)?((header>>9)&1u):0);
    int weight=version>=5?(int16_t)get(p+60):0;
    if(weight>=-1 && weight<=3)weight*=PN_WEIGHT_COARSE_STEP;
    else if(weight>=0x100+PN_WEIGHT_MIN && weight<=0x100+PN_WEIGHT_MAX)weight-=0x100;
    else return PN_CORRUPT;
    pn_style_t value={.vertical=vertical,.pixels=(uint16_t)get(p+40),.line_percent=(uint16_t)get(p+42),.gap_percent=(uint16_t)get(p+44),.indent_em=(uint16_t)get(p+46),.margin=(uint16_t)get(p+48),.gl_before_clear=(uint16_t)get(p+50),.tracking_percent=(int16_t)tracking,.reading_line=(uint16_t)(version>=3?get(p+54):0),.reading_line_offset=(int16_t)offset,.reading_line_shade=(uint16_t)(version>=4?(decorated?p[58]:get(p+58)):0),.weight=(int16_t)weight,.clarity=(uint16_t)(version>=6?get(p+62):0),.background=background,.hide_images=hide_images,.hide_bars=hide_bars};
    if(version==8 || version==10){if(value.background!=PN_READING_BACKGROUND_EXTERNAL)return PN_CORRUPT;memcpy(value.background_identity.sha256,p+64,32);memcpy(value.background_name,p+96,PN_BACKGROUND_NAME_MAX);}
    else if(version==9 && value.background==PN_READING_BACKGROUND_EXTERNAL)return PN_CORRUPT;
    else if(version==11 || version==13 || version==15){
        value.margin_top=p[64]*margin_unit;value.margin_bottom=p[65]*margin_unit;value.margin_right_delta=(int16_t)((int)p[66]-(int)value.margin);
        if(!load_bg_margins(p+67,&value,margin_unit))return PN_UNSUPPORTED;
        if(version==13 || version==15){
            value.reading_line_thickness_extra=p[72];value.reading_line_follow=p[73];
            value.chapter_scale_percent=p[74];value.chapter_align=p[75];value.chapter_bold=p[76];value.chapter_gap=p[77];
            value.footer_title_mode=p[78];value.footer_font_pixels=p[79];
            if(version==15){
                if(typography){if(!type_options_load(&value,get(p+82)))return PN_CORRUPT;}
                else if(p[82] || p[83])return PN_UNSUPPORTED;
                value.reading_line_dash=p[80];value.reading_line_gap=p[81];
            }
        }
    }else if(version==12 || version==14 || version==16){
        memcpy(value.background_identity.sha256,p+64,32);
        value.margin_top=p[96]*margin_unit;value.margin_bottom=p[97]*margin_unit;value.margin_right_delta=(int16_t)((int)p[98]-(int)value.margin);
        if(!load_bg_margins(p+99,&value,margin_unit))return PN_UNSUPPORTED;
        if(version==14 || version==16){
            value.reading_line_thickness_extra=p[104];value.reading_line_follow=p[105];
            value.chapter_scale_percent=p[106];value.chapter_align=p[107];value.chapter_bold=p[108];value.chapter_gap=p[109];
            value.footer_title_mode=p[110];value.footer_font_pixels=p[111];
            if(version==16){
                value.reading_line_dash=p[112];value.reading_line_gap=p[113];
                memcpy(value.background_name,p+114,142);
            }else memcpy(value.background_name,p+112,144);
        }else memcpy(value.background_name,p+104,152);
    }
    if(type_external && !external_type_load(&value,external_code))return PN_CORRUPT;
    if(decorated){
        if(value.chapter_style!=PN_CHAPTER_RAIL)return PN_CORRUPT;
        value.chapter_style=p[59]==PN_CHAPTER_RETIRED_13?PN_CHAPTER_ORIGINAL:p[59];
    }
    if(font_refs){memcpy(value.chapter_font.sha256,p+expected_size,32);memcpy(value.quote_font.sha256,p+expected_size+32,32);}
    // schema5只为非标准字重写入，schema6只为非标准清晰度写入。/ Schema 5 is written only for non-regular weights, schema 6 only for non-standard sharpness.
    if((version==5 && !value.weight) || (version==6 && !value.clarity) || (version==7 && !value.background))return PN_UNSUPPORTED;
    if(version<11 && (value.margin<16 || value.margin>80))return PN_CORRUPT;
    if(margin_unit==1 && large_margins(&value))return PN_CORRUPT;
    if(pn_style_validate(&value)!=PN_OK)return PN_CORRUPT;
    // 先完整校验旧载荷，只解析被移除的图片；不重置字体/排版或在读取时写盘。 / Validate the full legacy payload before resolving retired artwork; never reset fonts/typesetting or write during reads.
    if(version!=8 && version!=10 && version!=12 && version!=14 && version!=16)value.background=(uint16_t)pn_reading_background_resolve(value.background);
    *s=value;return PN_OK;
}
pn_book_id_t pn_style_global_id(void){
    pn_book_id_t id={0};memcpy(id.sha256,"PN_GLOBAL_TYPESETTING_DEFAULT_V1",32);return id;
}
pn_status_t pn_style_global_files(pn_journal_files_t *files,pn_media_t *media,const pn_media_lease_t *lease,const char *root,pn_journal_io_t *io){
    return pn_layout_part_files(files,media,lease,root,NULL,PN_LAYOUT_STYLE,io);
}
pn_status_t pn_style_global_load(pn_media_t *state_media,const char *state_dir,pn_style_t *style){
    if(!state_media || !state_dir || !*state_dir || !style)return PN_INVALID;
    pn_media_lease_t lease={0};pn_status_t status=pn_media_acquire(state_media,PN_MEDIA_READ,&lease);
    if(status!=PN_OK)return status;
    pn_journal_files_t files;pn_journal_io_t io;pn_book_id_t id=pn_style_global_id();
    status=pn_style_global_files(&files,state_media,&lease,state_dir,&io);
    if(status==PN_OK)status=pn_style_load(&io,&id,style);
    (void)pn_media_release(state_media,&lease);
    return status;
}
pn_status_t pn_style_global_save(pn_media_t *state_media,const char *state_dir,const pn_style_t *style){
    if(!state_media || !state_dir || !*state_dir || !style)return PN_INVALID;
    pn_status_t valid=pn_style_validate(style);if(valid!=PN_OK)return valid;
    pn_media_lease_t lease={0};pn_status_t status=pn_media_acquire(state_media,PN_MEDIA_WRITE,&lease);
    if(status!=PN_OK)return status;
    pn_journal_files_t files;pn_journal_io_t io;pn_book_id_t id=pn_style_global_id();
    status=pn_style_global_files(&files,state_media,&lease,state_dir,&io);
    if(status==PN_OK)status=pn_style_save(&io,&id,style);
    (void)pn_media_release(state_media,&lease);
    return status;
}
pn_status_t pn_style_clear_files(const pn_journal_files_t *files){
    if(!files || !files->media)return PN_INVALID;
    pn_status_t status=pn_media_validate(files->media,&files->lease);
    if(status!=PN_OK)return status;
    for(int i=0;i<2;i++){
        if(!files->paths[i][0])continue;
        if(remove(files->paths[i])!=0 && errno!=ENOENT)return PN_IO;
    }
    return PN_OK;
}
