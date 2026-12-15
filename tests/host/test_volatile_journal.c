/* SPDX-License-Identifier: Apache-2.0
 * 私有验收镜像仅将内部日志重定向，耗尽时保留上次值。/ Shadow internal journals only and preserve the prior value on exhaustion.
 */
#define _POSIX_C_SOURCE 200809L
#define PN_DIAG_VOLATILE 1
#include "../../components/pn_storage/pn_journal.c"
#include <assert.h>
#include <stdlib.h>
static unsigned checks;
static pn_status_t read_check(bool publishing){
    assert(!publishing);checks++;return PN_OK;
}
static void exercise_check(pn_media_t *media){
    char root[]="/tmp/pn-check-XXXXXX",path[160];assert(mkdtemp(root));
    snprintf(path,sizeof path,"%s/reading-07%062u.a",root,0u);
    uint8_t row[188]={0};memcpy(row,"PNJR",4);row[4]=1;row[6]=168;row[8]=1;
    memcpy(row+16,"PNRB",4);row[20]=1;row[24]=7;put_le(row+184,crc32(row,184),4);
    FILE *f=fopen(path,"wb");assert(f && fwrite(row,1,sizeof row,f)==sizeof row && !fclose(f));
    unsigned n=0;
    assert(!pn_journal_diag_check(media,root,read_check,&n) && n==5 && checks==5);
    uint8_t verify[188];f=fopen(path,"rb");assert(f && fread(verify,1,sizeof verify,f)==sizeof row && !fclose(f));
    assert(!memcmp(verify,row,sizeof row) && !pn_media_active(media));
    f=fopen(path,"wb");assert(f && fputc(1,f)==1 && !fclose(f));
    assert(pn_journal_diag_check(media,root,read_check,&n)==PN_CORRUPT && n==0 && !pn_media_active(media));
    assert(!unlink(path) && !rmdir(root));
}
int main(void){
    pn_media_t m;pn_media_init(&m);assert(pn_media_attach(&m,1)==PN_OK);
    exercise_check(&m);
    pn_media_lease_t lease;assert(!pn_media_acquire(&m,PN_MEDIA_WRITE,&lease));
    pn_journal_files_t f;pn_journal_io_t io;
    assert(!pn_journal_files_init(&f,&m,&lease,"/data/progress/sample.a","/data/progress/sample.b",&io));
    assert(!shadow_path(f.paths[0]) && pn_journal_diag_overlay(NULL,4096)==PN_INVALID);
    _Alignas(overlay_entry_t) uint8_t bytes[1200];assert(!pn_journal_diag_overlay(bytes,sizeof bytes));
    assert(shadow_path(f.paths[0]) && !shadow_path("/sdcard/piconano/.readpico/uploads/txn.a") &&
           !shadow_path("/data/progressX/a") && pn_journal_diag_overlay(bytes,sizeof bytes)==PN_INVALID);
    uint8_t input[500]={0},out[500];size_t size;
    assert(!io.write_sync(io.ctx,0,input,50));input[0]=1;
    assert(!io.write_sync(io.ctx,1,input,50));assert(io.write_sync(io.ctx,0,input,500)==PN_LIMIT);
    assert(!io.read(io.ctx,0,out,500,&size) && size==50 && !out[0]);
    assert(!io.read(io.ctx,1,out,500,&size) && size==50 && out[0]==1);
    assert(io.read(io.ctx,1,out,1,&size)==PN_CORRUPT);
    assert(!pn_media_release(&m,&lease) && io.write_sync(io.ctx,1,input,50)!=PN_OK);
    assert(io.read(io.ctx,1,out,500,&size)!=PN_OK);
    puts("volatile journal: prefix, separate slots, capacity and revoked lease passed");
    return 0;
}
