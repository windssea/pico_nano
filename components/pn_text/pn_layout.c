/*
 * SPDX-FileCopyrightText: 2026 pico_nano contributors
 * SPDX-License-Identifier: Apache-2.0
 * 中文：有界文本分页节点；字体度量由调用方提供。
 * English: bounded text page nodes using caller-provided font metrics.
 * 冻结：不栅格化、不分配、不保存永久页码；失败不消费reader。
 * Frozen: no rasterization, allocation or permanent page numbers; failures do not consume the reader.
 */
#include "pn_layout.h"
#include "pn_quote.h"
static pn_status_t failure(pn_text_page_t *page,pn_status_t status){page->valid=false;page->count=0;return status;}
static bool opening(uint32_t c){return c=='(' || c=='[' || c=='{' || c==0x2018 || c==0x201c || c==0x3008 || c==0x300a || c==0x300c || c==0x300e || c==0x3010 || c==0x3014 || c==0xff08;}
static bool closing(uint32_t c){return c==')' || c==']' || c=='}' || c==',' || c=='.' || c=='!' || c=='?' || c==':' || c==';' || c==0x2019 || c==0x201d || c==0x2026 || c==0x3001 || c==0x3002 || c==0x3009 || c==0x300b || c==0x300d || c==0x300f || c==0x3011 || c==0x3015 || c==0xff09 || c==0xff0c || c==0xff01 || c==0xff1a || c==0xff1b || c==0xff1f;}
static bool wide_glyph(uint32_t c){return (c>=0x2e80 && c<=0x9fff) || (c>=0xf900 && c<=0xfaff) || (c>=0xfe30 && c<=0xfe6f) || (c>=0xff00 && c<=0xffef) || (c>=0x20000 && c<=0x2fa1f) || (c>=0x2010 && c<=0x203f);}
size_t pn_layout_wrap_cut(const void *nodes,size_t begin,size_t limit,uint32_t following,pn_layout_codepoint_fn codepoint){
    for(size_t cut=limit;cut>begin;cut--){
        uint32_t left=codepoint(nodes,cut-1);
        if(!opening(left) && !closing(following) && !(pn_layout_word_char(left) && pn_layout_word_char(following)))return cut;
        following=left;
    }
    return limit;
}
static uint32_t txt_wrap_char(const void *nodes,size_t i){
    const pn_page_glyph_t *glyphs=nodes;
    return glyphs[i].source.codepoint;
}
static bool is_ws(uint32_t c){return c==' ' || c==9 || c==13 || c==0x3000;}
static bool is_zh_num(uint32_t c){
    if((c>='0' && c<='9') || (c>=0xff10 && c<=0xff19))return true;
    static const uint32_t nums[]={0x96f6,0x3007,0x4e00,0x4e8c,0x4e09,0x56db,0x4e94,0x516d,0x4e03,0x516b,0x4e5d,0x5341,0x767e,0x5343,0x4e07,0x4e24,0x58f9,0x8d30,0x53c1,0x8086,0x4f0d,0x9646,0x67d2,0x634c,0x7396,0x62fe};
    for(size_t i=0;i<sizeof nums/sizeof *nums;i++)if(c==nums[i])return true;
    return false;
}
static bool is_zh_unit(uint32_t c){
    // 章 节 回 卷 集 部 篇 幕 话 折
    return c==0x7ae0 || c==0x8282 || c==0x56de || c==0x5377 || c==0x96c6 || c==0x90e8 || c==0x7bc7 || c==0x5e55 || c==0x8bdd || c==0x6298;
}
static uint32_t ascii_low(uint32_t c){return (c>='A' && c<='Z')?(c-'A'+'a'):c;}
static bool match_ascii_word(const uint32_t *cps,size_t n,const char *word){
    size_t i=0;for(;word[i];i++)if(i>=n || ascii_low(cps[i])!=(uint32_t)(unsigned char)word[i])return false;
    return i==n || is_ws(cps[i]) || cps[i]==':' || cps[i]==0xff1a || cps[i]=='.';
}
static bool is_volume_suffix(uint32_t c){
    // 上 中 下 前 后 终 外 / Volume/part Chinese ordinal qualifiers
    return is_zh_num(c) || c==0x4e0a || c==0x4e2d || c==0x4e0b || c==0x524d || c==0x540e || c==0x7ec8 || c==0x5916;
}
static bool is_roman_or_digit(uint32_t c){
    return (c>='0' && c<='9') || (c>=0xff10 && c<=0xff19) || c=='I' || c=='V' || c=='X' || c=='L' || c=='i' || c=='v' || c=='x';
}
static bool match_ascii_numbered(const uint32_t *cps,size_t n,const char *word){
    size_t i=0;for(;word[i];i++)if(i>=n || ascii_low(cps[i])!=(uint32_t)(unsigned char)word[i])return false;
    if(i>=n || (!is_ws(cps[i]) && cps[i]!='.' && cps[i]!=':'))return false;
    while(i<n && (is_ws(cps[i]) || cps[i]=='.' || cps[i]==':'))i++;
    return i<n && is_roman_or_digit(cps[i]);
}
static bool separator(uint32_t cp);
bool pn_text_is_chapter_line(const uint32_t *cps,size_t count){
    if(!cps || !count)return false;
    size_t start=0,end=count;
    while(start<end && is_ws(cps[start]))start++;
    while(end>start && is_ws(cps[end-1]))end--;
    size_t n=end-start;
    if(n<2)return false;
    // 很长的行只在明确的“章号 + 分隔符”后视作标题。/ Require an explicit numbered prefix and separator on long lines.
    if(n>36){
        uint16_t mark;
        size_t prefix=pn_chapter_prefix(cps+start,n,&mark);
        return prefix && separator(cps[start+prefix-1]);
    }
    const uint32_t *s=cps+start;
    uint32_t last=s[n-1];
    // 排除以正文句末/分句标点结尾的行，降低误判；显式章号题名允许以右引号结尾（如“第二章 “夜雨””）。
    // Reject lines ending with prose sentence punctuation; explicit numbered titles may still end with closing quotes.
    if(last==0x3002 || last==0xff0c || last==',' || last==0xff1b || last==';')return false;
    bool ends_quote=(last==0x201d || last==0x2019 || last=='"');
    // 跳过网文常见“正文 ”前导前缀。/ Skip optional leading "正文 " prefix common in Chinese TXT novels.
    if(n>=5 && s[0]==0x6b63 && s[1]==0x6587 && (is_ws(s[2]) || s[2]==':' || s[2]==0xff1a || s[2]=='-')){
        s+=3;n-=3;while(n && is_ws(*s)){s++;n--;}
    }
    // 跳过可选前导括号【[
    if((s[0]==0x3010 || s[0]=='[') && n>=4){s++;n--;}
    if(s[0]==0x7b2c){ // 第
        size_t i=1;while(i<n && i<=8 && is_zh_num(s[i]))i++;
        if(i>1 && i<n && is_zh_unit(s[i])){
            if(!ends_quote)return true;
            return i+1<n && separator(s[i+1]);
        }
    }
    if(s[0]==0x5377 && n>=2 && is_volume_suffix(s[1])){ // 卷一 / 卷上 / 卷下
        size_t i=1;while(i<n && i<=6 && is_volume_suffix(s[i]))i++;
        if(i==n || separator(s[i]) || s[i]==0x3011 || s[i]==']')return !ends_quote || (i<n && separator(s[i]));
    }
    if(ends_quote)return false;
    // 常见中文无序号章节名（支持紧跟数字，如“番外一”“后记二”）。/ Common unnumbered CJK chapter headings (including optional trailing numerals).
    static const uint32_t kw[][2]={
        {0x5e8f,0x7ae0},{0x5e8f,0x8a00},{0x524d,0x8a00},{0x5f15,0x8a00},{0x5f15,0x5b50},
        {0x6954,0x5b50},{0x5c3e,0x58f0},{0x540e,0x8bb0},{0x756a,0x5916},{0x7ec8,0x7ae0},
        {0x9644,0x5f55},{0x81ea,0x5e8f},{0x4ee3,0x5e8f},{0x5bfc,0x8a00},{0x5bfc,0x8bfb},
        {0x5f00,0x7bc7},{0x540e,0x5e8f}
    };
    for(size_t k=0;k<sizeof kw/sizeof *kw;k++){
        if(n>=2 && s[0]==kw[k][0] && s[1]==kw[k][1]){
            if(n==2 || is_ws(s[2]) || s[2]==':' || s[2]==0xff1a || s[2]==0x3011 || s[2]==']' || s[2]==0x3001 || s[2]=='-')return true;
            if(is_zh_num(s[2])){
                size_t i=2;while(i<n && i<=6 && is_zh_num(s[i]))i++;
                if(i==n || separator(s[i]) || s[i]==0x3011 || s[i]==']')return true;
            }
        }
    }
    if(s[0]==0x5e8f && n>=2 && is_zh_num(s[1])){ // 序一 / 序二
        size_t i=1;while(i<n && i<=4 && is_zh_num(s[i]))i++;
        if(i==n || separator(s[i]))return true;
    }
    if(match_ascii_word(s,n,"chapter") || match_ascii_word(s,n,"prologue") || match_ascii_word(s,n,"epilogue") ||
       match_ascii_word(s,n,"appendix") || match_ascii_numbered(s,n,"part") || match_ascii_numbered(s,n,"section") || match_ascii_numbered(s,n,"book"))return true;
    return false;
}
static int numeral_digit(uint32_t cp){
    if(cp>='0' && cp<='9')return (int)(cp-'0');
    if(cp>=0xff10 && cp<=0xff19)return (int)(cp-0xff10);
    static const uint32_t digits[]={0x96f6,0x4e00,0x4e8c,0x4e09,0x56db,0x4e94,0x516d,0x4e03,0x516b,0x4e5d};
    static const uint32_t formal[]={0x3007,0x58f9,0x8d30,0x53c1,0x8086,0x4f0d,0x9646,0x67d2,0x634c,0x7396};
    for(unsigned i=0;i<10;i++)if(cp==digits[i] || cp==formal[i])return (int)i;
    return cp==0x4e24?2:-1;
}
static bool separator(uint32_t cp){
    return is_ws(cp) || cp==':' || cp==0xff1a || cp=='.' || cp==0x3001 || cp=='-' || cp==0x2014;
}
size_t pn_chapter_prefix(const uint32_t *chars,size_t count,uint16_t *mark){
    if(!mark)return 0;
    *mark=PN_CHAPTER_PLAIN_START;
    if(!chars)return 0;
    size_t i=0;while(i<count && is_ws(chars[i]))i++;
    if(i==count)return 0;
    bool chinese=chars[i]==0x7b2c;
    if(chinese)i++;
    else{
        if(!match_ascii_word(chars+i,count-i,"chapter"))return 0;
        i+=7;while(i<count && is_ws(chars[i]))i++;
    }
    size_t begin=i;
    int total=0,part=0,previous_unit=10000;
    for(;i<count;i++){
        uint32_t cp=chars[i];int digit=numeral_digit(cp);
        if(digit>=0){part=part*10+digit;if(part>9999)return 0;continue;}
        int unit=(cp==0x5341 || cp==0x62fe)?10:cp==0x767e?100:cp==0x5343?1000:0;
        if(!chinese || !unit)break;
        if(unit>=previous_unit || part>9)return 0;
        total+=(part?part:1)*unit;part=0;previous_unit=unit;
    }
    if(begin==i || total+part>9999)return 0;
    if(chinese){if(i==count || !is_zh_unit(chars[i]))return 0;i++;}
    else if(i<count && !separator(chars[i]))return 0;
    while(i<count && separator(chars[i]))i++;
    *mark=(uint16_t)(2+total+part);
    if(i==count){*mark|=PN_CHAPTER_KEEP_NUMBER;return 0;}
    return i;
}
void pn_chapter_label(const uint32_t *chars,size_t count,char out[PN_CHAPTER_LABEL_BYTES]){
    size_t i=0,n=0;
    if(count>PN_CHAPTER_PREFIX_LIMIT)count=PN_CHAPTER_PREFIX_LIMIT;
    while(i<count && is_ws(chars[i]))i++;
    while(count>i && separator(chars[count-1]))count--;
    // 可识别的章号字符均在基本多文种平面。/ Recognized ordinal characters all fit in the BMP.
    for(;i<count;i++){
        uint32_t cp=chars[i];
        if(cp<0x80)out[n++]=(char)cp;
        else if(cp<0x800){out[n++]=(char)(0xc0|(cp>>6));out[n++]=(char)(0x80|(cp&63));}
        else if(cp<=0xffff){out[n++]=(char)(0xe0|(cp>>12));out[n++]=(char)(0x80|((cp>>6)&63));out[n++]=(char)(0x80|(cp&63));}
    }
    out[n]=0;
}
static int chapter_gap_px(int base_gap,uint8_t mode){
    if(mode==1)return base_gap/2;
    if(mode==2)return base_gap*3/2;
    if(mode==3)return base_gap*2;
    return base_gap;
}
static void align_line(pn_page_glyph_t *glyphs,size_t line_start,size_t cut,int width,int pad,uint8_t align){
    if(align<2 || cut<=line_start)return;
    size_t vis_start=line_start,vis_end=cut;
    while(vis_start<vis_end && (is_ws(glyphs[vis_start].source.codepoint) || pn_chapter_hidden(glyphs[vis_start].chapter_mark) || glyphs[vis_start].advance_64<=0))vis_start++;
    while(vis_end>vis_start && (glyphs[vis_end-1].source.codepoint==10 || is_ws(glyphs[vis_end-1].source.codepoint) || glyphs[vis_end-1].advance_64<=0))vis_end--;
    if(vis_end<=vis_start)return;
    int32_t left=glyphs[vis_start].x_64,right=glyphs[vis_end-1].x_64+glyphs[vis_end-1].advance_64;
    int32_t span=right-left,shift=0;
    if(align==2)shift=((width+pad)*64-span)/2-left;
    else if(align==3)shift=width*64-right;
    if(left+shift<pad*64)shift=pad*64-left;
    for(size_t i=vis_start;i<vis_end;i++)glyphs[i].x_64+=shift;
}
/// 有界前瞻识别段首，超长章名由明确的章号分隔符确定。/ Use bounded lookahead and a separated ordinal to identify long headings.
static bool peek_txt_chapter(const pn_text_reader_t *reader,uint64_t *split,uint16_t *mark,uint64_t *title){
    pn_text_reader_t p=*reader;uint32_t buf[PN_CHAPTER_PREFIX_LIMIT];uint64_t ends[PN_CHAPTER_PREFIX_LIMIT];size_t n=0;
    if(split)*split=0;
    *mark=PN_CHAPTER_PLAIN_START;*title=0;
    while(n<PN_CHAPTER_PREFIX_LIMIT){
        pn_text_char_t ch;pn_status_t st=pn_text_next(&p,&ch);
        if(st==PN_EMPTY)break;
        if(st!=PN_OK)return false;
        if(ch.codepoint==10)break;
        ends[n]=ch.end;buf[n++]=ch.codepoint;
    }
    if(!pn_text_is_chapter_line(buf,n))return false;
    size_t prefix=pn_chapter_prefix(buf,n,mark);
    if(prefix)*title=ends[prefix-1];
    if(split && prefix)*split=*title;
    return true;
}

#define QUOTE_SCAN_BYTES 8192u
#define QUOTE_SPANS 32u
typedef struct {uint64_t begin,end;} quote_span_t;
typedef struct {quote_span_t span[QUOTE_SPANS];unsigned count;} quote_spans_t;
typedef struct {
    pn_text_reader_t probe; ///< 引文前瞻独立于分页器的原始游标 / Quote lookahead is independent of the pagination cursor
    uint64_t line,opening,begin; ///< 扫描行首、开引号偏移、引文内容偏移 / Scan line start, delimiter offset, and content offset
    uint32_t previous; ///< 只用于区分直引号和单位标记 / Used only to distinguish straight openers from unit marks
    pn_quote_pair_t pair; ///< 当前尚待确认的引号 / Quotation awaiting a matching delimiter
    quote_span_t crossing; ///< 已确认并跨入下一段的引文 / Confirmed span extending into the next paragraph
} quote_scan_t;

/// 从当前页之前的有效段首恢复配对上下文，包括从中间冷启动。/ Recover pairing context from a preceding source line, including cold opens in the middle.
static pn_status_t quote_scan_start(quote_scan_t *scan,const pn_text_reader_t *line){
    scan->probe=*line;
    uint64_t offset=line->cursor-line->content_begin;
    if(offset<=QUOTE_SCAN_BYTES)scan->probe.cursor=line->content_begin;
    else{
        scan->probe.cursor-=QUOTE_SCAN_BYTES;
        uint64_t anchor;
        pn_status_t status=pn_text_line_begin(&scan->probe,QUOTE_SCAN_BYTES,&anchor);
        if(status!=PN_OK && status!=PN_EMPTY)return status;
        scan->probe.cursor=status==PN_OK?anchor:line->cursor;
    }
    scan->line=scan->probe.cursor;
    return PN_OK;
}

/// 跨软换行和原文分段确认闭引号；只把有交集的已配对区间交给当前排版行。/ Confirm closing delimiters across paragraph breaks, passing only matched spans that intersect the current source line.
static pn_status_t scan_quotes(quote_scan_t *scan,uint64_t line,quote_spans_t *out){
    out->count=0;
    if(scan->crossing.end>line)out->span[out->count++]=scan->crossing;
    while(scan->line<=line || scan->pair.depth){
        if(scan->pair.depth && scan->probe.cursor-scan->opening>=QUOTE_SCAN_BYTES){
            scan->pair.depth=0;
            if(scan->line>line)break;
        }
        if(!scan->pair.depth && scan->probe.cursor>=line && scan->probe.cursor-line>=QUOTE_SCAN_BYTES)break;
        pn_text_char_t ch;
        pn_status_t status=pn_text_next(&scan->probe,&ch);
        if(status==PN_EMPTY)return PN_OK;
        if(status!=PN_OK)return status;
        if(!scan->pair.depth){
            if(pn_quote_pair_open(&scan->pair,ch.codepoint,scan->previous)){
                scan->opening=ch.begin;
                scan->begin=ch.end;
            }
        }else if(pn_quote_pair_close(&scan->pair,ch.codepoint) && ch.begin>scan->begin && ch.begin>line){
            scan->crossing=(quote_span_t){scan->begin,ch.begin};
            if(out->count<QUOTE_SPANS)out->span[out->count++]=scan->crossing;
        }
        scan->previous=ch.codepoint;
        if(ch.codepoint==10)scan->line=ch.end;
    }
    return PN_OK;
}

static bool in_quote(const quote_spans_t *quotes,uint64_t offset){
    for(unsigned i=0;i<quotes->count && offset>=quotes->span[i].begin;i++)if(offset<quotes->span[i].end)return true;
    return false;
}
/// 自动折行两端对齐：保持英文单词完整，均分右侧余量使各行右沿齐平。
/// Full-justify wrapped lines: keep Latin words intact and distribute right slack so every wrapped line ends flush.
static void justify_line(pn_page_glyph_t *glyphs,size_t line_start,size_t cut,int width){
    size_t vis_end=cut;
    while(vis_end>line_start && (glyphs[vis_end-1].source.codepoint==' ' || glyphs[vis_end-1].source.codepoint==9 || glyphs[vis_end-1].source.codepoint==10 || glyphs[vis_end-1].advance_64<=0))vis_end--;
    if(vis_end<=line_start+1)return;
    size_t first=line_start,last=vis_end-1;
    while(first<last && (glyphs[first].source.codepoint==' ' || glyphs[first].source.codepoint==9 || glyphs[first].source.codepoint==0x3000 || glyphs[first].advance_64<=0))first++;
    if(first>=last)return;
    int32_t line_right=glyphs[last].x_64+glyphs[last].advance_64;
    int32_t extra=width*64-line_right;
    if(extra<=0 || extra>width*32)return;
    bool has_wide=false;
    for(size_t i=first;i<=last;i++)if(glyphs[i].advance_64>0 && wide_glyph(glyphs[i].source.codepoint)){has_wide=true;break;}
    size_t gaps=0,prev_idx=first;
    for(size_t i=first+1;i<=last;i++){
        if(glyphs[i].advance_64<=0)continue;
        uint32_t prev=glyphs[prev_idx].source.codepoint,curr=glyphs[i].source.codepoint;
        if(has_wide?!(pn_layout_word_char(prev) && pn_layout_word_char(curr)):(prev==' ' || prev==9))gaps++;
        prev_idx=i;
    }
    if(!gaps)return;
    size_t seen=0;
    prev_idx=first;
    for(size_t i=first+1;i<=last;i++){
        if(glyphs[i].advance_64>0){
            uint32_t prev=glyphs[prev_idx].source.codepoint,curr=glyphs[i].source.codepoint;
            if(has_wide?!(pn_layout_word_char(prev) && pn_layout_word_char(curr)):(prev==' ' || prev==9))seen++;
            prev_idx=i;
        }
        if(seen)glyphs[i].x_64+=(int32_t)(((int64_t)extra*(int64_t)seen+(int64_t)gaps/2)/(int64_t)gaps);
    }
}
/// 探测到第一个放不下的字即可确定整栏版式。/ Stop measuring as soon as a title exceeds the short design.
static pn_status_t title_width_mode(const pn_text_reader_t *reader,const pn_layout_t *layout,const pn_font_metrics_t *metrics,
                                    uint64_t title,bool *wide){
    pn_chapter_insets_t box=pn_chapter_row_insets(layout->chapter_style,layout->width,false);
    int32_t room=(layout->width-box.left-box.right)*64;
    pn_text_reader_t look=*reader;if(title)look.cursor=title;
    *wide=false;
    while(look.cursor<look.source.size){
        pn_text_char_t ch;pn_status_t s=pn_text_next(&look,&ch);
        if(s==PN_EMPTY || (s==PN_OK && ch.codepoint==10))break;
        if(s!=PN_OK)return s;
        int32_t advance=0;s=(metrics->heading_advance?metrics->heading_advance:metrics->advance)(metrics->ctx,ch.codepoint,&advance);
        if(s!=PN_OK)return s;
        if(advance>room){*wide=true;break;}
        room-=pn_layout_tracked_advance(advance,layout->letter_spacing_64);
    }
    return PN_OK;
}
pn_status_t pn_text_paginate_ending_at(pn_text_reader_t *reader,const pn_layout_t *layout,
    const pn_font_metrics_t *metrics,bool paragraph,uint64_t end,pn_text_page_t *page) {
    if(!page)return PN_INVALID;
    page->valid=false;page->count=0;
    if(!reader || !reader->source.read_at || end<reader->cursor || end>reader->source.size || !layout || !metrics || !metrics->advance || !page->glyphs ||
        !page->capacity || page->capacity>PN_PAGE_GLYPHS_MAX || layout->width<1 || layout->width>4096 ||
        layout->height<1 || layout->height>4096 || layout->line_height<1 || layout->line_height>layout->height ||
        layout->ascent<0 || layout->ascent>layout->line_height || layout->indent<0 || layout->indent>=layout->width ||
        layout->paragraph_gap<0 || layout->paragraph_gap>4096 || layout->letter_spacing_64<-2048 || layout->letter_spacing_64>4096)return PN_INVALID;
    pn_text_reader_t work=*reader;page->begin=work.cursor;
    int y=0;
    int h_lh=(metrics->heading_line_height>0 && metrics->heading_line_height<=layout->height)?metrics->heading_line_height:layout->line_height;
    int h_asc=(metrics->heading_ascent>0 && metrics->heading_ascent<=h_lh)?metrics->heading_ascent:layout->ascent;
    int q_lh=metrics->quote_line_height>0?metrics->quote_line_height:layout->line_height;
    if(q_lh>layout->height)q_lh=layout->height;
    int q_asc=metrics->quote_ascent>0 && metrics->quote_ascent<=q_lh?metrics->quote_ascent:layout->ascent;
    pn_text_reader_t line=work;
    bool known_line=paragraph;
    if(!paragraph && (metrics->quote_advance || layout->chapter_style)){
        pn_status_t s=pn_text_line_begin(&work,QUOTE_SCAN_BYTES,&line.cursor);
        if(s!=PN_OK && s!=PN_EMPTY)return failure(page,s);
        known_line=s==PN_OK;
    }
    pn_chapter_insets_t ornament=pn_chapter_insets(layout->chapter_style,layout->width);
    uint64_t split=0,title=0,start=line.cursor;uint16_t mark=0;
    bool in_heading=(paragraph || layout->chapter_style) && known_line && layout->chapter_style_txt && peek_txt_chapter(&line,layout->chapter_style<=PN_CHAPTER_RAIL?&split:NULL,&mark,&title);
    quote_spans_t quotes={0};
    quote_scan_t quote_scan={0};
    if(metrics->quote_advance && known_line){
        pn_status_t s=quote_scan_start(&quote_scan,&line);
        if(s==PN_OK)s=scan_quotes(&quote_scan,line.cursor,&quotes);
        if(s!=PN_OK)return failure(page,s);
        if(in_heading)quotes.count=0;
    }
    int cur_lh=in_heading?h_lh:quotes.count?q_lh:layout->line_height;
    int cur_asc=in_heading?h_asc:quotes.count?q_asc:layout->ascent;
    bool decorated=layout->chapter_style>PN_CHAPTER_RAIL;
    const pn_press_geometry_t *plate=pn_press_geometry(layout->chapter_style);
    pn_press_geometry_t broad=pn_chapter_wide_plate(layout->chapter_style);
    bool wide=false;
    if(plate && in_heading){
        pn_status_t s=title_width_mode(&line,layout,metrics,title,&wide);if(s!=PN_OK)return failure(page,s);
    }
    pn_chapter_insets_t opener=plate?pn_press_opening(wide?&broad:plate,layout->width,h_asc,h_lh):ornament;
    if(in_heading)ornament=opener;
    uint8_t heading_align=pn_chapter_alignment(layout->chapter_style,layout->chapter_align);
    int tail=in_heading && plate?opener.bottom:0;
    int lead=in_heading && decorated?ornament.top:0;
    cur_lh+=lead+tail;cur_asc+=lead;
    int band_y=y;
    if(wide && in_heading)ornament=pn_chapter_flow_row(layout->chapter_style,layout->width,lead,h_lh);
    int pad=in_heading?ornament.left:0;
    int width=layout->width-(in_heading?ornament.right:0);
    int32_t x=(paragraph && !in_heading)?layout->indent*64:pad*64;
    size_t line_start=0;bool next_paragraph=paragraph;
    bool leading=paragraph && !in_heading && layout->indent && layout->compact_paragraphs;
    int last_bottom=0;
    while(work.cursor<end && y+cur_lh<=layout->height) {
        pn_text_char_t character;pn_status_t status=pn_text_next(&work,&character);
        if(status==PN_EMPTY)break;
        if(status!=PN_OK)return failure(page,status);
        if(character.end>end)return failure(page,PN_INVALID);
        if(split && character.begin==split && page->count>line_start){
            align_line(page->glyphs,line_start,page->count,width,pad,heading_align);
            work.cursor=character.begin;split=0;
            y+=cur_lh;x=pad*64;line_start=page->count;
            continue;
        }
        bool quoted=character.codepoint!=10 && quotes.count && in_quote(&quotes,character.begin);
        int32_t advance=0;
        uint16_t tag=0;
        if(decorated && in_heading){
            if(character.begin==start)tag=mark;
            else if(character.begin<title)tag=PN_CHAPTER_PREFIX;
            else if(!page->count)tag=PN_CHAPTER_PLAIN_START;
        }
        bool indent_space=leading && (character.codepoint==' ' || character.codepoint==9 || character.codepoint==0x3000 || character.codepoint==0xa0);
        bool hidden=pn_chapter_hidden(tag) || indent_space;
        if(character.codepoint!=10 && !hidden){
            pn_status_t (*adv_fn)(void *,uint32_t,int32_t *)=(in_heading && metrics->heading_advance)?metrics->heading_advance:quoted?metrics->quote_advance:metrics->advance;
            status=adv_fn(metrics->ctx,character.codepoint,&advance);if(status!=PN_OK)return failure(page,status);
        }
        if(advance<0)return failure(page,PN_INVALID);
        if(advance>(width-pad)*64)return failure(page,PN_LIMIT);
        if(page->count>line_start && x>width*64-advance && pn_layout_hang_space(txt_wrap_char(page->glyphs,page->count-1),character.codepoint)){
            if(x>width*64)x=width*64;
            advance=width*64-x;
        }
        if(character.codepoint!=10 && x>width*64-advance) {
            if(page->count==line_start)return failure(page,PN_LIMIT);
            size_t cut=pn_layout_wrap_cut(page->glyphs,line_start,page->count,character.codepoint,txt_wrap_char);
            if(in_heading && wide)for(size_t i=line_start;i+1<page->count;i++){
                pn_page_glyph_t *g=&page->glyphs[i];
                if(g->x_64>=pad*64+(width-pad)*20 && pn_chapter_phrase_break(layout->chapter_style,g->source.codepoint))cut=i+1;
            }
            work.cursor=cut<page->count?page->glyphs[cut].source.begin:character.begin;
            if(in_heading)align_line(page->glyphs,line_start,cut,width,pad,heading_align);
            else justify_line(page->glyphs,line_start,cut,layout->width);
            page->count=cut;y+=cur_lh-tail;cur_lh-=lead;cur_asc-=lead;lead=0;
            if(in_heading && wide){
                ornament=pn_chapter_flow_row(layout->chapter_style,layout->width,y-band_y,h_lh);
                pad=ornament.left;width=layout->width-ornament.right;
            }
            x=pad*64;line_start=page->count;next_paragraph=false;
            continue;
        }
        if(page->count==page->capacity){if(layout->compact_paragraphs){work.cursor=character.begin;break;}return failure(page,PN_LIMIT);}
        uint8_t role=in_heading?(wide?PN_TXT_WIDE_HEADING:1u):0u;
        page->glyphs[page->count]=(pn_page_glyph_t){character,x,y+cur_asc,advance,role,quoted?1u:0u,tag};
        page->count++;
        if(!indent_space && (advance>0 || character.codepoint==10))leading=false;
        if(character.codepoint!=10 && !indent_space && advance>0)last_bottom=y+cur_lh;
        if(character.codepoint!=10 && !indent_space)x+=pn_layout_tracked_advance(advance,layout->letter_spacing_64);
        next_paragraph=false;
        if(character.codepoint==10){
            // 原文空行仅作分段，不再与用户段距叠加；保留换行节点及字节范围。/ Blank source lines mark paragraphs without stacking onto user spacing; retain newline nodes and byte ranges.
            bool blank=layout->compact_paragraphs && !in_heading;
            for(size_t i=line_start;blank && i+1<page->count;i++){uint32_t c=page->glyphs[i].source.codepoint;if(page->glyphs[i].advance_64>0 && c!=' ' && c!=9 && c!=0x3000)blank=false;}
            if(in_heading){
                align_line(page->glyphs,line_start,page->count,width,pad,heading_align);
                y+=cur_lh+chapter_gap_px(layout->paragraph_gap,layout->chapter_gap);
            }else if(!blank)y+=cur_lh+layout->paragraph_gap;
            next_paragraph=true;
            split=0;start=work.cursor;
            in_heading=layout->chapter_style_txt && peek_txt_chapter(&work,layout->chapter_style<=PN_CHAPTER_RAIL?&split:NULL,&mark,&title);
            quotes.count=0;
            if(metrics->quote_advance){
                if(!known_line){status=quote_scan_start(&quote_scan,&work);known_line=status==PN_OK;}
                if(status==PN_OK)status=scan_quotes(&quote_scan,work.cursor,&quotes);
                if(status!=PN_OK)return failure(page,status);
                if(in_heading)quotes.count=0;
            }
            cur_lh=in_heading?h_lh:quotes.count?q_lh:layout->line_height;
            cur_asc=in_heading?h_asc:quotes.count?q_asc:layout->ascent;
            if(plate && in_heading){
                status=title_width_mode(&work,layout,metrics,title,&wide);if(status!=PN_OK)return failure(page,status);
                opener=pn_press_opening(wide?&broad:plate,layout->width,h_asc,h_lh);
            }else if(!in_heading)wide=false;
            ornament=opener;tail=in_heading && plate?opener.bottom:0;
            lead=in_heading && decorated?ornament.top:0;cur_lh+=lead+tail;cur_asc+=lead;
            band_y=y;
            if(in_heading && wide)ornament=pn_chapter_flow_row(layout->chapter_style,layout->width,lead,h_lh);
            pad=in_heading?ornament.left:0;
            width=layout->width-(in_heading?ornament.right:0);
            leading=!in_heading && layout->indent && layout->compact_paragraphs;
            x=in_heading?pad*64:layout->indent*64;line_start=page->count;
        }
    }
    if(in_heading && page->count>line_start)align_line(page->glyphs,line_start,page->count,width,pad,heading_align);
    if(!page->count)return PN_EMPTY;
    // 只在满页的正文行之间分摊余白，末页与章首装饰保持自然高度。/ Distribute slack across body rows on full pages and preserve short endings and title plates.
    int slack=layout->height-last_bottom-pn_layout_bottom_air(layout->line_height);
    if(layout->compact_paragraphs && work.cursor<reader->source.size && slack>0 && slack<=2*layout->line_height){
        int first=-1,last=-1;
        for(size_t i=0;i<page->count;i++){
            pn_page_glyph_t *g=&page->glyphs[i];
            if(g->heading){first=last=-1;continue;}
            if(g->source.codepoint==10)continue;
            if(first<0)first=g->baseline;
            last=g->baseline;
        }
        if(last>first)for(size_t i=0;i<page->count;i++){
            pn_page_glyph_t *g=&page->glyphs[i];
            if(!g->heading && g->baseline>first && g->baseline<=last)g->baseline+=slack*(g->baseline-first)/(last-first);
        }
    }
    page->end=work.cursor;page->next_paragraph_start=next_paragraph;page->valid=true;*reader=work;return PN_OK;
}
pn_status_t pn_text_paginate(pn_text_reader_t *reader,const pn_layout_t *layout,
    const pn_font_metrics_t *metrics,bool paragraph,pn_text_page_t *page){
    return pn_text_paginate_ending_at(reader,layout,metrics,paragraph,reader?reader->source.size:0,page);
}
