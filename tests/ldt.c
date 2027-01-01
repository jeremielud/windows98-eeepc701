#include <sys/types.h>
#include <sys/mman.h>
#include <machine/segments.h>
#include <machine/sysarch.h>
#include <signal.h>
#include <ucontext.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <stdint.h>
#define B 0x80010000u
#define L(g) ((unsigned char *)((uint32_t)(g) + B))
#define CODE 0xBFF70000u
#define SYS 0xC1100000u
#define LOW 0x00400000u
#define STK 0x00130000u
struct { uint32_t esp; uint16_t ss; } __packed h_stack, g_stack;
struct { uint32_t eip; uint16_t cs; } __packed g_entry;
uint16_t h_ds, h_fs, h_gs, g_ds, g_fs;
void resume(void); static int resume_on=1, force=0; void enter(void); void leave(void);
__asm(".text\n.globl enter\nenter: pushal\n movw %ds,h_ds\n movw %fs,h_fs\n movw %gs,h_gs\n"
" movl %esp,h_stack\n movw %ss,h_stack+4\n movw g_fs,%fs\n movw g_ds,%ax\n lss g_stack,%esp\n"
" movw %ax,%es\n movw %ax,%ds\n ljmp *%cs:g_entry\n"
".globl resume\nresume: popal\n popfl\n movw %cs:g_fs,%fs\n movw %cs:g_ds,%es\n movw %cs:g_ds,%ds\n lss %cs:g_stack,%esp\n ljmp *%cs:g_entry\n"
".globl leave\nleave: movw %cs:h_ds,%ax\n movw %ax,%ds\n movw %ax,%es\n movw h_fs,%fs\n movw h_gs,%gs\n"
" lss h_stack,%esp\n popal\n ret\n");
static volatile int nsig; static uint32_t seen[8];
static void onsig(int s, siginfo_t *i, void *v){ ucontext_t *u=v; __greg_t *r=u->uc_mcontext.__gregs;
 nsig++; if(nsig<=3){char q[120];int k=snprintf(q,120,"  signal %d: cs=%x eip=%x ss=%x trap=%u\n",nsig,r[_REG_CS],r[_REG_EIP],r[_REG_SS],r[_REG_TRAPNO]);write(1,q,k);} if(nsig>4){ char m[300]; int n=snprintf(m,300,"BOUCLE: sig=%d code=%d addr=%p cs=%x eip=%x eax=%x ss=%x esp=%x ds=%x es=%x fs=%x gs=%x trap=%u err=%x\n",s,i->si_code,i->si_addr,r[_REG_CS],r[_REG_EIP],r[_REG_EAX],r[_REG_SS],r[_REG_UESP],r[_REG_DS],r[_REG_ES],r[_REG_FS],r[_REG_GS],r[_REG_TRAPNO],r[_REG_ERR]); write(1,m,n); if(nsig>7)_exit(9);}  seen[0]=s; seen[1]=r[_REG_CS]; seen[2]=r[_REG_EIP]; seen[3]=r[_REG_EAX]; seen[4]=r[_REG_SS]; seen[5]=r[_REG_UESP]; seen[6]=r[_REG_FS]; seen[7]=r[_REG_TRAPNO];
 if(resume_on){ uint32_t *f=(uint32_t*)(h_stack.esp-256);
 f[0]=r[_REG_EDI];f[1]=r[_REG_ESI];f[2]=r[_REG_EBP];f[3]=0;f[4]=r[_REG_EBX];f[5]=r[_REG_EDX];f[6]=r[_REG_ECX];f[7]=0x777;f[8]=r[_REG_EFL];
 g_entry.eip=r[_REG_EIP]+2; if(!force) g_entry.cs=r[_REG_CS]; g_stack.esp=r[_REG_UESP]; g_stack.ss=r[_REG_SS];
 r[_REG_EIP]=(uint32_t)resume; r[_REG_UESP]=(uint32_t)f; uint16_t v2; __asm("movw %%cs,%0":"=r"(v2)); r[_REG_CS]=v2; r[_REG_SS]=h_stack.ss; r[_REG_DS]=r[_REG_ES]=h_ds; r[_REG_FS]=h_fs; r[_REG_GS]=h_gs; } }
static int seg(int slot,uint32_t base,uint32_t lim,int type,int d32,int gran){ union descriptor d; memset(&d,0,sizeof d);
 d.sd.sd_lobase=base&0xffffff; d.sd.sd_hibase=base>>24; d.sd.sd_lolimit=lim&0xffff; d.sd.sd_hilimit=lim>>16;
 d.sd.sd_type=type; d.sd.sd_dpl=3; d.sd.sd_p=1; d.sd.sd_def32=d32; d.sd.sd_gran=gran;
 int r=i386_set_ldt(slot,&d,1); if(r<0) printf("set_ldt slot %d base %08x: %s\n",slot,base,strerror(errno)); return r<0?-1:((slot<<3)|7); }
static int map(uint32_t g,int fixedprot){ void*p=mmap(L(g),0x10000,PROT_READ|PROT_WRITE|fixedprot,MAP_ANON|MAP_PRIVATE|MAP_FIXED,-1,0);
 printf("map guest %08x -> lineaire %p : %s\n",g,(void*)L(g),p==MAP_FAILED?strerror(errno):"ok"); return p==MAP_FAILED; }
static unsigned char *c; static void b1(int x){*c++=x;} static void d4(uint32_t x){memcpy(c,&x,4);c+=4;} static void w2(int x){memcpy(c,&x,2);c+=2;}
static void out(void){ uint16_t cs; __asm("movw %%cs,%0":"=r"(cs)); b1(0x9a); d4((uint32_t)leave); w2(cs);}
int main(void){ setvbuf(stdout,0,_IONBF,0);
 int cs=seg(100,B,0xfffff,SDT_MEMERA,1,1), ds=seg(101,B,0xfffff,SDT_MEMRWA,1,1), fs=seg(102,(uint32_t)L(LOW+0x1000),0xfff,SDT_MEMRWA,1,0), c16=seg(103,(uint32_t)L(LOW),0xffff,SDT_MEMERA,0,0);
 if(cs<0||ds<0||fs<0||c16<0) return 1;
 if(map(CODE,PROT_EXEC)|map(SYS,0)|map(LOW,PROT_EXEC)|map(STK-0x10000,0)) return 2;
 void*z=mmap((void*)0x10000,0x1000,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE|MAP_FIXED,-1,0); printf("map guest 80000000 -> lineaire 10000 : %s\n",z==MAP_FAILED?strerror(errno):"ok");
 g_ds=ds; g_fs=fs; g_stack.esp=STK-16; g_stack.ss=ds; g_entry.cs=cs; g_entry.eip=CODE;
 static char alt[65536]; stack_t st={.ss_sp=alt,.ss_size=sizeof alt}; sigaltstack(&st,0);
 struct sigaction sa; memset(&sa,0,sizeof sa); sa.sa_sigaction=onsig; sa.sa_flags=SA_SIGINFO|SA_ONSTACK; sigaction(SIGSEGV,&sa,0); sigaction(SIGBUS,&sa,0); sigaction(SIGILL,&sa,0); sigaction(SIGTRAP,&sa,0);
 *(uint32_t*)L(SYS)=0x41; *(uint32_t*)L(LOW+0x1000)=0xF5F5;
 c=L(CODE); b1(0xa1);d4(SYS); b1(0x40); b1(0xa3);d4(LOW+0x100); b1(0x64);b1(0xa1);d4(0); b1(0xa3);d4(LOW+0x104); b1(0x50);b1(0x5b); b1(0x89);b1(0x1d);d4(LOW+0x108); out();
 enter(); uint32_t*r=(uint32_t*)L(LOW+0x100);
 printf("A segments 32 bits: %s (%x) ; FS: %s (%x) ; pile: %s\n",r[0]==0x42?"OK":"ECHEC",r[0],r[1]==0xF5F5?"OK":"ECHEC",r[1],r[2]==0xF5F5?"OK":"ECHEC");
 force=1; c=L(CODE); b1(0xb8);d4(0x12345678); b1(0xcd);b1(0x21); b1(0xa3);d4(LOW+0x100); out();
 enter(); printf("B int 21h: %s signaux=%d sig=%u cs=%x eip=%x eax=%x ss=%x esp=%x fs=%x trap=%u ; reprise eax=%x\n",(nsig==1&&seen[2]==CODE+5&&seen[3]==0x12345678&&r[0]==0x777)?"OK":"ECHEC",nsig,seen[0],seen[1],seen[2],seen[3],seen[4],seen[5],seen[6],seen[7],r[0]);
 r[0]=0; nsig=0; g_entry.cs=cs; g_entry.eip=CODE; g_stack.esp=STK-16; force=0; printf("-- second pass, cs read from the context\n"); c=L(CODE); b1(0xb8);d4(0x12345678); b1(0xcd);b1(0x21); b1(0xa3);d4(LOW+0x100); out();
 enter(); printf("B int 21h: %s signaux=%d sig=%u cs=%x eip=%x eax=%x ss=%x esp=%x fs=%x trap=%u ; reprise eax=%x\n",(nsig==1&&seen[2]==CODE+5&&seen[3]==0x12345678&&r[0]==0x777)?"OK":"ECHEC",nsig,seen[0],seen[1],seen[2],seen[3],seen[4],seen[5],seen[6],seen[7],r[0]);
 c=L(LOW); b1(0xb8);w2(0x1616); b1(0xa3);w2(0); /* mov [ds:0],ax */ c-=3; b1(0x67);b1(0x66);b1(0xa3);d4(LOW+0x100);
 uint16_t hcs; __asm("movw %%cs,%0":"=r"(hcs)); b1(0x66);b1(0x9a);d4((uint32_t)leave);w2(hcs);
 r[0]=0; g_entry.cs=c16; g_entry.eip=0; enter(); printf("C code 16 bits: %s (%x) signaux=%d\n",(r[0]&0xffff)==0x1616?"OK":"ECHEC",r[0],nsig);
 struct timespec t0,t1; g_entry.cs=cs; g_entry.eip=CODE; g_stack.esp=STK-16; g_stack.ss=ds; c=L(CODE); out();
 clock_gettime(CLOCK_MONOTONIC,&t0); for(int i=0;i<200000;i++) enter(); clock_gettime(CLOCK_MONOTONIC,&t1);
 printf("D aller-retour hote/invite: %.0f ns\n",((t1.tv_sec-t0.tv_sec)*1e9+(t1.tv_nsec-t0.tv_nsec))/200000);
 return 0; }
