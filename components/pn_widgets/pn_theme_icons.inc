/* SPDX-License-Identifier: Apache-2.0
 * 侧身剪纸羊，120 × 96 设计网格。/ Profile paper-cut ram on a 120 by 96 design grid. */
static void cut_shape(const ctx_t *c,const uint8_t *points,unsigned count){
    // 按扫描线填实轮廓，交点由上到下半开计数。/ Fill outline using half-open scanline crossings.
    int low=120,high=0;
    for(unsigned i=0;i<count;i++){int v=points[2*i+1];if(v<low)low=v;if(v>high)high=v;}
    for(int y=(int)(c->y+low*c->size);y<c->y+high*c->size;y++){
        float v=(y+.5f-c->y)/c->size;
        int hits[16];unsigned n=0;
        for(unsigned i=0,j=count-1;i<count;j=i++){
            int a=points[2*j+1],b=points[2*i+1];
            if((a>v)==(b>v))continue;
            float u=points[2*j]+(v-a)*(points[2*i]-points[2*j])/(b-a);
            int x=(int)(c->x+u*c->size+.5f);
            if(n>=16)return;
            unsigned k=n++;
            while(k && hits[k-1]>x){hits[k]=hits[k-1];k--;}
            hits[k]=x;
        }
        for(unsigned i=1;i<n;i+=2)if(hits[i]>hits[i-1])
            pn_frame_rect(c->frame,hits[i-1],y,hits[i]-hits[i-1],1,c->shade);
    }
}
#define PN_CUT(C,...) do{static const uint8_t path[]={__VA_ARGS__};cut_shape(C,path,sizeof path/2);}while(0)

/// 三套图标共用语义，素纸细线、藏书票版刻、羊年剪纸。/ Shared meanings in wire, engraving and cut-paper styles.
static bool themed_icon(ctx_t *base,pn_icon_t icon){
    pn_theme_t t=pn_w_theme();
    if(t==PN_THEME_DEFAULT)return false;
    bool plain=t==PN_THEME_PLAIN,book=t==PN_THEME_BOOK,cut=t==PN_THEME_SHEEP;
    ctx_t a=*base;
    a.size/=100;
    a.stroke=a.size*(plain?5:book?7:10);
    if(a.stroke<1.4f)a.stroke=1.4f;
    base->stroke=a.stroke;
    ctx_t w=a;w.shade=a.shade==15?0:15;
    switch(icon){
    case PN_ICON_HOME:
        if(plain){
            line(&a,8,45,50,10);line(&a,50,10,92,45);
            line(&a,19,49,19,87);line(&a,19,87,81,87);line(&a,81,87,81,49);
        }else if(book){
            PN_CUT(&a,6,41,50,8,94,41,94,47,6,47);
            for(int i=0;i<4;i++)line(&a,20+20*i,53,20+20*i,79);
            line(&a,10,88,90,88);dot(&w,50,31,6);
        }else{
            PN_CUT(&a,4,31,21,37,41,21,50,6,59,21,79,37,96,31,86,46,76,48,76,80,86,80,89,90,11,90,14,80,24,80,24,48,14,46);
            PN_CUT(&w,50,32,59,40,50,48,41,40);
            box(&w,43,61,14,20,2);
        }break;
    case PN_ICON_SHELF:
        if(cut){
            PN_CUT(&a,6,16,29,16,29,85,6,85);
            PN_CUT(&a,35,9,57,9,57,85,35,85);
            PN_CUT(&a,61,21,80,16,96,80,76,85);
            w.stroke=4*a.size;
            line(&w,12,30,23,30);line(&w,41,24,51,24);line(&w,70,32,78,30);
        }else{
            box(&a,9,18,19,65,1);box(&a,32,10,20,73,1);
            PN_CUT(&a,56,20,78,14,95,80,72,86);
            PN_CUT(&w,62,24,74,21,89,76,76,79);
            if(book){
                line(&a,6,90,94,90);a.stroke=4*a.size;
                line(&a,12,33,24,33);line(&a,36,25,48,25);line(&a,36,68,48,68);
            }
        }break;
    case PN_ICON_TOC:
        if(plain){
            line(&a,10,17,10,80);line(&a,10,80,90,80);
            for(int i=0;i<3;i++)line(&a,28+18*i,18+i*4,28+20*i,67);
            line(&a,77,21,90,63);
        }else if(book){
            box(&a,19,9,62,82,1);line(&a,35,12,35,88);
            for(int i=0;i<3;i++)line(&a,12,25+25*i,26,25+25*i);
            line(&a,64,24,64,56);line(&a,52,24,52,43);
        }else{
            PN_CUT(&a,5,18,27,15,46,24,46,89,26,80,5,82);
            PN_CUT(&a,95,18,73,15,54,24,54,89,74,80,95,82);
            for(int i=0;i<2;i++){line(&w,17,34+20*i,33,39+20*i);line(&w,83,34+20*i,67,39+20*i);}
        }break;
    case PN_ICON_TRANSFER:
        if(cut){
            dot(&a,27,57,22);dot(&a,51,41,30);dot(&a,75,57,21);
            PN_CUT(&a,25,48,76,48,76,79,25,79);
            w.stroke=7*a.size;
            line(&w,50,80,50,34);line(&w,35,49,50,34);line(&w,65,49,50,34);
        }else{
            line(&a,7,42,92,9);line(&a,92,9,62,90);line(&a,62,90,7,42);
            line(&a,35,66,92,9);
            if(book)PN_CUT(&a,35,66,92,9,47,75,31,89);
        }break;
    case PN_ICON_SETTINGS:
        if(plain){
            for(int i=0;i<3;i++){int x=20+30*i,y=i==1?64:33;
                line(&a,x,10,x,y-10);line(&a,x,y+10,x,90);ring(&a,x,y,9);}
        }else if(book){
            // 版刻齿轮 / Engraved gear
            ring(&a,50,50,32);ring(&a,50,50,16);
            for(int i=0;i<8;i++){
                static const int p[][2]={{50,11},{77,23},{89,50},{77,77},{50,89},{23,77},{11,50},{23,23}};
                dot(&a,p[i][0],p[i][1],7);
            }
        }else{
            for(int i=0;i<8;i++){
                static const int p[][2]={{50,21},{71,29},{79,50},{71,71},{50,79},{29,71},{21,50},{29,29}};
                dot(&a,p[i][0],p[i][1],15);
            }
            dot(&a,50,50,31);dot(&w,50,50,20);dot(&a,50,50,9);
        }break;
    case PN_ICON_BACK:case PN_ICON_CHEVRON:case PN_ICON_ARROW:{
        bool back=icon==PN_ICON_BACK;
        if(cut){
            if(back)PN_CUT(&a,17,50,73,9,60,50,73,91);
            else PN_CUT(&a,83,50,27,9,40,50,27,91);
        }else{
            int l=back?64:36,r=100-l;
            line(&a,l,22,r,50);line(&a,r,50,l,78);
            if(plain || icon==PN_ICON_ARROW)line(&a,back?87:13,50,r,50);
            if(book)dot(&a,back?86:14,50,6);
        }break;}
    case PN_ICON_GRID:
        for(int j=0;j<2;j++)for(int i=0;i<2;i++){
            int x=11+i*45,y=11+j*45;
            if(cut)dot(&a,x+16,y+16,17);else box(&a,x,y,32,32,0);
        }break;
    case PN_ICON_LIST:
        for(int i=0;i<3;i++){
            int y=22+28*i;
            if(!plain)dot(&a,16,y,book?5:8);
            line(&a,plain?10:34,y,i==2 && !book?65:88,y);
        }break;
    case PN_ICON_TYPESET:
        if(plain){
            line(&a,14,17,86,17);line(&a,50,17,50,84);line(&a,31,84,69,84);
        }else if(book){
            box(&a,14,8,72,84,1);line(&a,32,30,68,30);line(&a,50,30,50,71);line(&a,37,71,63,71);
        }else PN_CUT(&a,9,13,91,13,91,40,75,30,59,30,59,75,73,87,27,87,41,75,41,30,25,30,9,40);
        break;
    case PN_ICON_FONT:
        line(&a,12,85,46,13);line(&a,46,13,82,85);line(&a,26,59,68,59);
        if(book){line(&a,7,86,26,86);line(&a,67,86,92,86);line(&a,52,14,87,85);}
        if(cut){line(&a,50,15,84,85);dot(&a,82,19,10);}
        break;
    case PN_ICON_LOCK:
        arc(&a,50,36,21,-1,0,12,true);line(&a,29,36,29,45);line(&a,71,36,71,45);
        if(cut){PN_CUT(&a,10,41,90,41,84,76,50,93,16,76);dot(&w,50,61,9);line(&w,50,62,50,75);}
        else{box(&a,15,45,70,43,book?1:6);if(book){line(&a,31,48,31,86);line(&a,69,48,69,86);}line(&a,50,61,50,72);}
        break;
    case PN_ICON_INFO:
        if(cut){PN_CUT(&a,50,3,97,50,50,97,3,50);dot(&w,50,32,6);line(&w,50,49,50,70);}
        else{if(book)box(&a,13,10,74,80,1);else ring(&a,50,50,40);
            dot(&a,50,31,5);line(&a,50,48,50,70);if(book)line(&a,40,70,60,70);}
        break;
    case PN_ICON_REFRESH:
        arc(&a,50,50,34,1,0,book?10:19,true);
        if(book)arc(&a,50,50,34,-1,0,10,true);
        if(cut)PN_CUT(&a,37,6,73,18,45,38);
        else if(book){line(&a,81,32,62,33);line(&a,19,68,38,67);}
        else{line(&a,58,17,44,8);line(&a,58,17,46,30);}
        break;
    case PN_ICON_WIFI:
        for(int i=0;i<(book?3:2);i++)arc(&a,50,79,book?24+16*i:28+i*24,-.707f,-.707f,6,true);
        if(cut)PN_CUT(&a,50,92,34,69,66,69);else dot(&a,50,79,6);
        break;
    case PN_ICON_SEARCH:
        ring(&a,42,42,plain?31:28);line(&a,63,63,88,88);
        if(book){line(&a,70,78,79,69);line(&a,81,89,90,80);}
        if(cut){dot(&a,44,42,9);a.stroke=15*a.size;line(&a,70,70,86,86);}
        break;
    case PN_ICON_BOOKMARK:
        if(cut){
            PN_CUT(&a,19,8,81,8,81,92,50,70,19,92);
            PN_CUT(&w,50,19,65,37,50,55,35,37);
        }else{
            line(&a,22,10,78,10);line(&a,22,10,22,88);line(&a,78,10,78,88);
            line(&a,22,88,50,67);line(&a,78,88,50,67);
            if(book){line(&a,33,11,33,73);line(&a,49,28,66,28);line(&a,49,43,66,43);}
        }break;
    case PN_ICON_IMAGE:
        box(&a,8,15,84,70,plain?0:7);dot(&a,32,35,cut?11:6);
        if(cut)PN_CUT(&a,9,79,39,49,48,57,70,32,90,62,90,81);
        else{line(&a,12,73,38,51);line(&a,38,51,65,83);line(&a,49,62,70,40);line(&a,70,40,91,64);}
        if(book)line(&a,7,94,93,94);
        break;
    case PN_ICON_FOLDER:
        if(cut){
            PN_CUT(&a,7,12,39,12,50,24,90,24,90,36,98,36,86,86,7,86);
            line(&w,20,36,75,36);
        }else{
            box(&a,9,29,82,55,plain?1:5);
            line(&a,9,29,9,16);line(&a,9,16,39,16);line(&a,39,16,50,29);
            if(book)box(&a,24,45,52,21,1);
        }break;
    case PN_ICON_MORE:
        for(int i=0;i<3;i++){
            int x=20+30*i;
            if(plain)ring(&a,x,50,6);
            else if(book)box(&a,x-6,44,12,12,1);
            else dot(&a,x,50,11);
        }break;
    case PN_ICON_THEME:
        if(a.shade!=0)return false;
        if(cut){pn_w_theme_mark(a.frame,(int)gx(&a,50),(int)gy(&a,50),(int)base->size);break;}
        if(book){pn_w_theme_mark(a.frame,(int)gx(&a,50),(int)gy(&a,50),(int)(base->size*.84f));break;}
        ring(&a,50,50,39);line(&a,50,11,50,89);break;
    case PN_ICON_PLUS:case PN_ICON_MINUS:
        line(&a,16,50,84,50);
        if(icon==PN_ICON_PLUS)line(&a,50,16,50,84);
        break;
    case PN_ICON_CHECK:case PN_ICON_CLOSE:{
        if(plain)return false;
        ctx_t *pen=&a;
        if(book)box(&a,9,9,82,82,1);
        else{
            PN_CUT(&a,26,6,74,6,94,26,94,74,74,94,26,94,6,74,6,26);
            pen=&w;
        }
        if(icon==PN_ICON_CHECK){line(pen,24,50,42,69);line(pen,42,69,76,32);}
        else if(icon==PN_ICON_CLOSE){line(pen,30,30,70,70);line(pen,30,70,70,30);}
        break;}
    case PN_ICON_IMPORT:
        if(cut)PN_CUT(&a,39,8,61,8,61,38,83,38,50,69,17,38,39,38);
        else{
            line(&a,50,9,50,64);line(&a,25,41,50,64);line(&a,75,41,50,64);
            if(book)line(&a,38,9,62,9);
        }
        line(&a,14,85,86,85);
        if(!plain){line(&a,14,67,14,85);line(&a,86,67,86,85);}
        break;
    case PN_ICON_PROGRESS:
        line(&a,10,63,90,63);
        if(plain)ring(&a,45,38,12);
        else if(book){line(&a,10,51,10,75);line(&a,90,51,90,75);box(&a,37,18,16,25,1);}
        else PN_CUT(&a,45,9,64,27,45,48,26,27);
        break;
    case PN_ICON_TRASH:
        line(&a,12,24,88,24);line(&a,40,11,60,11);
        if(cut){PN_CUT(&a,19,35,81,35,74,91,26,91);line(&w,50,47,50,75);}
        else{box(&a,24,35,52,54,1);if(book){line(&a,41,48,41,76);line(&a,59,48,59,76);}}
        break;
    case PN_ICON_LOADING:
        if(book)return false;
        if(cut){PN_CUT(&a,13,8,87,8,56,50,87,92,13,92,44,50);line(&w,36,23,64,23);}
        else arc(&a,50,50,37,1,0,19,true);
        break;
    case PN_ICON_BLUETOOTH:
        // 保留蓝牙标识的识别结构，沿用主题线宽。/ Keep the Bluetooth rune recognizable at the theme stroke weight.
        return false;
    default:return false;
    }
    return true;
}
#undef PN_CUT
