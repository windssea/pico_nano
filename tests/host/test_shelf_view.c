/* 原生页面回归：导航、密度、长名、元数据与轻量焦点。/ Native-page regression: navigation, density, long titles, metadata and subtle focus. */
#include "pn_shelf_view.h"
#include "pn_home_prefs.h"
#include "pn_stats_view.h"
#include "pn_widgets.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
int main(void){
    pn_pool_t pool;assert(!pn_pool_init(&pool,2u*1024u*1024u,NULL,NULL,NULL));
    pn_font_t font={0};pn_text_source_t source=pn_font_builtin_source();assert(pn_font_open(&font,&pool,&source,24)==PN_OK);
    uint8_t *bytes=pn_alloc(&pool,684*1216/2),*before=malloc(684*1216/2);pn_frame_t frame;
    assert(before && pn_frame_bind(&frame,bytes,684*1216/2,684,1216));
    /* 不在UI子集中的汉字必须用内置中文补字，度量与绘制同源；嵌套退出不得悬挂字体。/ Hanzi outside the UI subset uses resident Chinese with shared metrics/rendering; nested exit cannot leave dangling fonts. */
    {const uint32_t cp=0x9f9b;int32_t advance;assert(pn_font_advance(&font,cp,&advance)==PN_EMPTY);
     pn_w_font_scope_t outer={0},inner={0};assert(pn_w_font_scope_begin(&outer,&pool,NULL)==PN_OK);size_t used=pool.used;
     assert(pn_w_font_scope_begin(&inner,&pool,NULL)==PN_OK && pool.used==used);pn_w_font_scope_end(&inner);
     pn_frame_clear(&frame,15);assert(pn_w_text(&font,&frame,"\xe9\xbe\x9b",32,80,100,PN_ALIGN_LEFT)==PN_OK);memcpy(before,bytes,684*1216/2);
     pn_frame_clear(&frame,15);assert(pn_font_size(&outer.resident,24)==PN_OK && pn_font_draw(&outer.resident,&frame,cp,32*64,80,PN_FONT_GRAY)==PN_OK);
     assert(!memcmp(before,bytes,684*1216/2));pn_w_font_scope_end(&outer);pn_w_font_scope_end(&outer);}
    pn_catalog_page_t *p=calloc(1,sizeof *p);pn_shelf_covers_t *covers=calloc(1,sizeof *covers);assert(p && covers);
    p->count=24;p->total=48;p->more=true;
    for(size_t i=0;i<24;i++){snprintf(p->items[i].name,sizeof p->items[i].name,"Book %zu.epub",i);snprintf(p->items[i].path,sizeof p->items[i].path,"/books/%zu.epub",i);p->items[i].format=PN_BOOK_EPUB;}
    strcpy(p->items[0].name,"一本很长很长很长很长的中文文件名.epub");
    /* 密度与装饰不改变选择身份，也不碰游标文件名。/ Density and decoration preserve selection identity and cursor filenames. */
    for(unsigned cols=3;cols<=4;cols++)for(unsigned style=0;style<PN_SHELF_STYLE_COUNT;style++){
        pn_shelf_options_t o={.columns=cols,.style=style,.folder_label="小说",.search=true,.layout_toggle=true,.favorites_tab=true};
        unsigned capacity=style==PN_SHELF_SPINES?24:cols*3;
        assert(pn_shelf_capacity(&o)==capacity);
        assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&o)==PN_OK && font.pixels==24);
        memcpy(before,bytes,684*1216/2);
        assert(pn_shelf_render_ex(p,&font,&frame,0,false,true,covers,&o)==PN_OK);
        int pitch=cols==4?162:222,w=cols==4?134:152,h=cols==4?186:210,y0=cols==4?278:266;
        for(unsigned i=0;i<capacity;i++){
            int x=32+(cols==3?12:0)+(int)(i%cols)*pitch,y=y0+(int)(i/cols)*262;
            if(style==PN_SHELF_SPINES){
                unsigned n=capacity/3;int touches=0;
                for(int px=16;px<668;px++)if(pn_shelf_hit_ex(p,px,410+(int)(i/n)*252,&o)==(int)i)touches++;
                assert(touches>=32);continue;
            }
            assert(pn_shelf_hit_ex(p,x+24,y+100,&o)==(int)i);
            assert(pn_shelf_hit_ex(p,x+w-24,y+24,&o)==(int)i);
            assert(pn_shelf_hit_ex(p,x+w-94,y+94,&o)==(int)i);
            assert(pn_shelf_hit_ex(p,x+w-94,y+98,&o)==(int)i);
        }
        /* 焦点不改变封面像素，避免默认黑框。/ Focus leaves cover pixels untouched, avoiding a default black frame. */
        for(int y=y0;y<(style==PN_SHELF_SPINES?477:y0+h-12);y++)for(int x=40;x<32+w-10;x++)assert(pn_frame_get(&frame,x,y)==((before[y*342+x/2]>>(x%2?4:0))&15));
        assert(pn_shelf_hit_ex(p,600,190,&o)==PN_SHELF_LAYOUT && pn_shelf_hit_ex(p,560,110,&o)==-1);
        {pn_shelf_options_t no_search=o;no_search.search=false;assert(pn_shelf_hit_ex(p,560,110,&no_search)==-1);}
        assert(pn_shelf_hit_ex(p,50,190,&o)==PN_SHELF_TAB_ALL && pn_shelf_hit_ex(p,200,190,&o)==PN_SHELF_TAB_RECENT && pn_shelf_hit_ex(p,300,190,&o)==PN_SHELF_TAB_FAVORITES);
        assert(pn_shelf_hit_ex(p,600,1080,&o)==-1 && pn_shelf_hit_ex(p,100,1080,&o)==-1 && pn_shelf_hit_ex(p,460,1080,&o)==PN_SHELF_NEXT);
        assert(pn_shelf_hit_ex(p,170,100,&o)==-1);
        assert(pn_shelf_hit_ex(p,72,100,&o)==PN_SHELF_FOLDER_TOGGLE);
        pn_shelf_options_t collapsed=o;collapsed.folder_hidden=true;
        assert(pn_shelf_hit_ex(p,72,100,&collapsed)==PN_SHELF_FOLDER_TOGGLE);
        assert(pn_shelf_hit_ex(p,600,190,&collapsed)==PN_SHELF_LAYOUT);
        assert(pn_shelf_hit_ex(p,170,100,&collapsed)==-1 && pn_shelf_hit_ex(p,580,100,&collapsed)==-1);
        assert(pn_shelf_render_ex(p,&font,&frame,0,false,true,covers,&collapsed)==PN_OK);
        // 收展后的排序和总数逐像素相同，中间的目录失去点击和图像。/ Preserve both status labels pixel-for-pixel while removing the folder pixels and hit target.
        assert(pn_shelf_hit_ex(p,355,242,&o)==PN_SHELF_FOLDER && pn_shelf_hit_ex(p,355,242,&collapsed)==-1);
        int left_ink=0,right_ink=0;
        for(int y=226;y<260;y++)for(int x=24;x<654;x++){
            uint8_t gray=pn_frame_get(&frame,x,y);
            if(x<252 || x>=504){
                assert(gray==((before[y*342+x/2]>>((x&1)*4))&15));
                if(gray<12){if(x<252)left_ink++;else right_ink++;}
            }else assert(gray==15);
        }
        assert(left_ink && right_ink);
        assert(pn_shelf_render_focus(p,&font,&frame,0,1,covers,&collapsed)==PN_OK);
        memcpy(before,bytes,684*1216/2);
        assert(pn_shelf_render_ex(p,&font,&frame,1,false,true,covers,&collapsed)==PN_OK && !memcmp(before,bytes,684*1216/2));
    }
    // 检查按层优先最近、同名异路径、随机稳定、每本触区和封面槽顺序。/ Verify per-tier recency, path identity, stable random picks, touch widths and cover-slot ordering.
    pn_shelf_options_t dense={.columns=4,.style=PN_SHELF_SPINES};
    pn_recent_snapshot_t *history=calloc(1,sizeof *history);assert(history);
    p->per_page=24;
    history->count=4;
    const int recent_indices[]={21,3,7,13};
    for(unsigned j=0;j<4;j++){
        strcpy(history->items[j].path,p->items[recent_indices[j]].path);
        history->items[j].format=PN_BOOK_EPUB;
    }
    strcpy(history->items[3].path,"/other/15.epub");
    for(unsigned pass=0;pass<3;pass++){
        pn_shelf_prepare_spines(p,pass?history:NULL,1234+pass);
        assert(p->face_count==3);
        if(pass)assert(p->face_indices[0]==3 && p->face_indices[2]==21);
        for(int row=0;row<3;row++){
            assert(p->face_indices[row]/8==row);
            covers->state[row]=PN_COVER_READY;
            memset(covers->pixels[row],0x22*(row+1),PN_COVER_BYTES);
        }
        assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&dense)==PN_OK);
        int previous_center=0;
        for(int i=0;i<24;i++){
            int left=-1,width=0,row=i/8,y=410+row*252;
            for(int x=0;x<684;x++)if(pn_shelf_hit_ex(p,x,y,&dense)==i){if(left<0)left=x;width++;}
            bool open=i==p->face_indices[row];
            assert(width>=42 && (width>100)==open);
            if(open){static const uint8_t expected_face[3]={1,2,4};assert(pn_frame_get(&frame,left+width/2,y)==expected_face[row]);}
            // 中间直立书之间的连续白列须保持窄缝，包含封面两侧。/ Check the visible gap between upright books, including gaps beside a cover.
            int center=left+width/2;
            if(i%8>=2 && i%8<=6){
                bool beside_cover=open || i-1==p->face_indices[row];
                int gap=0,widest=0;
                for(int x=previous_center;x<=center;x++){
                    bool white=true;
                    for(int dy=-5;dy<=5 && white;dy++)white=pn_frame_get(&frame,x,y+dy)==15;
                    gap=white?gap+1:0;
                    if(gap>widest)widest=gap;
                }
                assert(widest<=(beside_cover?12:8) && (!beside_cover || widest>=9));
            }
            previous_center=center;
        }
        assert(pn_shelf_render_focus(p,&font,&frame,-1,23,covers,&dense)==PN_OK);
        memcpy(before,bytes,684*1216/2);
        assert(pn_shelf_render_ex(p,&font,&frame,23,false,true,covers,&dense)==PN_OK && !memcmp(before,bytes,684*1216/2));
    }
    // 隐藏时其余两位不改变像素；可见四种组合互异，展开书的整幅封面始终不变。
    // Hidden titles ignore both retained options. All visible combinations differ and leave the front cover unchanged.
    uint8_t *visible[4];
    for(unsigned i=0;i<4;i++){
        dense.landscape_appearance=pn_spine_slot(2*i+1);
        assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&dense)==PN_OK);
        if(!i)memcpy(before,bytes,684*1216/2);
        else assert(!memcmp(before,bytes,684*1216/2));
        dense.landscape_appearance=pn_spine_slot(2*i);
        assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&dense)==PN_OK);
        assert(memcmp(before,bytes,684*1216/2));
        for(unsigned j=0;j<i;j++)assert(memcmp(visible[j],bytes,684*1216/2));
        visible[i]=malloc(684*1216/2);assert(visible[i]);memcpy(visible[i],bytes,684*1216/2);
        for(int x=0;x<684;x++)if(pn_shelf_hit_ex(p,x,395,&dense)==p->face_indices[0]){
            for(int y=320;y<478;y++)assert(pn_frame_get(&frame,x,y)==((before[y*342+x/2]>>(x%2?4:0))&15));
        }
    }
    for(unsigned i=0;i<4;i++)free(visible[i]);
    // 对照隐藏题字的同一册，空标题不铺纸，短签不延伸到书脊两端。
    // Compare against bare cloth on the same spine. Empty titles leave no paper and short labels stay centered.
    for(unsigned i=0;i<3;i++){
        strcpy(p->items[1].name,i==0?".epub":i==1?"   .epub":"01-月落.epub");
        dense.landscape_appearance=pn_spine_slot(PN_SPINE_PANEL);
        assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&dense)==PN_OK);
        int first=490,last=0;
        for(int x=0;x<684;x++)if(pn_shelf_hit_ex(p,x,410,&dense)==1){
            for(int y=320;y<490;y++)if(pn_frame_get(&frame,x,y)!=((before[y*342+x/2]>>((x&1)*4))&15)){
                if(y<first)first=y;
                if(y>last)last=y;
            }
        }
        if(i<2)assert(first>last);
        else assert(first>350 && last<460 && last-first>=40 && last-first<=60);
    }
    strcpy(p->items[1].name,"Book 1.epub");
    // 书脊封面内部 100% 不透明，仅最外三像素与原书脊柔边融合。/ Spine cover stays 100% opaque inside, feathering only the outer 3 pixels.
    {
        dense.landscape_appearance=pn_spine_slot(PN_SPINE_HIDE);
        pn_frame_t strip;
        covers->spine_ready=1u<<1;
        assert(pn_shelf_spine_frame(covers,1,&strip));
        memset(strip.pixels,0x33,(size_t)strip.stride*strip.height);
        assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&dense)==PN_OK);
        int left=-1,width=0;
        for(int x=0;x<684;x++)if(pn_shelf_hit_ex(p,x,395,&dense)==1){if(left<0)left=x;width++;}
        assert(left>=0 && width>=42);
        for(int y=350;y<=440;y+=10)for(int x=left+10;x<left+width-10;x++)assert(pn_frame_get(&frame,x,y)==1);
        // 已在内存的条带也不应覆盖关闭后的原布面。/ Existing strips must not overlay the original cloth when disabled.
        dense.landscape_appearance=pn_spine_slot(PN_SPINE_HIDE|PN_SPINE_NO_COVER);
        assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&dense)==PN_OK);
        memcpy(before,bytes,684*1216/2);
        covers->spine_ready=0;
        dense.landscape_appearance=pn_spine_slot(PN_SPINE_HIDE);
        assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&dense)==PN_OK && !memcmp(before,bytes,684*1216/2));
    }
    dense.landscape_appearance=0;
    // 缺图、待提取和失败都须在封面上部绘制同一幅插图。/ Missing, pending and failed thumbnails must show the same illustration above the caption.
    const pn_cover_state_t unavailable[]={PN_COVER_NONE,PN_COVER_PENDING,PN_COVER_FAILED};
    for(size_t k=0;k<3;k++){
        covers->state[0]=unavailable[k];
        assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&dense)==PN_OK);
        if(k)assert(!memcmp(before,bytes,684*1216/2));
        else{
            memcpy(before,bytes,684*1216/2);
            int left=0;while(left<684 && pn_shelf_hit_ex(p,left,368,&dense)!=p->face_indices[0])left++;
            assert(left+100<684);unsigned shades=0;
            for(int y=349;y<407;y++)for(int x=left+20;x<left+98;x++)shades|=1u<<pn_frame_get(&frame,x,y);
            assert(__builtin_popcount(shades)>=5);
        }
    }
    // 每排最多一册在外缘向内倾斜；中间六册与正面封面上下对齐，书脊高低错落。/ Only one outer book leans inward per tier; interior books stay upright with varied heights.
    for(unsigned row=0;row<3;row++){
        unsigned inclined=0;
        int highest=1216,lowest=0;
        for(unsigned col=0;col<8;col++){
            int centers[2],index=(int)(8*row+col);
            for(int pass=0;pass<2;pass++){
                int y=(pass?484:340)+(int)row*252,first=-1,last=-1;
                for(int x=0;x<684;x++)if(pn_shelf_hit_ex(p,x,y,&dense)==index){if(first<0)first=x;last=x;}
                assert(last-first>=42);centers[pass]=(first+last)/2;
            }
            int shift=centers[0]-centers[1];
            // 相邻斜书会分走窄缝的一侧热区，直书热区中心可移动三像素。/ A leaning neighbor can shift the center of the upright book's touch halo by three pixels.
            if(abs(shift)>3){
                assert(index!=p->face_indices[row] && ((col==0 && shift>=5) || (col==7 && shift<=-5)));
                inclined++;
            }
            if(index!=p->face_indices[row]){
                int top_y=498+(int)row*252;
                while(top_y>260 && pn_shelf_hit_ex(p,centers[1],top_y-1,&dense)==index)top_y--;
                if(top_y<highest)highest=top_y;
                if(top_y>lowest)lowest=top_y;
            }
        }
        assert(inclined==1 && lowest-highest>=25);
    }
    strcpy(p->items[1].name,"这是一部长书名需要在装帧边界内省略的作品.epub");
    assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&dense)==PN_OK);memcpy(before,bytes,684*1216/2);
    strcpy(p->items[1].name,"02-这是一部长书名需要在装帧边界内省略的作品.epub");
    assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&dense)==PN_OK && !memcmp(before,bytes,684*1216/2));
    strcpy(p->items[1].name,"Book 1.epub");
    // 单层的空书位使用纸白，搁板远端的投影衰减；移动焦点后底图逐像素还原。/ Sparse slots stay paper-white, outer shadows fade and focus restores the exact plate.
    for(unsigned count=6;count<=8;count+=2){
        p->count=count;p->more=false;
        pn_shelf_prepare_spines(p,history,417);
        assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&dense)==PN_OK);
        if(count==6)for(int y=340;y<470;y+=9)assert(pn_frame_get(&frame,621,y)==15);
        for(int x=1;x<684;x+=681)for(int y=516;y<537;y++)assert(pn_frame_get(&frame,x,y)==15);
        assert(pn_frame_get(&frame,342,531)>=14);
        memcpy(before,bytes,684*1216/2);
        assert(pn_shelf_render_focus(p,&font,&frame,-1,4,covers,&dense)==PN_OK);
        assert(pn_shelf_render_focus(p,&font,&frame,4,-1,covers,&dense)==PN_OK && !memcmp(before,bytes,684*1216/2));
    }
    p->more=true;
    free(history);memset(covers,0,sizeof *covers);p->count=12;p->per_page=0;p->face_count=0;p->total=18;
    /* 娱乐不把旧书籍槽当游戏，纯像素绘制复用原帧；连续进入不增长。/ Entertainment never treats old book slots as games; pixel drawing reuses the frame without repeated growth. */
    {
        pn_shelf_options_t o={.entertainment_tab=true,.favorites_tab=true,.entertainment=1,.layout_toggle=true};
        assert(pn_shelf_hit_ex(p,460,190,&o)==PN_SHELF_TAB_ENTERTAINMENT);
        assert(pn_shelf_hit_ex(p,100,400,&o)==PN_SHELF_SUDOKU);
        assert(pn_shelf_hit_ex(p,128,408,&o)==PN_SHELF_SUDOKU && pn_shelf_hit_ex(p,342,408,&o)==PN_SHELF_SOKOBAN && pn_shelf_hit_ex(p,556,408,&o)==PN_SHELF_MINESWEEPER);
        assert(pn_shelf_hit_ex(p,128,648,&o)==PN_SHELF_NONOGRAM && pn_shelf_hit_ex(p,342,648,&o)==PN_SHELF_XIANGQI && pn_shelf_hit_ex(p,556,648,&o)==PN_SHELF_KLOTSKI && pn_shelf_hit_ex(p,128,888,&o)==PN_SHELF_TSUMEGO && pn_shelf_hit_ex(p,342,888,&o)==PN_SHELF_SCOUNDREL);
        assert(pn_shelf_hit_ex(p,500,400,&o)==PN_SHELF_MINESWEEPER);
        // 八个入口共用绘制边界，第九空位与行列间隔不可点击。/ Eight tiles share drawing bounds; the ninth empty slot and gaps are inert.
        static const int games[]={PN_SHELF_SUDOKU,PN_SHELF_SOKOBAN,PN_SHELF_MINESWEEPER,PN_SHELF_NONOGRAM,PN_SHELF_XIANGQI,PN_SHELF_KLOTSKI,PN_SHELF_TSUMEGO,PN_SHELF_SCOUNDREL};
        for(int i=0;i<8;i++){int x=36+(i%3)*214,y=304+(i/3)*240;assert(pn_shelf_hit_ex(p,x,y,&o)==games[i] && pn_shelf_hit_ex(p,x+183,y+207,&o)==games[i]);assert(pn_shelf_hit_ex(p,x-1,y+104,&o)==-1 && pn_shelf_hit_ex(p,x+184,y+104,&o)==-1);assert(pn_shelf_hit_ex(p,x+92,y-1,&o)==-1 && pn_shelf_hit_ex(p,x+92,y+208,&o)==-1);}
        assert(pn_shelf_hit_ex(p,556,888,&o)==-1);
        assert(pn_shelf_hit_ex(p,342,528,&o)==-1 && pn_shelf_hit_ex(p,342,768,&o)==-1 && pn_shelf_hit_ex(p,342,1008,&o)==-1);
        assert(pn_shelf_hit_ex(p,648,400,&o)==-1 && pn_shelf_hit_ex(p,600,190,&o)==-1 && pn_shelf_hit_ex(p,100,100,&o)==-1);
        size_t base=pool.used;
        for(unsigned pass=0;pass<4;pass++){
            o.entertainment=1;assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,NULL,&o)==PN_OK && font.pixels==24);
            o.entertainment=2;assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,NULL,&o)==PN_OK && font.pixels==24);
        }
        size_t warmed=pool.used;
        assert(pn_shelf_hit_ex(p,300,1000,&o)==PN_SHELF_ENTERTAINMENT_BACK && pn_shelf_hit_ex(p,100,400,&o)==-1);
        for(unsigned pass=0;pass<20;pass++){
            o.entertainment=1;assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,NULL,&o)==PN_OK);
            o.entertainment=2;assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,NULL,&o)==PN_OK);
        }
        assert(pool.used==warmed && pn_shelf_render_focus(p,&font,&frame,0,1,NULL,&o)==PN_UNSUPPORTED);
        printf("entertainment render pool before=%zu warm=%zu repeated=%zu peak=%zu options=%zu\n",base,warmed,pool.used,pool.peak,sizeof o);
    }
    /* 四栏不与书籍序号或翻页命令冲突。/ Four tabs cannot collide with book or paging commands. */
    assert(pn_shelf_hit(p,85,1150)==PN_SHELF_READING_HOME && pn_shelf_hit(p,256,1150)==PN_SHELF_HOME && pn_shelf_hit(p,427,1150)==PN_SHELF_TRANSFER && pn_shelf_hit(p,598,1150)==PN_SHELF_MENU);
    for(int tab=0;tab<4;tab++){assert(pn_w_navigation_hit(85+171*tab,1150)==tab);assert(pn_w_navigation(&font,&frame,(pn_navigation_t)tab)==PN_OK && font.pixels==24);}
    assert(pn_w_navigation_hit(-1,1150)==-1 && pn_w_navigation_hit(100,1103)==-1);
    pn_shelf_options_t list={.list_mode=true,.search=true};assert(pn_shelf_capacity(&list)==5);
    for(int i=0;i<5;i++){assert(pn_shelf_hit_ex(p,150,300+i*150,&list)==i);assert(pn_shelf_hit_ex(p,600,300+i*150,&list)==i);}
    assert(pn_shelf_hit_ex(p,100,1030,&list)==-1);
    // 未读、半程、末页和未知进度分别绘制空轨、半轨、满轨和空轨。/ Unread, halfway, finished and unknown progress have empty, half, full and empty rails.
    p->items[1].has_progress=true;p->items[1].progress=5000;
    p->items[2].has_progress=true;p->items[2].progress=10000;
    p->items[3].has_progress=true;p->items[3].progress=UINT16_MAX;
    assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&list)==PN_OK);
    for(int row=0;row<4;row++){
        int cover_end=268+row*150+5+112;
        int y=cover_end-4;
        assert(pn_frame_get(&frame,628,cover_end-1)!=PN_UI_PAPER);
        assert(pn_frame_get(&frame,628,cover_end)==PN_UI_PAPER);
        assert(pn_frame_get(&frame,156,y)==(row==1 || row==2?PN_UI_INK:PN_UI_SELECT));
        assert(pn_frame_get(&frame,628,y)==(row==2?PN_UI_INK:PN_UI_SELECT));
    }
    // 长书名应与单行省略的参考图相同，包括原本可容纳第二行的留白。/ Match the ellipsized reference, including the blank space below the first line.
    strcpy(covers->display[0].title,"沿着溪岸穿过旧书铺一直走到群山尽头的那条小路");
    assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&list)==PN_OK);
    memcpy(before,bytes,684*1216/2);
    pn_frame_rect(&frame,132,268,520,64,PN_UI_PAPER);
    assert(pn_font_size(&font,28)==PN_OK);
    int title_width=0;assert(pn_w_text_width(&font,covers->display[0].title,&title_width)==PN_OK && title_width>520);
    assert(pn_w_text_ex(&font,&frame,covers->display[0].title,132,296,520,PN_ALIGN_LEFT,PN_UI_INK,true)==PN_OK);
    assert(!memcmp(before,bytes,684*1216/2) && pn_font_size(&font,24)==PN_OK);
    /* 元数据改变展示，而原文件名保留。/ Metadata changes presentation while raw filenames remain untouched. */
    strcpy(covers->display[0].title,"真正的作品名");strcpy(covers->display[0].author,"测试作者");
    assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&list)==PN_OK);
    assert(!strcmp(p->items[0].name,"一本很长很长很长很长的中文文件名.epub"));
    memcpy(before,bytes,684*1216/2);covers->display[0].author[0]=0;
    assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&list)==PN_OK && memcmp(before,bytes,684*1216/2));
    /* 继续卡仅首页命中（260 px 高，扩展为 3 条最近阅读）；空记录不伪造书籍。/ Only Home exposes Continue (260 px tall, 3 recent rows); empty history invents no books. */
    p->count=4;p->total=4;p->more=false;pn_shelf_covers_set_last(covers,&p->items[0]);
    pn_shelf_options_t home={.home=true};
    for(int t=PN_THEME_PLAIN;t<PN_THEME_COUNT;t++){
        pn_w_set_theme((pn_theme_t)t);
        assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK);
        assert(pn_shelf_hit_ex(p,300,280,&home)==PN_SHELF_CONTINUE);
        assert(pn_shelf_hit_ex(p,300,342,&home)==PN_SHELF_CONTINUE);
        assert(pn_shelf_hit_ex(p,300,601,&home)==PN_SHELF_READING_STATS);
        assert(pn_shelf_hit_ex(p,300,610,&home)==PN_SHELF_READING_STATS);
        home.home_rhythm=PN_HOME_RHYTHM_MONTH;
        assert(pn_shelf_hit_ex(p,300,280,&home)==PN_SHELF_CONTINUE);
        home.home_rhythm=PN_HOME_RHYTHM_WEEK;
    }
    pn_w_set_theme(PN_THEME_DEFAULT);
    assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK && font.pixels==24);
    assert(pn_shelf_hit_ex(p,300,340,&home)==PN_SHELF_CONTINUE && pn_shelf_hit_ex(p,300,452,&home)==-1 && pn_shelf_hit_ex(p,580,780,&home)==-1);
    assert(pn_shelf_hit_ex(p,300,850,&home)==1 && pn_shelf_hit_ex(p,300,950,&home)==2 && pn_shelf_hit_ex(p,300,1040,&home)==3 && pn_shelf_hit_ex(p,300,1098,&home)==-1 && pn_shelf_hit_ex(p,300,600,&home)==PN_SHELF_READING_STATS);
    /* 轻量底栏：1px浅灰顶线，选中项浅雾圆角胶囊配纯黑图标，未选中无底框。/ Lightweight nav bar: 1 px light rule, fog pill with ink icon for active tab, plain paper behind inactive tabs. */
    assert(pn_frame_get(&frame,342,1104)==PN_UI_RULE && pn_frame_get(&frame,342,1105)==PN_UI_PAPER);
    assert(pn_frame_get(&frame,85-45,1135)==PN_UI_SURFACE && pn_frame_get(&frame,256-45,1135)==PN_UI_PAPER);
    // 新样式共用同一书目索引；空列及列间距不会打开书籍。/ The new styles retain catalog indices; empty columns and gaps never open books.
    strcpy(covers->display[1].title,"这是一本书名非常非常非常长而且不能覆盖旁边那本书的测试书");
    for(unsigned style=PN_HOME_RECENT_COVERS;style<PN_HOME_RECENT_COUNT;style++){
        home.home_recent_style=style;
        for(unsigned count=2;count<=4;count++){
            p->count=count;
            assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK);
            for(unsigned i=1;i<=3;i++){
                bool rows=style==PN_HOME_RECENT_MINIMAL;
                int x=rows?300:132+(int)(i-1)*210,y=rows?850+(int)(i-1)*94:910;
                assert(pn_shelf_hit_ex(p,x,y,&home)==(i<count?(int)i:-1));
            }
            if(style!=PN_HOME_RECENT_MINIMAL)assert(pn_shelf_hit_ex(p,236,910,&home)==-1);
        }
        assert(pn_shelf_render_focus(p,&font,&frame,-1,2,covers,&home)==PN_OK);
        memcpy(before,bytes,684*1216/2);
        assert(pn_shelf_render_ex(p,&font,&frame,2,true,false,covers,&home)==PN_OK && !memcmp(before,bytes,684*1216/2));
    }
    home.home_recent_style=PN_HOME_RECENT_SPINES;
    assert(pn_shelf_capacity(&home)==8);
    const size_t counts[]={0,1,8,8,4};
    const size_t starts[]={0,0,0,8,16};
    const size_t totals[]={0,1,20,20,20};
    font.interface_text=true;
    for(unsigned scale=0;scale<=2;scale+=2){
        pn_w_set_system_size((uint8_t)scale);
        for(size_t j=0;j<sizeof counts/sizeof counts[0];j++){
            p->count=counts[j];p->index=starts[j];p->total=totals[j];p->per_page=8;
            p->more=p->index+p->count<p->total;
            pn_shelf_prepare_home_spines(p);
            pn_shelf_covers_set_last(covers,p->count?&p->items[0]:NULL);
            assert(pn_shelf_page_cover_count(p)==(p->count?1u:0u));
            assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK && font.pixels==24);
            assert(pn_shelf_hit_ex(p,300,340,&home)==(p->count?PN_SHELF_CONTINUE:PN_SHELF_HOME));
            // 首页书脊已取消底部独立翻页按钮行，隔板下方不再命中上下页。/ Bottom pager buttons are removed on Home spines; no paging hit below the ledge.
            assert(pn_shelf_hit_ex(p,220,1090,&home)==-1 && pn_shelf_hit_ex(p,460,1090,&home)==-1);
            // 标题右侧轻量页码仅在多页时绘制，单页与空态保持纯纸白。/ Top-right page indicator renders only for multi-page shelves; single page and empty stay pure paper.
            bool has_page_ink=false;
            for(int y=774;y<802 && !has_page_ink;y++)for(int x=580;x<654;x++)if(pn_frame_get(&frame,x,y)<PN_UI_PAPER){has_page_ink=true;break;}
            assert(has_page_ink==(p->count>0 && (p->more || p->index>0)));
            if(!p->count){
                assert(pn_frame_get(&frame,342,1050)==PN_UI_PAPER);
                assert(pn_shelf_hit_ex(p,300,930,&home)==PN_SHELF_TRANSFER);
                continue;
            }
            int widths[PN_SPINES_PER_ROW]={0},last=-1;
            for(int x=0;x<684;x++){
                int hit=pn_shelf_hit_ex(p,x,950,&home);
                if(hit>=0){assert((size_t)hit<p->count && hit>=last);last=hit;widths[hit]++;}
            }
            for(size_t i=0;i<p->count;i++)assert(widths[i]>=(i?48:130));
            // 同一条隔板支撑所有图书（y=1050），板底距底栏留白清晰，焦点补绘与整页一致。/ Continuous ledge supports all books (y=1050), clear margin above nav bar, focus matches full draw.
            for(int x=28;x<656;x++)assert(pn_frame_get(&frame,x,1050)<PN_UI_PAPER);
            for(int x=28;x<656;x++)assert(pn_frame_get(&frame,x,1098)==PN_UI_PAPER);
            assert(pn_shelf_render_focus(p,&font,&frame,-1,0,covers,&home)==PN_OK);
            assert(pn_shelf_render_focus(p,&font,&frame,0,(int)p->count-1,covers,&home)==(p->count==1?PN_EMPTY:PN_OK));
            memcpy(before,bytes,684*1216/2);
            assert(pn_shelf_render_ex(p,&font,&frame,(int)p->count-1,true,false,covers,&home)==PN_OK && !memcmp(before,bytes,684*1216/2));
        }
    }
    pn_w_set_system_size(0);font.interface_text=false;
    p->count=4;p->total=4;p->index=0;p->per_page=0;p->face_count=0;pn_shelf_covers_set_last(covers,&p->items[0]);
    home.home_recent_style=PN_HOME_RECENT_LIST;home.home_rhythm=PN_HOME_RHYTHM_MONTH;
    // 未校时与零值可区分；6 行月格（56×29，间距 7×5）完整排在分隔线 y=756 上方且无灰阶图例。
    // Uncalibrated and zero-data states are distinct; 6-row month grid (56x29, 7x5 gaps) fits cleanly above y=756 without a shade legend.
    home.reading_month=(pn_reading_month_t){0};
    assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK);
    memcpy(before,bytes,684*1216/2);
    home.reading_month=(pn_reading_month_t){.month=8,.days=31,.today=28,.first_weekday=5};
    assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK && memcmp(before,bytes,684*1216/2));
    assert(pn_frame_get(&frame,218+5*63+10,544+6)==14 && pn_frame_get(&frame,218+0*63+10,544+5*34+6)==PN_UI_PAPER);
    for(unsigned days=28;days<=31;days++){
        home.reading_month=(pn_reading_month_t){.month=days<30?2:8,.days=days,.today=29<days?29:days,.first_weekday=6,.day_ms={1,300000,1200000,3600000}};
        assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK);
        assert(pn_frame_get(&frame,224,552)==PN_UI_PAPER && pn_frame_get(&frame,218+6*63+8,552)==10);
        assert(pn_frame_get(&frame,224,586)==7 && pn_frame_get(&frame,218+63+8,586)==4 && pn_frame_get(&frame,218+2*63+8,586)==1);
        for(int y=700;y<745;y++)for(int x=32;x<190;x++)assert(pn_frame_get(&frame,x,y)==PN_UI_PAPER);
        unsigned today=home.reading_month.today+5;
        assert(pn_frame_get(&frame,218+(int)(today%7)*63+24,544+(int)(today/7)*34)==PN_UI_INK);
        if(days==31)assert(pn_frame_get(&frame,218+63+8,544+5*34+8)==PN_UI_PAPER);
        assert(pn_frame_get(&frame,342,756)==10 && pn_shelf_hit_ex(p,500,626,&home)==PN_SHELF_READING_STATS);
    }
    home.home_rhythm=PN_HOME_RHYTHM_WEEK;
    /* 阅读节奏详情页、自定义主页左上角文案与顶部背景、已读标识与排序按钮。/ Reading stats view, custom Home header/banner, read badge and sort button. */
    {pn_stats_view_t sv={.summary=home.reading};strcpy(sv.date_label,"11月24日 · 周二");strcpy(sv.current_title,"测试书");
     assert(pn_stats_view_render(&sv,&font,&frame)==PN_OK && pn_stats_view_hit(80,90)==PN_STATS_BACK && pn_stats_view_hit(340,600)==-1);
     pn_shelf_options_t sorted={.search=true,.layout_toggle=true,.sort=PN_SHELF_SORT_ADDED};
     assert(pn_shelf_hit_ex(p,290,100,&sorted)==-1 && pn_shelf_hit_ex(p,440,100,&sorted)==-1 && pn_shelf_hit_ex(p,120,245,&sorted)==-1 && pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&sorted)==PN_OK);
     pn_read_marks_t *rm=calloc(1,sizeof *rm);assert(rm);rm->count=1;rm->states[0]=PN_READ_MARK_READ;strcpy(rm->paths[0],p->items[0].path);
     sorted.read_marks=rm;memcpy(before,bytes,684*1216/2);
     assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&sorted)==PN_OK && memcmp(before,bytes,684*1216/2));
     free(rm);
     uint8_t *bpx=pn_alloc(&pool,684*146/2);pn_frame_t bframe;assert(bpx && pn_frame_bind(&bframe,bpx,684*146/2,684,146));pn_frame_clear(&bframe,4);
     pn_shelf_options_t custom_home=home;custom_home.home_header="腹有诗书气自华";custom_home.home_banner=&bframe;
     /* 自定义横幅四档深浅整条统一混白，无左右渐变；原图档位逐像素保留源灰阶。
      * Custom banner applies all four shade presets uniformly across the full width; raw preserves exact source gray. */
     static const uint8_t depths[4]={PN_HOME_BANNER_DEPTH_LIGHT,PN_HOME_BANNER_DEPTH_STANDARD,PN_HOME_BANNER_DEPTH_DARK,PN_HOME_BANNER_DEPTH_RAW};
     uint8_t custom_px[4]={0},mtn_far[4]={0},mtn_near[4]={0};
     for(int d=0;d<4;d++){
         custom_home.home_banner=&bframe;custom_home.home_banner_depth=depths[d];
         custom_home.home_banner_hide_text=false;
         strcpy(custom_home.home_date,"12月12日 · 周六");
         assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&custom_home)==PN_OK);
         uint8_t left=pn_frame_get(&frame,20,60),mid=pn_frame_get(&frame,342,60),right=pn_frame_get(&frame,660,60);
         assert(left==mid && mid==right && left==pn_home_banner_shade(4,depths[d]));
         custom_px[d]=left;
         memcpy(before,bytes,684*1216/2);
         custom_home.home_banner_hide_text=true;
         assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&custom_home)==PN_OK);
         // 自定义纯色图关闭叠字后逐像素一致，横幅外画面完全相同。/ With overlays hidden, every custom banner pixel matches the shaded source and the rest of the page is identical.
         for(int y=50;y<190;y++)for(int x=0;x<684;x++)assert(pn_frame_get(&frame,x,y)==left);
         assert(!memcmp(before,bytes,50*684/2));
         assert(memcmp(before+50*684/2,bytes+50*684/2,140*684/2));
         assert(!memcmp(before+190*684/2,bytes+190*684/2,(1216-190)*684/2));
         // 三套主题共享默认横幅的逐像素结果和点击位置。/ Themed custom banners share original pixels and hit targets.
         for(int t=PN_THEME_PLAIN;t<PN_THEME_COUNT;t++){
             pn_w_set_theme((pn_theme_t)t);
             assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&custom_home)==PN_OK);
             for(int y=50;y<190;y++)for(int x=0;x<684;x++)assert(pn_frame_get(&frame,x,y)==left);
             custom_home.home_banner_hide_text=false;
             assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&custom_home)==PN_OK);
             assert(!memcmp(before,bytes,190*684/2));
             custom_home.home_banner_hide_text=true;
         }
         pn_w_set_theme(PN_THEME_DEFAULT);
         /* 默认山水同样响应四档深浅。/ Default mountains follow the same four shade presets. */
         custom_home.home_banner=NULL;
         assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&custom_home)==PN_OK);
         mtn_far[d]=pn_frame_get(&frame,468,120);mtn_near[d]=pn_frame_get(&frame,559,160);
         assert(mtn_far[d]==pn_home_banner_shade(9,depths[d]) && mtn_near[d]==pn_home_banner_shade(5,depths[d]));
     }
     assert(custom_px[0]>custom_px[1] && custom_px[1]>custom_px[2] && custom_px[2]>custom_px[3] && custom_px[3]==4);
     assert(mtn_far[0]>mtn_far[1] && mtn_far[1]>mtn_far[2] && mtn_far[2]>mtn_far[3]);
     assert(mtn_near[0]>mtn_near[1] && mtn_near[1]>mtn_near[2] && mtn_near[2]>mtn_near[3]);
     pn_free(bpx);}
    /* 全局今日/本周不混用本书today_ms；底栏保持原纯图标像素。/ Global today/week never consume book today_ms; retain the existing icon-only navigation pixels. */
    memcpy(before,bytes,684*1216/2);strcpy(home.home_date,"10月20日 · 周二");
    home.reading=(pn_reading_summary_t){.known=true,.dated=true,.weekday=1,.total_ms=36u*60000u,.today_ms=99999u*60000u,.week_ms={74u*60000u+40000u,12u*60000u+40000u}};
    assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK);
    assert(pn_frame_get(&frame,246,620)==6 && pn_frame_get(&frame,309,690)==0 && pn_frame_get(&frame,372,620)==15);
    assert(!memcmp(before+1104*342,bytes+1104*342,(1216-1104)*342));
    memcpy(before,bytes,684*1216/2);home.reading.today_ms=0;
    assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK && !memcmp(before,bytes,684*1216/2));
    // 分钟内变化不改像素；周余数进位和每日分钟变化必须可见。/ Sub-minute changes preserve pixels; weekly carry and daily-minute boundaries remain visible.
    memcpy(before,bytes,684*1216/2);home.reading.total_ms+=1000;home.reading.week_ms[1]+=1000;
    assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK && !memcmp(before,bytes,684*1216/2));
    home.reading.week_ms[1]+=20000;
    assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK && memcmp(before,bytes,684*1216/2));
    home.reading=(pn_reading_summary_t){0};home.home_date[0]=0;
    p->count=0;pn_shelf_covers_set_last(covers,NULL);
    assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK);
    assert(!strcmp(pn_home_quick_label(0),"全局排版") && !strcmp(pn_home_quick_label(3),"文件管理"));
    assert(pn_home_focus_move(p,-1,false,false)==-1);
    assert(pn_home_focus_move(p,-1,true,false)==-1);
    assert(pn_shelf_hit_ex(p,190,785,&home)==-1);
    assert(pn_shelf_hit_ex(p,490,785,&home)==-1);
    home.shortcuts=pn_home_assign(0,0,3);
    assert(home.shortcuts==0x0213 && pn_home_command(home.shortcuts,0)==PN_SHELF_QUICK_FILES);
    memcpy(before,bytes,684*1216/2);
    assert(pn_shelf_render_ex(p,&font,&frame,-1,true,false,covers,&home)==PN_OK && !memcmp(before,bytes,684*1216/2));
    for(int x=160;x<528;x++)assert(pn_shelf_hit_ex(p,x,785,&home)==-1);
    assert(pn_home_assign(home.shortcuts,0,0)==0);home.shortcuts=0;
    assert(pn_shelf_hit_ex(p,300,340,&home)==PN_SHELF_HOME && pn_shelf_hit_ex(p,300,930,&home)==PN_SHELF_TRANSFER);
    assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&list)==PN_OK);
    /* 书库目录选择弹窗：2 列 × 4 行卡片、选中项打勾高亮、长目录名省略与固定上一页/下一页翻页边界。
     * Library folder picker modal: 2x4 grid cards, checked/filled active state, long-name elision and fixed Prev/Next pagination bounds. */
    {pn_catalog_folder_t folders[13]={0};
     for(size_t i=1;i<=12;i++){
         if(i==1)strcpy(folders[i].path,"/books/出版书籍");
         else if(i==2)strcpy(folders[i].path,"/books/多主小说");
         else if(i==3)strcpy(folders[i].path,"/books/非常长非常长的中文目录名称测试省略");
         else snprintf(folders[i].path,sizeof folders[i].path,"/books/目录%zu",i);
     }
     /* 单页（<=8 项）：共 6 项，上一页/下一页均禁用，空格返回 -1，弹窗外与取消返回 CANCEL。/ Single page (6 items): Prev/Next disabled, empty slots -1, outside/Cancel dismiss. */
     pn_shelf_options_t f1={.folder_choices=folders,.folder_count=5,.folder_selected=2,.folder_focus=2,.folder_page=0,.folder_label="多主小说"};
     assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&f1)==PN_OK);
     assert(pn_shelf_hit_ex(p,10,10,&f1)==PN_SHELF_FOLDER_CANCEL && pn_shelf_hit_ex(p,342,1000,&f1)==PN_SHELF_FOLDER_CANCEL);
     assert(pn_shelf_hit_ex(p,600,390,&f1)==PN_SHELF_FOLDER_CANCEL && pn_shelf_hit_ex(p,120,390,&f1)==-1);
     for(size_t k=0;k<8;k++){
         int cx=58+(int)(k%2)*292+100,cy=450+(int)(k/2)*80+30;
         assert(pn_shelf_hit_ex(p,cx,cy,&f1)==(k<6?PN_SHELF_FOLDER_PICK+(int)k:-1));
     }
     assert(pn_shelf_hit_ex(p,180,810,&f1)==-1 && pn_shelf_hit_ex(p,480,810,&f1)==-1);
     /* 选中项（索引 2，左列第 2 行）应为浅灰填充，未选中项为白纸底。/ Selected card (index 2, row 1 col 0) uses gray fill; unselected stays white paper. */
     assert(pn_frame_get(&frame,70,540)==12 && pn_frame_get(&frame,362,540)==PN_UI_PAPER);
     /* 多页（>8 项，共 13 项 = 2 页）：第 0 页仅下一页可用，第 1 页仅上一页可用且命中页内位置 0..4。/ Multi-page (13 items = 2 pages): page 0 enables Next, page 1 enables Prev and maps slots 0..4. */
     pn_shelf_options_t f2={.folder_choices=folders,.folder_count=12,.folder_selected=9,.folder_focus=9,.folder_page=0,.folder_label="目录9"};
     assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&f2)==PN_OK);
     assert(pn_shelf_hit_ex(p,180,810,&f2)==-1 && pn_shelf_hit_ex(p,480,810,&f2)==PN_SHELF_FOLDER_NEXT);
     for(size_t k=0;k<8;k++){
         int cx=58+(int)(k%2)*292+100,cy=450+(int)(k/2)*80+30;
         assert(pn_shelf_hit_ex(p,cx,cy,&f2)==PN_SHELF_FOLDER_PICK+(int)k);
     }
     assert(pn_shelf_hit_ex(p,342,810,&f2)==-1);
     f2.folder_page=1;f2.folder_choices=folders+8;
     assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&f2)==PN_OK);
     assert(pn_shelf_hit_ex(p,180,810,&f2)==PN_SHELF_FOLDER_PREV && pn_shelf_hit_ex(p,480,810,&f2)==-1);
     for(size_t k=0;k<8;k++){
         int cx=58+(int)(k%2)*292+100,cy=450+(int)(k/2)*80+30;
         assert(pn_shelf_hit_ex(p,cx,cy,&f2)==(k<5?PN_SHELF_FOLDER_PICK+(int)k:-1));
     }
     assert(pn_shelf_hit_ex(p,342,480,&f2)==-1);
    }
    // 书库菜单触控与按键命令一致。/ Touch and keys use the same library menu commands.
    {pn_shelf_options_t vm={.layout_toggle=true,.favorites_tab=true,.search=true,.folder_hidden=true,.view_menu=true,.view_menu_focus=-1};
     assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&vm)==PN_OK && font.pixels==24);
     assert(pn_shelf_render_focus(p,&font,&frame,-1,0,covers,&vm)==PN_UNSUPPORTED);
     assert(pn_shelf_hit_ex(p,100,100,&vm)==PN_SHELF_VIEW_CANCEL);
     assert(pn_shelf_hit_ex(p,600,190,&vm)==PN_SHELF_VIEW_CANCEL);
     assert(pn_shelf_hit_ex(p,300,1150,&vm)==PN_SHELF_VIEW_CANCEL);
     assert(pn_shelf_hit_ex(p,496,268,&vm)==PN_SHELF_VIEW_GRID);
     assert(pn_shelf_hit_ex(p,496,338,&vm)==PN_SHELF_VIEW_LIST);
     assert(pn_shelf_hit_ex(p,496,378,&vm)==-1);
     const int commands[]={PN_SHELF_VIEW_GRID,PN_SHELF_VIEW_LIST,PN_SHELF_INDEX,PN_SHELF_SORT,PN_SHELF_EXCERPTS,PN_SHELF_SEARCH};
     for(int i=0;i<6;i++){
         vm.view_menu_focus=pn_shelf_view_move(&vm,false);
         assert(vm.view_menu_focus==i && pn_shelf_view_select(&vm)==commands[i]);
         assert(pn_shelf_hit_ex(p,496,268+i*70+(i>=2?10:0),&vm)==commands[i]);
         assert(pn_shelf_view_tool(&vm,commands[i])==(i>=2));
     }
     assert(pn_shelf_view_move(&vm,false)==0);
     memcpy(before,bytes,684*1216/2);
     vm.folder_hidden=false;vm.view_menu_focus=2;
     assert(pn_shelf_render_ex(p,&font,&frame,-1,false,true,covers,&vm)==PN_OK && memcmp(before,bytes,684*1216/2)!=0);
     vm.query=true;vm.list_mode=true;
     assert(pn_shelf_hit_ex(p,496,268,&vm)==-1 && pn_shelf_hit_ex(p,496,338,&vm)==PN_SHELF_VIEW_LIST && pn_shelf_hit_ex(p,496,418,&vm)==PN_SHELF_EXCERPTS);
     vm.view_menu_focus=1;assert(pn_shelf_view_move(&vm,true)==3);
     assert(!pn_shelf_view_tool(&vm,PN_SHELF_SORT) && !pn_shelf_view_tool(&vm,PN_SHELF_INDEX));
    }
    assert(pn_shelf_index_render(&font,&frame)==PN_OK && pn_shelf_index_hit(100,230)=='a' && pn_shelf_index_hit(573,980)=='<');
    pn_font_close(&font);pn_free(bytes);free(before);free(covers);free(p);assert(!pool.live && !pool.used);
    puts("home/library: four-tab navigation, 3/4/list, metadata, cursor stability, subtle focus and empty history passed");return 0;
}
