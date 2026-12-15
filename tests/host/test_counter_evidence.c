/* SPDX-License-Identifier: Apache-2.0
 * 用合成证据验证专用构建，测试不接触用户文件。/ Test a synthetic private build without touching user files.
 */
#define PN_COUNTER_EVIDENCE "587a6b0d6b1541df0a03a0510945e7664dd614de9ca9073ce5922f04f0ffd5da"
#include "../../components/pn_storage/pn_journal.c"
#include <assert.h>
#include <stdlib.h>

static void make_row(uint8_t *row,unsigned seq,unsigned ms){
    memset(row,0,188);memcpy(row,"PNJR",4);row[4]=1;row[6]=168;row[8]=(uint8_t)seq;
    memcpy(row+16,"PNRB",4);row[20]=1;row[24]=7;row[56]=(uint8_t)ms;
    put_le(row+184,crc32(row,184),4);
}
static void write_bytes(const char *name,const uint8_t *data,size_t n){
    FILE *f=fopen(name,"wb");assert(f && fwrite(data,1,n,f)==n && !fclose(f));
}
static void check_bytes(const char *name,const uint8_t *data,size_t n){
    uint8_t bytes[384];FILE *f=fopen(name,"rb");
    assert(f && fread(bytes,1,n,f)==n && !memcmp(bytes,data,n) && fgetc(f)==EOF && !ferror(f) && !fclose(f));
}
static pn_status_t stop_after_archive(bool publishing){
    if(!publishing)return PN_OK;
    static unsigned calls;
    return ++calls==1?PN_OK:PN_LIMIT;
}
int main(void){
    char root[]="/tmp/pn-counter-XXXXXX";assert(mkdtemp(root));
    char legacy[160],archive[180],bucket[96];
    snprintf(legacy,sizeof legacy,"%s/reading-07%062u.a",root,0u);
    snprintf(archive,sizeof archive,"%s.old",legacy);snprintf(bucket,sizeof bucket,"%s/rs7.a",root);
    pn_media_t media;pn_media_init(&media);assert(!pn_media_attach(&media,1));
    uint8_t pair[384]={'P','N','C','R',1},blob[204]={'P','N','C','1',204},other[188];
    make_row(pair+8,1,7);make_row(pair+196,3,11);
    memcpy(blob+16,pair+196,188);put_le(blob+8,crc32(blob+16,188),4);put_le(blob+12,crc32(blob,12),4);
    write_bytes(bucket,blob,sizeof blob);
    // 同序号但载荷不同，证据不能重用。/ Same sequence, different payload must not reuse a proof.
    make_row(other,1,8);write_bytes(legacy,other,188);
    assert(pn_journal_restore_counters(&media,root,NULL)==PN_STALE_JOB);
    check_bytes(legacy,other,188);check_bytes(bucket,blob,204);assert(access(archive,F_OK));
    write_bytes(legacy,pair+8,188);
    assert(pn_journal_restore_counters(&media,root,stop_after_archive)==PN_LIMIT);
    check_bytes(archive,pair,384);check_bytes(legacy,pair+8,188);check_bytes(bucket,blob,204);
    assert(!pn_journal_restore_counters(&media,root,NULL));assert(access(bucket,F_OK));
    check_bytes(archive,pair,384);check_bytes(legacy,pair+196,188);
    // 旧固件独立更新后，不能再次回放历史证据。/ An independent legacy update prevents replay.
    make_row(other,5,18);write_bytes(legacy,other,188);write_bytes(bucket,blob,204);
    assert(pn_journal_restore_counters(&media,root,NULL)==PN_STALE_JOB);
    check_bytes(legacy,other,188);check_bytes(archive,pair,384);
    assert(!unlink(legacy) && !unlink(bucket) && !unlink(archive) && !rmdir(root));
    return 0;
}
