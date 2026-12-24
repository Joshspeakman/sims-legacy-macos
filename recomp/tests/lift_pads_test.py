"""Host landing pads for guest code that jumps out of its callers: C++ catch blocks (tools/cxx_eh.py) and the linked-in
_setjmp3 / longjmp; and a wait loop on a flag that another thread sets. The guest code is assembled here with clang, lifted,
compiled and run."""
from pathlib import Path
from types import SimpleNamespace
import collections
import struct
import subprocess
import sys
import tempfile
import capstone

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import cxx_eh
from lift import Lifter, find_setjmp3, call_returns
from compiler_compat import compatible_flags

BASE=0x401000
ASM=r'''
.code32
.text
start:
# f(n): a recursive function with a try block. Each level adds 1000 to what the level below returns; f(0) throws, and the
# catch block of the level the throw is for goes on at cont, which returns 100 + n of that level
f:  push %ebp
    mov %esp, %ebp
    push $-1
    push $(0x401000 + stub - start)
    mov %fs:0, %eax
    push %eax
    sub $0x10, %esp
    lea -0xc(%ebp), %eax
    mov %eax, %fs:0
    mov %esp, -0x10(%ebp)
    mov 8(%ebp), %eax
    test %eax, %eax
    je 1f
    dec %eax
    push %eax
    call f
    add $4, %esp
    add $1000, %eax
    jmp 2f
1:  call throw
cont:
    mov 8(%ebp), %eax
    add $100, %eax
2:  mov -0xc(%ebp), %ecx
    mov %ecx, %fs:0
    mov %ebp, %esp
    pop %ebp
    ret
# what the C runtime does once a catch block has returned its continuation: ebp, esp and fs:[0] are the owning frame's
# again (here the frame [0x9000] levels up the chain)
throw:
    mov %fs:0, %ecx
    mov 0x9000, %edx
1:  test %edx, %edx
    je 2f
    mov (%ecx), %ecx
    dec %edx
    jmp 1b
2:  mov %ecx, %fs:0
    lea 0xc(%ecx), %ebp
    mov -0x10(%ebp), %esp
    call catch
    jmp *%eax
catch:
    mov $(0x401000 + cont - start), %eax
    ret
.p2align 4
check:
    ret
# the frame handler's stub in a /GS build: the cookie checks, then the FuncInfo
stub:
    nop
    nop
    mov 8(%esp), %edx
    lea 0xc(%edx), %eax
    mov -0x24(%edx), %ecx
    .byte 0x33, 0xc8                      # xor ecx, eax as Visual C++ encodes it
    call check
    mov $0x402000, %eax
    .byte 0xe9
    .long check - . - 4
.p2align 4
setjmp3:
    mov 4(%esp), %edx
    mov %ebp, (%edx)
    mov %ebx, 4(%edx)
    mov %edi, 8(%edx)
    mov %esi, 0xc(%edx)
    mov %esp, 0x10(%edx)
    mov (%esp), %eax
    mov %eax, 0x14(%edx)
    xor %eax, %eax
    ret
longjmp:
    mov 4(%esp), %edx
    mov 8(%esp), %eax
    mov (%edx), %ebp
    mov 4(%edx), %ebx
    mov 8(%edx), %edi
    mov 0xc(%edx), %esi
    mov 0x10(%edx), %esp
    add $4, %esp
    jmp *0x14(%edx)
# g(value): longjmp(value) from two calls down; returns value + ebx as it was at the setjmp
.p2align 4
g:  push %ebp
    mov %esp, %ebp
    sub $0x40, %esp
    mov $5, %ebx
    push $0
    lea -0x40(%ebp), %eax
    push %eax
    call setjmp3
    add $8, %esp
    test %eax, %eax
    jne 1f
    mov $9, %ebx
    push 8(%ebp)
    lea -0x40(%ebp), %eax
    push %eax
    call deep
    int3
1:  add %ebx, %eax
    mov %ebp, %esp
    pop %ebp
    ret
deep:
    mov 4(%esp), %eax
    push 8(%esp)
    push %eax
    call longjmp
    int3
# waits until [0x9004] is set
.p2align 4
wait:
    mov 0x9004, %eax
    test %eax, %eax
    je wait
    ret
.p2align 4
table:
    .long 0x401000+f-start, 0x401000+cont-start, 0x401000+throw-start, 0x401000+catch-start, 0x401000+check-start, 0x401000+stub-start
    .long 0x401000+setjmp3-start, 0x401000+longjmp-start, 0x401000+g-start, 0x401000+deep-start, 0x401000+wait-start
'''
NAMES='f cont throw catch check stub setjmp3 longjmp g deep wait'.split()


def text_section(obj):
    """the .text of an ELF32 object without relocations"""
    shoff,=struct.unpack_from('<I',obj,0x20);n,strndx=struct.unpack_from('<HH',obj,0x30)
    sec=[struct.unpack_from('<10I',obj,shoff+40*k) for k in range(n)]
    name=lambda s: obj[sec[strndx][4]+s[0]:].split(b'\0',1)[0]
    assert not [s for s in sec if name(s)==b'.rel.text'],'relocations left'
    s=next(s for s in sec if name(s)==b'.text')
    return obj[s[4]:s[4]+s[5]]


with tempfile.TemporaryDirectory() as d:
    path=Path(d);(path/'guest.s').write_text(ASM)
    subprocess.run(['clang','--target=i686-unknown-none-elf','-c',str(path/'guest.s'),'-o',str(path/'guest.o')],check=True)
    code=text_section((path/'guest.o').read_bytes())
    at=dict(zip(NAMES,struct.unpack('<%dI'%len(NAMES),code[-4*len(NAMES):])));code=code[:-4*len(NAMES)]

    # FuncInfo: one state, one try block with one catch(...)
    data=struct.pack('<7I',0x19930522,1,0x402040,1,0x402080,0,0).ljust(0x40,b'\0')
    data+=struct.pack('<iI',-1,0).ljust(0x40,b'\0')+struct.pack('<5I',0,0,1,1,0x4020c0).ljust(0x40,b'\0')+struct.pack('<4I',0x40,0,0,at['catch'])
    def bytes_at(va,n):
        for base,blob in ((BASE,code),(0x402000,data)):
            if base<=va<base+len(blob): return blob[va-base:va-base+n]
        return b''
    pe=SimpleNamespace(sections=[('.text',BASE,len(code),0,len(code),0x60000020)],bytes_at=bytes_at,imports={},
        u32=lambda va: struct.unpack('<I',bytes_at(va,4))[0] if len(bytes_at(va,4))==4 else None)
    tables=cxx_eh.cxx_tables(pe,BASE,BASE+len(code))
    assert list(tables)==[at['stub']] and tables[at['stub']]['catches']==[at['catch']],(tables,at)

    l=Lifter.__new__(Lifter)
    l.TLO,l.THI,l.code,l.pe=BASE,BASE+len(code),code,pe
    l.md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32);l.md.detail=True
    l.cache={};l.jt_cache={};l.imp_index={};l.scc_of={};l.tail_edges=collections.defaultdict(set);l.unres_jt=[];l.far_jt=False
    l.unsup=collections.Counter();l.internal=[];l.hooks={};l.overrides={};l.illegal_seh=False;l.no_pad=[]
    l.funcs=set(at.values())
    l.cxx_conts={at['stub']:cxx_eh.continuations(l.collect(at['catch']),l.TLO,l.THI)}
    assert l.cxx_conts[at['stub']]==[at['cont']],l.cxx_conts
    l.cxx_cont_set={at['cont']};l.funcs-=l.cxx_cont_set
    l.setjmp3=find_setjmp3(BASE,code);assert l.setjmp3==at['setjmp3']
    returns=call_returns(BASE,code,l.setjmp3);assert len(returns)==1 and at['g']<min(returns)<at['deep']
    l.funcs-=returns
    functions={f:l.lift_function(f)[0] for f in sorted(l.funcs)}
    assert not l.internal and not l.unsup and not l.no_pad,(l.internal,l.unsup,l.no_pad)
    assert '/* spin */' in functions[at['wait']]

    driver=r'''
#include <assert.h>
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
const struct rt_fn { uint32_t addr; GuestFn fn; } rt_fntab[]={FUNCTION_TABLE};
const unsigned rt_fntab_n=sizeof rt_fntab/sizeof rt_fntab[0];
const struct rt_imp { uint32_t iat; const char *name; } rt_imptab[]={{0,"unused"}};
const unsigned rt_imptab_n=0;
const struct rt_image { const char *name; uint32_t base, imp_first, imp_count; } rt_images[]={{"",0x400000,0,0}};
const unsigned rt_images_n=1;
static uint32_t run(Ctx *c,uint32_t pc,uint32_t arg) {
    c->esp=0x8000;rt_w32(G_MEM,c->esp,0xdeadbeef);rt_w32(G_MEM,c->esp+4,arg);c->ebp=0x1234;rt_call(c,pc);
    assert(c->esp==0x8004 && c->ebp==0x1234);return c->eax;
}
static void *set_flag(void *u) { (void)u;usleep(50000);__atomic_store_n((uint32_t *)(G_MEM+0x9004),7,__ATOMIC_RELEASE);return 0; }
int main(void) {
    G_MEM=calloc(1,0x500000); assert(G_MEM);
    Ctx c={.fs_base=0xa000};rt_w32(G_MEM,0xa000,0xffffffffu);
    for(int round=0;round<3;round++)
        for(uint32_t up=0;up<=5;up++) {                /* thrown at level 0, caught at level `up` of 5 */
            rt_w32(G_MEM,0x9000,up);assert(run(&c,AT_F,5)==100+up+1000*(5-up));assert(rt_r32(G_MEM,0xa000)==0xffffffffu);
        }
    for(uint32_t v=1;v<100;v++) assert(run(&c,AT_G,v)==v+5);
    pthread_t t;pthread_create(&t,0,set_flag,0);alarm(20);assert(run(&c,AT_WAIT,0)==7);pthread_join(t,0);
    free(G_MEM);puts("landing pads: catch blocks at every depth, longjmp and a wait loop passed");
}
'''
    driver=driver.replace('FUNCTION_TABLE',','.join('{0x%x,f_%08x}'%(f,f) for f in sorted(functions)))
    for n in ('f','g','wait'): driver=driver.replace('AT_'+n.upper(),'0x%x'%at[n])
    protos=''.join('void f_%08x(Ctx *c);\n'%f for f in functions)
    (path/'pads.c').write_text('#include "rt.h"\n'+protos+'\n'.join(functions.values())+driver)
    subprocess.run(['clang','-O2',*compatible_flags('clang'),'-D_GNU_SOURCE','-I',str(ROOT/'runtime'),str(path/'pads.c'),str(ROOT/'runtime/rt.c'),'-lm','-pthread','-o',str(path/'pads')],check=True)
    subprocess.run([str(path/'pads')],check=True)
