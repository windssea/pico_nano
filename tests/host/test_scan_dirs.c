/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：外部扫描目录持久化、多目录最多3层递归扫描、书库筛选与文件管理目录浏览器回归测试。
 * English: Regression tests for external scan directory persistence, bounded 3-level recursive multi-dir scanning, library folder filtering, and File Manager TF directory browser.
 */
#define _POSIX_C_SOURCE 200809L
#include "pn_alloc.h"
#include "pn_cancel.h"
#include "pn_orientation.h"
#include "pn_catalog.h"
#include "pn_file_manager.h"
#include "pn_font.h"
#include "pn_frame.h"
#include "pn_scan_dirs.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void mk(const char *path){assert(mkdir(path,0755)==0);}
static void touch(const char *path,const char *content){
    FILE *f=fopen(path,"wb");assert(f);
    assert(fwrite(content,1,strlen(content),f)==strlen(content));
    assert(fclose(f)==0);
}

static bool cancel_scan(void *ctx){return ++*(unsigned *)ctx==12;}

/// 故意乱序建目录，核对全页、末页、外部目录及路径重定位。/ Create folders out of order to test full and partial pages, external roots and re-anchoring.
static void test_folder_paging(pn_media_t *media,const char *root){
    char books[256],path[512],expected[64];
    snprintf(books,sizeof books,"%s/paging",root);mk(books);
    pn_scan_dirs_t extra=pn_scan_dirs_default();
    pn_scan_dirs_set_active(&extra,root);
    pn_catalog_folders_t f={0};
    pn_media_lease_t lease={0};
    assert(pn_media_acquire(media,PN_MEDIA_READ,&lease)==PN_OK);
    assert(pn_catalog_folders_refresh(media,&lease,books,&f)==PN_OK && !f.total);
    assert(pn_catalog_folders_move(media,books,&f,PN_FOLDER_OPEN)==PN_OK);
    assert(pn_catalog_folders_pick(&f,0) && !pn_catalog_folders_pick(&f,1));
    assert(pn_catalog_folders_move(media,books,&f,PN_FOLDER_NEXT_PAGE)==PN_EMPTY);
    for(unsigned i=0;i<257;i++){
        snprintf(path,sizeof path,"%s/Group%03u",books,(i*79u)%257u+1u);mk(path);
    }
    for(unsigned i=0;i<4;i++){
        snprintf(expected,sizeof expected,"External%u",3u-i);
        snprintf(path,sizeof path,"%s/%s",root,expected);mk(path);
        assert(pn_scan_dirs_add(&extra,PN_SCAN_CAT_BOOKS,expected)==PN_OK);
    }
    pn_scan_dirs_set_active(&extra,root);
    assert(pn_catalog_folders_refresh(media,&lease,books,&f)==PN_OK && f.total==261);
    assert(pn_catalog_folders_move(media,books,&f,PN_FOLDER_OPEN)==PN_OK);
    // 取消时保留可见页及焦点，重试可继续。/ A cancelled scan preserves the visible page and focus for retry.
    unsigned calls=0;pn_cancel_scope_t scope;
    pn_cancel_enter(&scope,cancel_scan,&calls);
    assert(pn_catalog_folders_move(media,books,&f,PN_FOLDER_NEXT_PAGE)==PN_CANCELLED);
    pn_cancel_leave(&scope);
    assert(!f.focus && !strcmp(pn_catalog_folder_name(&f.items[7]),"Group007"));
    for(size_t start=0;start<=256;start+=8){
        assert(f.focus==start);
        for(size_t slot=0;slot<8 && start+slot<=f.total;slot++){
            size_t n=start+slot;
            if(!n){assert(!*f.items[slot].path);continue;}
            if(n<=257)snprintf(expected,sizeof expected,"Group%03zu",n);
            else snprintf(expected,sizeof expected,"External%zu",261-n);
            assert(!strcmp(pn_catalog_folder_name(&f.items[slot]),expected));
            assert(f.items[slot].external==(n>257?n-257:0));
        }
        assert(pn_catalog_folders_move(media,books,&f,PN_FOLDER_NEXT_PAGE)==(start==256?PN_EMPTY:PN_OK));
    }
    assert(!pn_catalog_folders_pick(&f,6) && pn_catalog_folders_pick(&f,5) && f.index==261 && f.selected.external==4);
    for(size_t start=256;start>0;start-=8){
        assert(pn_catalog_folders_move(media,books,&f,PN_FOLDER_PREV_PAGE)==PN_OK && f.focus==start-8);
        snprintf(expected,sizeof expected,"Group%03zu",start-1);
        assert(!strcmp(pn_catalog_folder_name(&f.items[7]),expected));
    }
    assert(pn_catalog_folders_move(media,books,&f,PN_FOLDER_PREV_ITEM)==PN_OK && f.focus==261);
    assert(pn_catalog_folders_move(media,books,&f,PN_FOLDER_NEXT_ITEM)==PN_OK && !f.focus);
    assert(pn_catalog_folders_move(media,books,&f,PN_FOLDER_OPEN)==PN_OK && f.focus==261);
    assert(pn_catalog_folders_move(media,books,&f,PN_FOLDER_PREV_PAGE)==PN_OK);
    assert(pn_catalog_folders_pick(&f,3) && f.index==251 && !f.selected.external);
    snprintf(path,sizeof path,"%s/Group000",books);mk(path);
    assert(pn_catalog_folders_move(media,books,&f,PN_FOLDER_OPEN)==PN_OK);
    assert(f.focus==252 && f.index==252 && !strcmp(pn_catalog_folder_name(&f.items[4]),"Group251"));
    assert(!rmdir(f.selected.path));
    assert(pn_catalog_folders_refresh(media,&lease,books,&f)==PN_OK && f.total==261 && !f.index && !*f.selected.path);
    assert(pn_media_release(media,&lease)==PN_OK && !pn_media_active(media));
}

int main(void){
    char root[]="/tmp/pn-scandirs-XXXXXX";assert(mkdtemp(root));
    char state[256],p[512];
    snprintf(state,sizeof state,"%s/state",root);mk(state);
    snprintf(p,sizeof p,"%s/piconano",root);mk(p);
    snprintf(p,sizeof p,"%s/piconano/books",root);mk(p);
    snprintf(p,sizeof p,"%s/piconano/books/SciFi",root);mk(p);
    snprintf(p,sizeof p,"%s/piconano/books/SciFi/D2",root);mk(p);
    snprintf(p,sizeof p,"%s/piconano/books/SciFi/D2/D3",root);mk(p);
    snprintf(p,sizeof p,"%s/piconano/books/SciFi/D2/D3/D4",root);mk(p);
    snprintf(p,sizeof p,"%s/piconano/fonts",root);mk(p);
    snprintf(p,sizeof p,"%s/piconano/wallpapers",root);mk(p);
    snprintf(p,sizeof p,"%s/piconano/backgrounds",root);mk(p);
    snprintf(p,sizeof p,"%s/piconano/banners",root);mk(p);
    snprintf(p,sizeof p,"%s/piconano/masks",root);mk(p);
    snprintf(p,sizeof p,"%s/piconano/.readpico",root);mk(p);
    snprintf(p,sizeof p,"%s/MyBooks",root);mk(p);
    snprintf(p,sizeof p,"%s/MyBooks/Classic",root);mk(p);
    snprintf(p,sizeof p,"%s/MyFonts",root);mk(p);
    snprintf(p,sizeof p,"%s/MyWalls",root);mk(p);
    snprintf(p,sizeof p,"%s/MyWalls/Sub",root);mk(p);
    snprintf(p,sizeof p,"%s/MyBgs",root);mk(p);
    snprintf(p,sizeof p,"%s/MyBanners",root);mk(p);
    snprintf(p,sizeof p,"%s/MyMasks",root);mk(p);

    // 放入测试文件（含深度 0/1/3 与超深度 4）/ Place files at depths 0/1/3 and beyond-limit depth 4.
    snprintf(p,sizeof p,"%s/piconano/books/A_Root.txt",root);touch(p,"a");
    snprintf(p,sizeof p,"%s/piconano/books/SciFi/B_Sub1.txt",root);touch(p,"b");
    snprintf(p,sizeof p,"%s/piconano/books/SciFi/D2/D3/C_Sub3.txt",root);touch(p,"c");
    snprintf(p,sizeof p,"%s/piconano/books/SciFi/D2/D3/D4/Z_TooDeep.txt",root);touch(p,"z");
    snprintf(p,sizeof p,"%s/piconano/.readpico/Hidden.txt",root);touch(p,"h");
    snprintf(p,sizeof p,"%s/MyBooks/D_ExtRoot.epub",root);touch(p,"d");
    snprintf(p,sizeof p,"%s/MyBooks/Classic/E_ExtSub.txt",root);touch(p,"e");
    snprintf(p,sizeof p,"%s/piconano/fonts/Def.ttf",root);touch(p,"f1");
    snprintf(p,sizeof p,"%s/MyFonts/Ext.otf",root);touch(p,"f2");
    snprintf(p,sizeof p,"%s/piconano/wallpapers/w1.png",root);touch(p,"w1");
    snprintf(p,sizeof p,"%s/MyWalls/Sub/w2.png",root);touch(p,"w2");
    snprintf(p,sizeof p,"%s/MyBgs/bg1.png",root);touch(p,"bg");
    snprintf(p,sizeof p,"%s/piconano/banners/b0.png",root);touch(p,"bn0");
    snprintf(p,sizeof p,"%s/MyBanners/b1.png",root);touch(p,"bn1");
    snprintf(p,sizeof p,"%s/piconano/masks/m0.png",root);touch(p,"mk0");
    snprintf(p,sizeof p,"%s/MyMasks/m1.png",root);touch(p,"mk1");

    /* 1. 路径安全校验与持久化 A/B 读写。/ Validation and A/B journal persistence. */
    pn_scan_dirs_t d=pn_scan_dirs_default();
    assert(!pn_scan_dirs_valid_rel(PN_SCAN_CAT_BOOKS,""));
    assert(!pn_scan_dirs_valid_rel(PN_SCAN_CAT_BOOKS,"/MyBooks"));
    assert(!pn_scan_dirs_valid_rel(PN_SCAN_CAT_BOOKS,"../etc"));
    assert(!pn_scan_dirs_valid_rel(PN_SCAN_CAT_BOOKS,".hidden"));
    assert(!pn_scan_dirs_valid_rel(PN_SCAN_CAT_BOOKS,"piconano/.readpico"));
    assert(!pn_scan_dirs_valid_rel(PN_SCAN_CAT_BOOKS,"piconano/books"));
    assert(!pn_scan_dirs_valid_rel(PN_SCAN_CAT_BOOKS,"piconano/books/SciFi"));
    assert(!pn_scan_dirs_valid_rel(PN_SCAN_CAT_BOOKS,"piconano"));
    assert(pn_scan_dirs_add(&d,PN_SCAN_CAT_BOOKS,"MyBooks")==PN_OK);
    assert(pn_scan_dirs_add(&d,PN_SCAN_CAT_BOOKS,"MyBooks")==PN_BUSY);
    assert(pn_scan_dirs_add(&d,PN_SCAN_CAT_BOOKS,"MyBooks/Classic")==PN_BUSY); // 已被 MyBooks 包含 / Already covered
    assert(pn_scan_dirs_add(&d,PN_SCAN_CAT_FONTS,"MyFonts")==PN_OK);
    assert(pn_scan_dirs_add(&d,PN_SCAN_CAT_WALLPAPERS,"MyWalls")==PN_OK);
    assert(pn_scan_dirs_add(&d,PN_SCAN_CAT_BACKGROUNDS,"MyBgs")==PN_OK);
    assert(pn_scan_dirs_add(&d,PN_SCAN_CAT_BANNERS,"MyBanners")==PN_OK);
    assert(pn_scan_dirs_add(&d,PN_SCAN_CAT_MASKS,"MyMasks")==PN_OK);
    assert(!pn_scan_dirs_valid_rel(PN_SCAN_CAT_BANNERS,"piconano/banners"));
    assert(!pn_scan_dirs_valid_rel(PN_SCAN_CAT_MASKS,"piconano/masks"));

    pn_media_t sm,tm;pn_media_init(&sm);pn_media_init(&tm);
    assert(pn_media_attach(&sm,1)==PN_OK && pn_media_attach(&tm,2)==PN_OK);
    for(unsigned c=0;c<PN_SCAN_CAT_COUNT;c++)assert(pn_scan_dirs_save_cat(&sm,state,(pn_scan_cat_t)c,&d)==PN_OK);
    pn_scan_dirs_t loaded={0};
    assert(pn_scan_dirs_load_all(&sm,state,&loaded)==PN_OK);
    assert(loaded.count[PN_SCAN_CAT_BOOKS]==1 && strcmp(loaded.dirs[PN_SCAN_CAT_BOOKS][0],"MyBooks")==0);
    assert(loaded.count[PN_SCAN_CAT_FONTS]==1 && strcmp(loaded.dirs[PN_SCAN_CAT_FONTS][0],"MyFonts")==0);
    assert(loaded.count[PN_SCAN_CAT_WALLPAPERS]==1 && strcmp(loaded.dirs[PN_SCAN_CAT_WALLPAPERS][0],"MyWalls")==0);
    assert(loaded.count[PN_SCAN_CAT_BACKGROUNDS]==1 && strcmp(loaded.dirs[PN_SCAN_CAT_BACKGROUNDS][0],"MyBgs")==0);
    assert(loaded.count[PN_SCAN_CAT_BANNERS]==1 && strcmp(loaded.dirs[PN_SCAN_CAT_BANNERS][0],"MyBanners")==0);
    assert(loaded.count[PN_SCAN_CAT_MASKS]==1 && strcmp(loaded.dirs[PN_SCAN_CAT_MASKS][0],"MyMasks")==0);
    pn_scan_dirs_set_active(&loaded,root);

    /* 2. 路径白名单与跨目录文件名解析。/ Path allowlist & filename resolution across roots/subfolders. */
    snprintf(p,sizeof p,"%s/MyBooks/Classic/E_ExtSub.txt",root);
    assert(pn_scan_dirs_path_allowed(PN_SCAN_CAT_BOOKS,p));
    snprintf(p,sizeof p,"%s/MyFonts/Ext.otf",root);
    assert(pn_scan_dirs_path_allowed(PN_SCAN_CAT_FONTS,p));
    snprintf(p,sizeof p,"%s/MyMasks/m1.png",root);
    assert(pn_scan_dirs_path_allowed(PN_SCAN_CAT_MASKS,p));
    snprintf(p,sizeof p,"%s/piconano/books/SciFi/D2/D3/D4/Z_TooDeep.txt",root);
    assert(!pn_scan_dirs_path_allowed(PN_SCAN_CAT_BOOKS,p));
    char found[PN_SCAN_PATH_MAX]={0},def_wall[PN_SCAN_PATH_MAX],def_bg[PN_SCAN_PATH_MAX],def_bn[PN_SCAN_PATH_MAX],def_mk[PN_SCAN_PATH_MAX];
    snprintf(def_wall,sizeof def_wall,"%s/piconano/wallpapers",root);
    snprintf(def_bg,sizeof def_bg,"%s/piconano/backgrounds",root);
    snprintf(def_bn,sizeof def_bn,"%s/piconano/banners",root);
    snprintf(def_mk,sizeof def_mk,"%s/piconano/masks",root);
    assert(pn_scan_dirs_find_file(PN_SCAN_CAT_WALLPAPERS,def_wall,"w2.png",found,sizeof found));
    assert(strstr(found,"MyWalls/Sub/w2.png")!=NULL);
    assert(pn_scan_dirs_find_file(PN_SCAN_CAT_BACKGROUNDS,def_bg,"bg1.png",found,sizeof found));
    assert(strstr(found,"MyBgs/bg1.png")!=NULL);
    assert(pn_scan_dirs_find_file(PN_SCAN_CAT_BANNERS,def_bn,"b1.png",found,sizeof found));
    assert(strstr(found,"MyBanners/b1.png")!=NULL);
    assert(pn_scan_dirs_find_file(PN_SCAN_CAT_MASKS,def_mk,"m1.png",found,sizeof found));
    assert(strstr(found,"MyMasks/m1.png")!=NULL);

    /* 3. 多目录递归扫描：书库（深度<=3）、字体、壁纸、背景、单目录筛选与目录列表。/ Multi-dir recursive catalog scan & folder list. */
    pn_media_lease_t lease={0};assert(pn_media_acquire(&tm,PN_MEDIA_READ,&lease)==PN_OK);
    char def_books[PN_SCAN_PATH_MAX],def_fonts[PN_SCAN_PATH_MAX];
    snprintf(def_books,sizeof def_books,"%s/piconano/books",root);
    snprintf(def_fonts,sizeof def_fonts,"%s/piconano/fonts",root);
    pn_catalog_page_t page={0};
    assert(pn_catalog_page_n(&tm,&lease,def_books,"",12,&page)==PN_OK);
    // 5 本有效书：A_Root, B_Sub1, C_Sub3, D_ExtRoot, E_ExtSub（排除超深 Z_TooDeep 与 .readpico/Hidden）。
    assert(page.total==5 && page.count==5);
    assert(strcmp(page.items[0].name,"A_Root.txt")==0 && strcmp(page.items[4].name,"E_ExtSub.txt")==0);

    pn_catalog_folders_t folders={0};
    assert(pn_catalog_folders_refresh(&tm,&lease,def_books,&folders)==PN_OK && folders.total==2);
    assert(pn_catalog_folders_move(&tm,def_books,&folders,PN_FOLDER_OPEN)==PN_OK);
    assert(!*folders.items[0].path && !strcmp(pn_catalog_folder_name(&folders.items[1]),"SciFi") && !folders.items[1].external);
    assert(!strcmp(pn_catalog_folder_name(&folders.items[2]),"MyBooks") && folders.items[2].external);
    // 按单个外部目录筛选：仅返回 MyBooks 下 2 本。/ Filtering by external folder returns only its 2 books.
    assert(pn_catalog_page_sorted_n(&tm,&lease,folders.items[2].path,NULL,PN_SHELF_SORT_NAME,NULL,NULL,false,12,&page)==PN_OK);
    assert(page.total==2 && page.count==2 && strcmp(page.items[0].name,"D_ExtRoot.epub")==0);

    // 字体/壁纸/背景/横幅/遮罩均聚合外部目录与子目录。/ Fonts, wallpapers, backgrounds, banners, masks all merge external & recursive folders.
    assert(pn_catalog_font_page(&tm,&lease,def_fonts,"",&page)==PN_OK && page.total==2);
    assert(pn_catalog_image_page(&tm,&lease,def_wall,"",&page)==PN_OK && page.total==2);
    assert(pn_catalog_image_page(&tm,&lease,def_bg,"",&page)==PN_OK && page.total==1);
    assert(pn_catalog_image_page(&tm,&lease,def_bn,"",&page)==PN_OK && page.total==2);
    assert(pn_catalog_image_page(&tm,&lease,def_mk,"",&page)==PN_OK && page.total==2);

    // 新目录按屏幕过滤，旧文件及外部目录仍可见。/ Filter artwork while retaining shared legacy and external files.
    const char *dirs[]={def_wall,def_bg,def_mk};
    for(unsigned i=0;i<3;i++){
        for(int land=0;land<2;land++){
            const char *axis=land?"landscape":"portrait";
            snprintf(p,sizeof p,"%s/%s",dirs[i],axis);mk(p);
            snprintf(p,sizeof p,"%s/%s/%s.png",dirs[i],axis,axis);touch(p,"image");
        }
        for(int land=0;land<2;land++){
            pn_ui_set_orientation(land?PN_ORIENT_LANDSCAPE_L:PN_ORIENT_PORTRAIT);
            assert(pn_catalog_image_page(&tm,&lease,dirs[i],"",&page)==PN_OK && page.total==(i==1?2u:3u));
            for(size_t j=0;j<page.count;j++)assert(!strstr(page.items[j].path,land?"/portrait/":"/landscape/"));
        }
    }
    pn_ui_set_orientation(PN_ORIENT_PORTRAIT);
    /* 4. 文件管理外部目录浏览与绘制/命中不崩溃。/ File Manager external dir browser & render/hit tests. */
    pn_file_manager_t fm;pn_file_manager_init(&fm,root,"16 GB");
    fm.scan_dirs=loaded;
    fm.view=PN_FM_VIEW_EXT_BROWSE;fm.ext_cat=PN_SCAN_CAT_BOOKS;
    assert(pn_file_manager_scan_browse(&fm,&tm,&lease)==PN_OK && fm.browse_count>=4);
    (void)pn_media_release(&tm,&lease);

    pn_pool_t pool;assert(!pn_pool_init(&pool,6u*1024u*1024u,NULL,NULL,NULL));
    uint8_t *px=calloc(342u*1216u,1);assert(px);
    pn_frame_t frame;assert(pn_frame_bind(&frame,px,342u*1216u,684,1216));
    pn_text_source_t builtin=pn_font_builtin_source();pn_font_t font={0};assert(pn_font_open(&font,&pool,&builtin,28)==PN_OK);
    fm.view=PN_FM_VIEW_ROOT;assert(pn_file_manager_render(&fm,&font,&frame)==PN_OK);
    assert(pn_file_manager_hit(&fm,200,1010)==PN_FM_EXT_OPEN);
    assert(pn_file_manager_hit(&fm,200,740)==PN_FM_CAT_BASE+PN_FM_CAT_BANNERS);
    assert(pn_file_manager_hit(&fm,200,840)==PN_FM_CAT_BASE+PN_FM_CAT_MASKS);
    fm.view=PN_FM_VIEW_EXT_LIST;assert(pn_file_manager_render(&fm,&font,&frame)==PN_OK);
    assert(pn_file_manager_hit(&fm,340,235)==PN_FM_EXT_CAT_BASE+PN_SCAN_CAT_BANNERS);
    assert(pn_file_manager_hit(&fm,560,235)==PN_FM_EXT_CAT_BASE+PN_SCAN_CAT_MASKS);
    assert(pn_file_manager_hit(&fm,200,450)==PN_FM_EXT_DEL_BASE+0);
    assert(pn_file_manager_hit(&fm,200,1000)==PN_FM_EXT_BROWSE);
    fm.view=PN_FM_VIEW_EXT_BROWSE;assert(pn_file_manager_render(&fm,&font,&frame)==PN_OK);

    // 移出配置不删原文件。/ Removing registration never deletes original files.
    assert(pn_scan_dirs_remove(&loaded,PN_SCAN_CAT_BOOKS,0)==PN_OK && loaded.count[PN_SCAN_CAT_BOOKS]==0);
    struct stat st;snprintf(p,sizeof p,"%s/MyBooks/D_ExtRoot.epub",root);assert(stat(p,&st)==0);
    test_folder_paging(&tm,root);
    pn_scan_dirs_set_active(NULL,PN_SD_MOUNT);
    pn_font_close(&font);free(px);
    return 0;
}
