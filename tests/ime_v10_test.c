/* Exercise overlapping raw rollback compaction and full buffer capacity. */
#include <assert.h>
#include <stdio.h>
#include "../src/engine.c"
bool ime_send_replace(size_t back, const wchar_t *s, size_t len) {
    (void)back; (void)s; (void)len; return true;
}
static unsigned checks;
static void check(size_t old, size_t len, size_t cp, bool pass) {
    struct { wchar_t before, out[MAX_REPLACE_CHARS], after; } b;
    wchar_t original[MAX_REPLACE_CHARS];
    b.before = L'!'; b.after = L'?';
    for (size_t i=0;i<len;i++) b.out[i]=original[i]=(wchar_t)(L'a'+i%26);
    ime_reset();
    for (size_t i=0;i<old;i++) hist_push_literal(i<cp?original[i]:L'#',(uint32_t)i+1);
    size_t n=0;
    wchar_t key=pass?original[old]:L'@';
    intptr_t back=restore_literal(0,old,len,key,b.out,&n);
    assert(b.before==L'!' && b.after==L'?');
    if (pass) assert(back==-1 && n==0);
    else {
        assert(back==(intptr_t)(old-cp) && n==len-cp);
        for(size_t i=0;i<n;i++) assert(b.out[i]==original[cp+i]);
    }
    assert(g_hist_len==(len>MAX_HIST?MAX_HIST:len));
    for(size_t i=0;i<g_hist_len;i++) assert(hist_ptr(i)->ch==original[len-g_hist_len+i]);
    assert(g_cur.len==(len<MAX_WORD?len:0));
    checks++;
}
int main(void) {
    ime_init();
    for(size_t old=0;old<=MAX_WORD;old++)
        for(size_t len=0;len<=MAX_REPLACE_CHARS;len++) {
            size_t limit=old<len?old:len;
            for(size_t cp=0;cp<=limit;cp++) check(old,len,cp,false);
            if(len==old+1) check(old,len,old,true);
        }
    printf("%u overlapping rollback checks passed\n",checks);
    return 0;
}
