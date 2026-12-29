/* Static fork semantics test. No Android libraries, files, storage or installer. */
#ifdef __aarch64__
static inline long call(long n,long a,long b,long c,long d,long e,long f) {
    register long x0 __asm__("x0")=a, x1 __asm__("x1")=b, x2 __asm__("x2")=c;
    register long x3 __asm__("x3")=d, x4 __asm__("x4")=e, x5 __asm__("x5")=f;
    register long x8 __asm__("x8")=n;
    __asm__ volatile ("svc #0" : "+r"(x0) : "r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5),"r"(x8) : "memory","cc");
    return x0;
}
#define NR_MMAP 222
#define NR_ADVICE 233
#define NR_CLONE 220
#define NR_WAIT 260
#define NR_WRITE 64
#define NR_EXIT 93
#else
#include <unistd.h>
#include <sys/syscall.h>
#include <errno.h>
static long call(long n,long a,long b,long c,long d,long e,long f){
    long r=syscall(n,a,b,c,d,e,f);
    return r==-1?-errno:r;
}
#define NR_MMAP SYS_mmap
#define NR_ADVICE SYS_madvise
#define NR_CLONE SYS_clone
#define NR_WAIT SYS_wait4
#define NR_WRITE SYS_write
#define NR_EXIT SYS_exit
#endif
#define msg(s) call(NR_WRITE,1,(long)(s),sizeof(s)-1,0,0,0)
static void __attribute__((noreturn)) finish(int code) {
    call(NR_EXIT,code,0,0,0,0,0);
    __builtin_unreachable();
}
static long spawn(void) {return call(NR_CLONE,17,0,0,0,0,0);}
static int failed(long pid) {
    int status=1;
    return pid<1 || call(NR_WAIT,pid,(long)&status,0,0,0,0)!=pid || status;
}
static int verify(void) {
    /* 64 KiB alignment works with every supported arm64 page size. */
    const int size=65536;
    long base=call(NR_MMAP,0,3*size,3,0x22,-1,0);
    long shared=call(NR_MMAP,0,size,3,0x21,-1,0);
    if(base<0 || shared<0) return 1;
    volatile unsigned char *p=(volatile unsigned char *)(base+size);
    p[-1]=17; p[0]=23; p[size-1]=31; p[size]=42;
    long advice=call(NR_ADVICE,base+size,size,18,0,0,0);
    if(advice==-22){msg("WIPEONFORK rejected (EINVAL)\n");return 2;}
    if(advice){msg("WIPEONFORK syscall failed\n");return 3;}
    if(call(NR_ADVICE,shared,size,18,0,0,0)!=-22)return 4;
    long first=spawn();
    if(first==0){
        if(p[-1]!=17 || p[0] || p[size-1] || p[size]!=42)finish(5);
        p[0]=91;
        long second=spawn();
        if(second==0)finish(p[0]!=0);
        finish(failed(second) || p[0]!=91);
    }
    if(failed(first) || p[0]!=23 || p[size-1]!=31)return 6;
    if(call(NR_ADVICE,base+size,size,19,0,0,0))return 7;
    first=spawn();
    if(first==0)finish(p[0]!=23 || p[size-1]!=31);
    if(failed(first))return 8;
    msg("PASS | WIPEONFORK, grandchild, parent, neighbors, shared rejection and KEEPONFORK\n");
    return 0;
}
#ifdef __aarch64__
void __attribute__((noreturn)) _start(void){
    int rc=verify();
    if(rc)msg("FAIL | fork probe\n");
    finish(rc);
}
#else
int main(void){return verify();}
#endif
