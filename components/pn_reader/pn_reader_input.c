/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：阅读手势与按钮的一次提交识别器，设备和PC共用。
 * English: single-commit reader gesture/button recognizer shared by device and PC.
 * 冻结：多点/读错取消，滑出按钮不再触发；两次空采样确认释放。
 * Frozen: multitouch/read errors cancel; leaving a button prevents activation; two empty samples confirm release.
 */
#include "pn_reader_input.h"
#include "pn_key.h"
#include <stdlib.h>
/* 默认按当前激活状态栏留白确定正文区；竖排排除左右侧栏带并仅在返回条生效时排除底部。工具栏由调用方的专用命中处理。
 * Body region respects active status bar insets; vertical layout excludes side rails and only reserves the bottom when the return strip is active. */
static void body_bounds(const pn_reader_input_config_t *cfg,int *x0,int *x1,int *y0,int *y1){
    int top_in=0,bot_in=0;
    pn_status_bar_insets(cfg->full_screen || cfg->vertical_layout,&top_in,&bot_in);
    *x0=cfg->vertical_layout?(int)cfg->left_bar:0;
    *x1=cfg->vertical_layout?(684-(int)cfg->right_bar):684;
    *y0=top_in;
    *y1=1216-bot_in;
}
/* 显示底沿与屏下三键之间的过渡带仅用于自定义底部上滑，不触发正文轻点或长按。
 * The transition band between display bottom and touch keys only feeds custom bottom-up swipes, never body taps or long-press. */
static bool in_bottom_chin(const pn_reader_input_config_t *cfg,int x,int y){
    return cfg->use_gestures && x>=0 && x<684 && y>=1216 && y<PN_KEY_AREA_TOP;
}
static int region(const pn_reader_input_config_t *cfg,int x,int y,bool allow_edges){
    if(in_bottom_chin(cfg,x,y))return 5;
    if(x<0 || x>=684 || y<0 || y>=1216)return -1;
    if(cfg->full_screen || allow_edges)return 4;
    int x0,x1,y0,y1;body_bounds(cfg,&x0,&x1,&y0,&y1);
    return x>=x0 && x<x1 && y>=y0 && y<y1?4:-1;
}
static bool map_gesture_action(uint8_t gact,pn_reader_action_t *out){
    switch(gact){
        case PN_GACT_PREV_PAGE:*out=PN_APP_PREVIOUS;return true;
        case PN_GACT_NEXT_PAGE:*out=PN_APP_NEXT;return true;
        case PN_GACT_PREV_CHAPTER:*out=PN_APP_PREV_CHAPTER;return true;
        case PN_GACT_NEXT_CHAPTER:*out=PN_APP_NEXT_CHAPTER;return true;
        case PN_GACT_TOOLBAR:*out=PN_APP_TOOLS;return true;
        case PN_GACT_TOC:*out=PN_APP_TOC;return true;
        case PN_GACT_JUMP:*out=PN_APP_JUMP;return true;
        case PN_GACT_BOOKMARK:*out=PN_APP_BOOKMARK;return true;
        case PN_GACT_DICT:*out=PN_APP_DICT_SEARCH;return true;
        case PN_GACT_REFRESH:*out=PN_APP_REFRESH;return true;
        case PN_GACT_LOCK:*out=PN_APP_LOCK;return true;
        case PN_GACT_AUTO_TURN:*out=PN_APP_AUTO_TURN;return true;
        default:return false;
    }
}
/// 识别 9 方位屏幕手势（优先检测边沿手势，未绑定时平滑退回常规翻页）。
/// Recognize the 9 visual screen gestures (edge gestures first; unbound slots fall through to normal page turns).
static bool global_binding(uint8_t action){return action==PN_GACT_LOCK || action==PN_GACT_REFRESH;}
static bool swipe_binding(bool root,uint8_t action,pn_reader_action_t *out){
    return (!root || global_binding(action)) && map_gesture_action(action,out);
}
static bool swipe_action(const pn_gesture_prefs_t *g,int x,int y,int dx,int dy,bool root,pn_reader_action_t *out){
    bool horiz=abs(dx)>=64 && 2*abs(dx)>=3*abs(dy);
    bool vert=abs(dy)>=64 && 2*abs(dy)>=3*abs(dx);
    // 顶部下拉 / Top edge swipe down.
    if(vert && dy>0 && y<112 && swipe_binding(root,g->slots[PN_GSLOT_TOP_DOWN],out))return true;
    // 左下/右下边缘上滑 / Bottom-left & bottom-right edge swipe up.
    if(vert && dy<0 && y>=1040){
        uint8_t act=x<342?g->slots[PN_GSLOT_BOT_LEFT_UP]:g->slots[PN_GSLOT_BOT_RIGHT_UP];
        if(swipe_binding(root,act,out))return true;
    }
    // 左/右边缘内滑：覆盖全内容高度（一级页避开 y>=1104 底栏），边带 112px 与顶边一致，方向与左右垂直滑严格互斥。
    // Left & right edge inward swipes: full content height (excluding y>=1104 bottom nav on root views), 112 px band matching top edge, orthogonal to vertical edge swipes.
    if(horiz && (!root || y<1104)){
        if(dx>0 && x<112 && swipe_binding(root,g->slots[PN_GSLOT_LEFT_EDGE_IN],out))return true;
        if(dx<0 && x>=572 && swipe_binding(root,g->slots[PN_GSLOT_RIGHT_EDGE_IN],out))return true;
    }
    // 左/右边缘垂直滑 / Left & right edge vertical swipes.
    if(vert && y>=260 && y<1040){
        if(x<84 && swipe_binding(root,g->slots[PN_GSLOT_LEFT_EDGE_VERT],out))return true;
        if(x>=600 && swipe_binding(root,g->slots[PN_GSLOT_RIGHT_EDGE_VERT],out))return true;
    }
    // 屏幕内上滑/下滑（非上下滑动翻页模式下生效）/ Center up/down swipes (active when swipe-turn is not vertical).
    bool vert_swipe=!root && g->swipe_turn==PN_SWIPE_TURN_TB;
    if(vert && !vert_swipe){
        uint8_t act=dy<0?g->slots[PN_GSLOT_SWIPE_UP]:g->slots[PN_GSLOT_SWIPE_DOWN];
        if(swipe_binding(root,act,out))return true;
    }
    return false;
}
bool pn_root_swipe_delays_nav(const pn_gesture_prefs_t *g){
    return global_binding(g->slots[PN_GSLOT_BOT_LEFT_UP]) || global_binding(g->slots[PN_GSLOT_BOT_RIGHT_UP]) ||
           global_binding(g->slots[PN_GSLOT_SWIPE_UP]) || global_binding(g->slots[PN_GSLOT_SWIPE_DOWN]);
}
bool pn_root_swipe_feed(pn_root_swipe_t *s,const pn_gesture_prefs_t *g,unsigned view,unsigned count,int x,int y,bool valid,bool ending,pn_reader_action_t *action){
    *action=PN_APP_OPEN;
    if(!view && !s->down && !s->blocked)return false;
    if(!valid || count>1 || (s->down && s->view!=view))s->blocked=true;
    if(!s->blocked && !s->claimed && view && (count || ending) && x>=0 && x<684 && y>=0 && y<PN_KEY_AREA_TOP){
        int cy=y>=1216?1215:y;
        if(!s->down && count){s->down=true;s->view=view;s->x=x;s->y=cy;}
        else if(s->down && swipe_action(g,s->x,s->y,x-s->x,cy-s->y,true,action))s->claimed=true;
    }
    bool consumed=s->claimed;
    if(valid && !count)*s=(pn_root_swipe_t){0};
    return consumed;
}
void pn_reader_input_cancel(pn_reader_input_t *i){if(i){i->cancelled=true;i->blocked=true;i->long_fired=false;i->last_tap=false;i->empty_samples=0;}}
static bool feed_impl(pn_reader_input_t *i,unsigned count,int x,int y,bool valid,bool ending,bool timed,uint64_t now_ms,pn_reader_action_t *out){
    if(!i || !out)return false;
    i->last_tap=false;
    if(!valid || count>1){pn_reader_input_cancel(i);return false;}
    if(!count){
        if(ending && i->down && !i->cancelled && !i->blocked && !i->long_fired && !i->empty_samples){
            int hit=region(&i->config,x,y,i->config.use_gestures);
            if(hit!=4 && hit!=5)i->cancelled=true;
            else{i->last_x=x;i->last_y=hit==5?1215:y;}
        }
        if(i->empty_samples<2)i->empty_samples++;
        if(i->empty_samples<2)return false;
        bool submit=i->down && !i->cancelled && !i->blocked && !i->long_fired;pn_reader_action_t action=PN_APP_OPEN;bool tap=false;
        if(submit){
            if(i->region==5){
                int dx=i->last_x-i->start_x,dy=i->last_y-i->start_y;
                bool vert=abs(dy)>=64 && 2*abs(dy)>=3*abs(dx);
                if(!(i->config.use_gestures && vert && dy<0 && swipe_action(&i->config.gestures,i->start_x,i->start_y,dx,dy,false,&action)))submit=false;
            }else if(i->region==4){int dx=i->last_x-i->start_x,dy=i->last_y-i->start_y;
                if(i->config.use_gestures && swipe_action(&i->config.gestures,i->start_x,i->start_y,dx,dy,false,&action)){
                    // 自定义屏幕手势已命中 / Custom screen gesture matched.
                }else if(abs(dx)<=24 && abs(dy)<=24){
                    // 仅正文内部轻点触发阅读区点按（边沿栏留给状态栏命中）/ Plain body tap honors active tap-zone layout.
                    int x0,x1,y0,y1;body_bounds(&i->config,&x0,&x1,&y0,&y1);
                    if(i->start_x<x0 || i->start_x>=x1 || i->start_y<y0 || i->start_y>=y1){submit=false;}
                    else{
                        tap=true;
                        if(i->config.use_gestures){
                            // 新版统一手势与触控区：7 套可视化触控区直接生效，不再被旧开关覆盖或反转。
                            // Unified gestures & tap zones: all 7 visual tap-zone layouts apply directly without legacy toggle overrides.
                            switch(i->config.gestures.tap_zone){
                                case PN_TAP_ZONE_TB:{
                                    int mid_y=y0+(y1-y0)/2;
                                    action=i->start_y<mid_y?PN_APP_PREVIOUS:PN_APP_NEXT;break;
                                }
                                case PN_TAP_ZONE_THREE_COL:
                                    if(i->start_x>=228 && i->start_x<456)action=PN_APP_TOOLS;
                                    else action=(i->start_x<228)?PN_APP_PREVIOUS:PN_APP_NEXT;
                                    break;
                                case PN_TAP_ZONE_ONE_HAND_R:{
                                    int mid_y=y0+(y1-y0)/2;
                                    if(i->start_x<228)action=PN_APP_PREVIOUS;
                                    else action=i->start_y<mid_y?PN_APP_PREVIOUS:PN_APP_NEXT;
                                    break;
                                }
                                case PN_TAP_ZONE_ONE_HAND_L:{
                                    int mid_y=y0+(y1-y0)/2;
                                    if(i->start_x>=456)action=PN_APP_PREVIOUS;
                                    else action=i->start_y<mid_y?PN_APP_PREVIOUS:PN_APP_NEXT;
                                    break;
                                }
                                case PN_TAP_ZONE_ALL_NEXT:
                                    action=PN_APP_NEXT;break;
                                case PN_TAP_ZONE_OFF:
                                    submit=false;break;
                                default:
                                    action=(i->start_x<342)?PN_APP_PREVIOUS:PN_APP_NEXT;break;
                            }
                        }else if(i->config.no_edge_tap){submit=false;}
                        else if(i->config.vertical_turn){
                            int mid_y=i->config.full_screen?608:588;
                            action=i->start_y<mid_y?PN_APP_PREVIOUS:PN_APP_NEXT;
                        }else{
                            bool left=i->start_x<342;
                            action=(left!=i->config.left_hand)?PN_APP_PREVIOUS:PN_APP_NEXT;
                        }
                    }
                }else if(i->config.use_gestures){
                    uint8_t st=i->config.gestures.swipe_turn;
                    if(st==PN_SWIPE_TURN_OFF)submit=false;
                    else if(st==PN_SWIPE_TURN_TB){
                        if(abs(dy)>=64 && 2*abs(dy)>=3*abs(dx))action=dy<0?PN_APP_NEXT:PN_APP_PREVIOUS;
                        else submit=false;
                    }else{
                        if(abs(dx)>=64 && 2*abs(dx)>=3*abs(dy))action=dx<0?PN_APP_NEXT:PN_APP_PREVIOUS;
                        else submit=false;
                    }
                }else if(i->config.vertical_turn){
                    if(abs(dy)>=64 && 2*abs(dy)>=3*abs(dx)){if(i->config.no_swipe)submit=false;else action=dy<0?PN_APP_NEXT:PN_APP_PREVIOUS;}
                    else submit=false;
                }else{
                    if(abs(dx)>=64 && 2*abs(dx)>=3*abs(dy)){if(i->config.no_swipe)submit=false;else action=dx<0?PN_APP_NEXT:PN_APP_PREVIOUS;}
                    else submit=false;
                }
            }else submit=false;
        }
        i->down=false;i->cancelled=false;i->blocked=false;i->long_fired=false;i->last_tap=tap;
        if(submit){*out=action;return true;}return false;
    }
    i->empty_samples=0;if(i->blocked)return false;
    bool allow_edges=i->config.use_gestures;
    int hit=region(&i->config,x,y,allow_edges);
    int cy=hit==5?1215:y;
    if(!i->down){i->down=true;i->cancelled=hit<0;i->region=hit;i->start_x=x;i->start_y=cy;i->down_ms=now_ms;i->long_fired=false;}
    else if(hit!=4 && hit!=5)i->cancelled=true;
    i->last_x=x;i->last_y=cy;
    if(timed && i->down && !i->cancelled && !i->long_fired && i->region==4){
        uint8_t lp_mode=i->config.use_gestures?i->config.gestures.long_press_mode:PN_LP_DICT;
        if(lp_mode!=PN_LP_OFF){
            int x0,x1,y0,y1;body_bounds(&i->config,&x0,&x1,&y0,&y1);
            int dx=i->last_x-i->start_x,dy=i->last_y-i->start_y;
            if(i->start_x>=x0 && i->start_x<x1 && i->start_y>=y0 && i->start_y<y1 && abs(dx)<=24 && abs(dy)<=24 && now_ms>=i->down_ms && (now_ms-i->down_ms)>=PN_READER_LONG_PRESS_MS){
                i->long_fired=true;i->cancelled=true;i->blocked=true;
                *out=(lp_mode==PN_LP_MENU)?PN_APP_LONG_PRESS_MENU:(lp_mode==PN_LP_HIGHLIGHT)?PN_APP_HIGHLIGHT:PN_APP_LOOKUP;return true;
            }
        }
    }
    return false;
}
bool pn_reader_input_feed(pn_reader_input_t *i,unsigned count,int x,int y,bool valid,pn_reader_action_t *out){
    return feed_impl(i,count,x,y,valid,false,false,0,out);
}
bool pn_reader_input_feed_timed(pn_reader_input_t *i,unsigned count,int x,int y,bool valid,uint64_t now_ms,pn_reader_action_t *out){
    return feed_impl(i,count,x,y,valid,false,true,now_ms,out);
}
bool pn_reader_input_feed_timed_ex(pn_reader_input_t *i,unsigned count,int x,int y,bool valid,bool ending,uint64_t now_ms,pn_reader_action_t *out){
    return feed_impl(i,count,x,y,valid,ending,true,now_ms,out);
}
