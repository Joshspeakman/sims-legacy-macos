/* winmm's timers: a one-shot timer's slot is free again once it has fired (100 in a row, 63 slots), a periodic one goes on
 * until it is killed, an id isn't handed out again at once, and a 64th running timer is refused. */
#define main thread_lifecycle_main
#include "thread_lifecycle_test.c"
#undef main
#include <time.h>
void imp_winmm_timeSetEvent(Ctx *),imp_winmm_timeKillEvent(Ctx *);
uint32_t h_new(int,void *);
__thread uint32_t rt_host_rc;                             /* rt.c's: no guest code runs here */
static uint32_t call(Ctx *c,void (*f)(Ctx *),uint32_t a,uint32_t b,uint32_t d,uint32_t e,uint32_t g){
 c->esp=sp;memset(G_MEM+sp,0,32);uint32_t v[5]={a,b,d,e,g};for(int k=0;k<5;k++)rt_w32(G_MEM,sp+4+4*k,v[k]);f(c);return c->eax;
}
int main(void){
 G_MEM=mmap(0,1ull<<32,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON|MAP_NORESERVE,-1,0);assert(G_MEM!=MAP_FAILED);
 w32_process_heap=heap_create(0,0);sp=vm_alloc(0,1<<20,0x3000,4);
 Ctx c={.fs_base=w32_new_thread_teb(sp,sp+(1<<20))};
 Sync *s=calloc(1,sizeof *s);pthread_mutex_init(&s->m,0);pthread_cond_init(&s->cv,0);uint32_t h=h_new(H_EVENT,s),last=0;assert(h);
 for(int k=0;k<100;k++){                                  /* TIME_CALLBACK_EVENT_SET: no guest code runs */
  uint32_t id=call(&c,imp_winmm_timeSetEvent,1,0,h,0,0x10);assert(id&&id!=last);last=id;
  assert(w32_wait_one(&c,h,2000)==0);usleep(200);
 }
 uint32_t p=call(&c,imp_winmm_timeSetEvent,2,0,h,0,0x11);assert(p);
 for(int k=0;k<20;k++)assert(w32_wait_one(&c,h,2000)==0);
 assert(call(&c,imp_winmm_timeKillEvent,p,0,0,0,0)==0);assert(call(&c,imp_winmm_timeKillEvent,p,0,0,0,0)==97);
 usleep(20000);w32_wait_one(&c,h,0);assert(w32_wait_one(&c,h,50)==0x102);
 uint32_t ids[63];for(int k=0;k<63;k++){ids[k]=call(&c,imp_winmm_timeSetEvent,60000,0,h,0,0x10);assert(ids[k]);}
 assert(call(&c,imp_winmm_timeSetEvent,1,0,h,0,0x10)==0);
 for(int k=0;k<63;k++)assert(call(&c,imp_winmm_timeKillEvent,ids[k],0,0,0,0)==0);
 puts("mm_timer: 100 one-shot timers, a periodic one, kill and the limit passed");
}
