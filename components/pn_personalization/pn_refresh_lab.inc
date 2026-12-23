/* SPDX-License-Identifier: Apache-2.0
 * 仅绘制实验图，波形由显示适配层处理。/ Paint test patterns only. Panel adapters own the waveforms. */
// 实验入口仅用于串口诊断固件与主机。/ Expose experiments only on diagnostic firmware and hosts.
#if defined(ESP_PLATFORM)
#include "sdkconfig.h"
#endif
#if defined(ESP_PLATFORM) && !defined(CONFIG_PN_TEST_CONSOLE)
#define PN_LAB_AVAILABLE 0
#else
#define PN_LAB_AVAILABLE 1
#endif
enum { LAB_PREVIEW,LAB_SEED,LAB_ERASE,LAB_PHOTO,LAB_REFERENCE,LAB_FAILED,LAB_RUNNING };
enum { LAB_PAGES=3 };
static bool lab_entry_hit(int x,int y){
    if(!PN_LAB_AVAILABLE)return false;
    return pn_ui_landscape()?x>=900 && x<1184 && y>=594 && y<658:x>=32 && x<652 && y>=978 && y<1062;
}
static pn_status_t lab_entry(su_t *u){
    if(!PN_LAB_AVAILABLE)return PN_OK;
    bool land=pn_ui_landscape();
    int orig=u->font.pixels;
    pn_status_t s=pn_font_size(&u->font,26);
    if(s==PN_OK)s=pn_w_button(&u->font,&u->canvas,"刷新实验室",land?900:32,land?594:978,land?284:620,land?64:84,0);
    pn_status_t restored=pn_font_size(&u->font,orig);
    return s==PN_OK?restored:s;
}
static int lab_pitch(void){return (W-48)/3;}
static int lab_hit(int x,int y){
    if(pn_w_settings_header_hit(x,y,false)==1)return PN_SETUI_BACK;
    if(y>=138 && y<198){
        int tab=(W-48)/4;
        if(x<32 || x>=32+4*tab || (x-32)%tab>=tab-16)return -1;
        int mode=(x-32)/tab;
        return mode==LAB_PAGES?PN_SETUI_LAB_PAGES:PN_SETUI_LAB_MODE+mode;
    }
    if(x>=32 && x<260 && y>=H-148 && y<H-98)return PN_SETUI_LAB_GROUP;
    int pitch=lab_pitch();
    if(x<32 || x>=32+3*pitch || (x-32)%pitch>=pitch-16)return -1;
    int col=(x-32)/pitch;
    if(y>=H-92 && y<H-24)return PN_SETUI_LAB_SWAP+col;
    return -1;
}
/// 固定短行组成连续正文，四列共用同一页。/ Advance through a shared prose sample with fixed line breaks.
static pn_status_t lab_prose(su_t *u,int x,int y,int w,int h){
    static const char *const lines[]={
        "天刚亮的时候，","河上还浮着雾。","我收起地图，","跟着送信的人","走下石阶。","渡船靠了岸。",
        "船夫拿竹篙","轻轻一点，","岸边的柳树","便向后退去。","一只白鸟飞过","远处的沙洲。",
        "对岸有座小镇。","从前每逢赶集，","外祖父总带我","去桥头买书。","如今桥还在，","书店却关了门。",
        "我问路旁的","卖茶人，","他朝巷里一指。","穿过那道拱门，","果然看见一块","旧木招牌。",
        "柜台边的孩子","正在包书。","他把纸角折好，","从抽屉里取出","一枚小小的章，","盖在封面上。",
        "我挑了一本","地方志。","书里夹着一张","手绘的水路图，","几条蓝色细线","通往北边的山。",
        "午后下起雨来。","雨点落在瓦上，","顺着屋檐滴进","门前的石缸。","我坐在窗边，","读完了第一章。"
    };
    pn_status_t s=pn_font_size(&u->font,18);
    unsigned count=sizeof lines/sizeof lines[0];
    int step=28+(int)(u->lab_page%3)*2;
    for(unsigned i=0;s==PN_OK && (int)i*step+18<=h;i++){
        unsigned at=(u->lab_page*11u+i)%count;
        s=pn_w_text_ex(&u->font,&u->canvas,lines[at],x,y+(int)i*step+15,w,PN_ALIGN_LEFT,0,false);
    }
    return s;
}
static pn_status_t lab_pattern(su_t *u,int x,int y,int w,int h,int pattern,bool after){
    pn_frame_t *f=&u->canvas;
    if(u->lab_mode==LAB_PAGES)return lab_prose(u,x,y,w,h);
    if(after && u->lab_mode!=2)return PN_OK;
    if(pattern==1){
        int block=h/4<32?h/4:32;
        int cols=w/block,rows=h/block;
        for(int j=0;j<rows;j++)for(int i=0;i<cols;i++)if(!((i+j)&1))
            pn_frame_rect(f,x+(w-cols*block)/2+i*block,y+(h-rows*block)/2+j*block,block,block,0);
    }else if(pattern==2){
        for(int i=0;i<16;i++)pn_frame_rect(f,x+i*w/16,y,(i+1)*w/16-i*w/16,h,(uint8_t)i);
    }else{
        static const char *const lines[]={"山色入窗风过竹","清泉石上流","旧字消退看留白","远山云起一行书"};
        int step=u->lab_mode==2?68:42;
        int pixels=!pn_ui_landscape()?18:(!u->lab_mode?22:30);
        pn_status_t s=pn_font_size(&u->font,pixels);
        for(int i=0;s==PN_OK && i*step+(after?step/2:0)+pixels<=h;i++)
            s=pn_w_text_ex(&u->font,f,lines[(i+after)%4],x,y+i*step+(after?step/2:0)+pixels-4,w,PN_ALIGN_CENTER,0,false);
        return s;
    }
    return PN_OK;
}
static pn_status_t draw_lab(su_t *u){
    static const char *const modes[]={"策略对照","文字擦除","错行阅读","连续翻页"};
    static const char *const actions[]={"轮换四区","开始对比","整刷参考"};
    static const char *const notes[]={"点左侧切换试验组","正在准备相同的底图","首擦拍照后点下一步","二次拍照后点整刷参考","整刷参考 · 请保持相同曝光拍照","本轮无效，请重新开始","正在翻页"};
    static const char *const labels[]={"文字","棋盘","灰阶"};
    pn_frame_t *f=&u->canvas;pn_font_t *font=&u->font;
    pn_status_t s=pn_w_header(font,f,"< 返回","刷新实验室",NULL);
    int pitch=lab_pitch(),rows=u->lab_mode?1:3,top=262,band=(H-416)/rows;
    bool after=u->lab_stage>=LAB_ERASE && u->lab_stage!=LAB_FAILED;
    if(s==PN_OK)s=pn_font_size(font,24);
    bool pages=u->lab_mode==LAB_PAGES;
    int tab=(W-48)/4;
    for(int i=0;i<4 && s==PN_OK;i++)
        s=pn_w_button(font,f,modes[i],32+i*tab,138,tab-16,60,(unsigned)i==u->lab_mode?PN_W_SELECTED:0);
    for(int i=0;i<3 && s==PN_OK;i++){
        const char *label=i==1 && u->lab_stage==LAB_ERASE?"下一步":actions[i];
        if(pages && i==1){
            if(u->lab_stage==LAB_RUNNING)label="翻页中";
            else if(u->lab_stage==LAB_PHOTO)label=u->lab_page<20?"继续翻页":"重新开始";
        }
        s=pn_w_button(font,f,label,32+i*pitch,H-92,pitch-16,68,i==1?PN_W_SELECTED:0);
    }
    static const char *const levels[]={"A 替+补","B 原+补","C 替","D 原"};
    static const char *const follow[]={"A 原18W","B +2W","C +3W","D +4W"};
    for(int side=0;side<4 && s==PN_OK;side++){
        int x=8+side*(W/4),w=W/4-16;
        unsigned level=(side+u->lab_rotation)%4;
        bool immediate=pn_lab_uses_follow(u->lab_group);
        const char *title=immediate?follow[level]:u->lab_group<=PN_LAB_FULL?levels[level]:"原灰";
        s=pn_font_size(font,immediate?22:26);
        if(s==PN_OK)s=pn_w_text_ex(font,f,title,x,240,w,PN_ALIGN_CENTER,0,true);
        for(int row=0;s==PN_OK && row<rows;row++){
            int y=top+row*band;
            pn_w_round_stroke(f,x,y,w,band-8,10,1,9);
            s=pn_font_size(font,20);
            if(s==PN_OK)s=pn_w_text_ex(font,f,pages?"正文":labels[row],x+14,y+25,w-28,PN_ALIGN_LEFT,6,false);
            if(s==PN_OK)s=lab_pattern(u,x+12,y+31,w-24,band-48,row,after);
        }
    }
    if(s==PN_OK)s=pn_font_size(font,24);
    char progress[100];
    const char *note=notes[u->lab_stage];
    if(pages && u->lab_stage==LAB_PREVIEW)note="翻至第 5、10、20 页时暂停拍照";
    if(pages && (u->lab_stage==LAB_RUNNING || u->lab_stage==LAB_PHOTO || u->lab_stage==LAB_REFERENCE)){
        const char *tip=u->lab_stage==LAB_REFERENCE?"整刷参考，本轮结束":u->lab_stage==LAB_RUNNING?"正在翻页":
            u->lab_page==20?"拍照后轮换":"拍照后继续";
        snprintf(progress,sizeof progress,"第 %u / 20 页  %s",u->lab_page,tip);
        note=progress;
    }
    static const char *const groups[]={"2×2 87.5%","2×2 100%","当页2-4W(GC)","当页2-4W(写48)","未对齐37 FF关","未对齐37 FF开","写入37","写入48","擦除37","擦除48"};
    _Static_assert(sizeof groups/sizeof groups[0]==PN_LAB_GROUP_COUNT,"lab group labels");
    if(s==PN_OK)s=pn_font_size(font,20);
    if(s==PN_OK)s=pn_w_button(font,f,groups[u->lab_group],32,H-148,228,50,0);
    if(s==PN_OK)s=pn_w_text_ex(font,f,note,268,H-116,W-292,PN_ALIGN_CENTER,0,false);
    if(u->lab_stage==LAB_PHOTO)pn_frame_rect(f,W-28,H-136,16,16,0);
    return s;
}
