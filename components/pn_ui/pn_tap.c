/* 矩形控件释放、滑出、多点取消。/ Rectangle-control release, leave and multitouch cancellation. */
#include "pn_tap.h"
bool pn_tap_press_feed(pn_tap_press_t *p,unsigned count,int eligible,bool valid,int *selected){
    if(!p || !selected)return false;
    bool owned=p->claimed;
    if(!valid || count>1){p->blocked=true;p->empty=0;if(eligible>=0)p->claimed=true;return p->claimed;}
    if(!count){if(p->empty<2)p->empty++;if(p->empty==2)*p=(pn_tap_press_t){0};return owned || eligible>=0;}
    p->empty=0;if(p->down || p->blocked){if(eligible>=0)p->claimed=true;return p->claimed;}
    p->down=true;if(eligible<0)return false;
    p->claimed=true;*selected=eligible;return true;
}
bool pn_tap_feed(pn_tap_t *t,unsigned count,int hit,bool valid,int *out){
    if(!t || !out)return false;
    if(!valid || count>1){t->cancelled=true;t->blocked=true;t->empty=0;return false;}
    if(!count){if(t->empty<2)t->empty++;if(t->empty<2)return false;bool commit=t->down && !t->cancelled && !t->blocked && t->held>=0;int held=t->held;t->down=false;t->cancelled=false;t->blocked=false;if(commit){*out=held;return true;}return false;}
    t->empty=0;if(t->blocked)return false;
    if(!t->down){t->down=true;t->held=hit;t->cancelled=hit<0;}else if(pn_tap_track(t->held) && pn_tap_track(hit))t->held=hit;
    else if(t->held!=hit)t->cancelled=true;
    return false;
}

// 时间以毫秒、距离以屏幕像素计。/ Time thresholds are milliseconds, distances are screen pixels.
enum { WAKE_TAP_HOLD=240, WAKE_TAP_GAP_MIN=40, WAKE_TAP_GAP_MAX=360, WAKE_TAP_DRIFT=24, WAKE_TAP_RADIUS=48 };
static bool tap_near(int x,int y,int origin_x,int origin_y,int radius){
    int dx=x-origin_x,dy=y-origin_y;
    return dx*dx+dy*dy<=radius*radius;
}
bool pn_double_tap_feed(pn_double_tap_t *t,int count,int x,int y,bool ending,uint64_t now){
    if(!t)return false;
    if(count<0 || count>1 || ((count || ending) && (x<0 || x>=684 || y<0 || y>=1216))){
        *t=(pn_double_tap_t){.blocked=true};
        return false;
    }
    if(t->blocked){if(!count)t->blocked=false;return false;}
    if(t->down && (now-t->down_ms>WAKE_TAP_HOLD ||
       ((count || ending) && !tap_near(x,y,t->x,t->y,WAKE_TAP_DRIFT)))){
        *t=(pn_double_tap_t){.blocked=count!=0};
        return false;
    }
    if(!t->down && t->pending && now-t->up_ms>WAKE_TAP_GAP_MAX)t->pending=false;
    if(count && !t->down){
        if(t->pending && (now-t->up_ms<WAKE_TAP_GAP_MIN || !tap_near(x,y,t->first_x,t->first_y,WAKE_TAP_RADIUS)))t->pending=false;
        t->down=true;t->down_ms=now;t->x=x;t->y=y;
    }else if(!count && t->down){
        t->down=false;
        if(t->pending){t->pending=false;return true;}
        t->pending=true;t->up_ms=now;t->first_x=t->x;t->first_y=t->y;
    }
    return false;
}
