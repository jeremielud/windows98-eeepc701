// SPDX-License-Identifier: GPL-2.0-or-later
// Between host C++ and guest code on NetBSD/i386. Host and guest are both
// 32-bit code of one process; the guest's segments have a base of their own
// (Arena::Bias in tools/host_netbsd_cpu.cpp).
#include "netbsd_bridge.h"
#define F(offset) neo98_nb_frame+offset
.bss
.p2align 4
.globl neo98_nb_frame
.type neo98_nb_frame,@object
.size neo98_nb_frame,1184
neo98_nb_frame:
    .zero 1184
.text
.p2align 4
.globl neo98_nb_begin
neo98_nb_begin:
.globl neo98_nb_enter
.type neo98_nb_enter,@function
neo98_nb_enter:
    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    movl %esp,F(NB_HOST_SP)
    movw %ss,F(NB_HOST_SS)
    movw %ds,F(NB_HOST_DS)
    movw %es,F(NB_HOST_ES)
    movw %fs,F(NB_HOST_FS)
    movw %gs,F(NB_HOST_GS)
    fxsave F(NB_HOST_FP)
    movl $5,F(NB_EVENT)
    movl $1,F(NB_ACTIVE)
    // A stop that came before ACTIVE was set left its mark; one that comes
    // from here on ends the entry in the signal handler.
    cmpl $0,F(NB_STOP)
    jne neo98_nb_failed
    movl $3,F(NB_EVENT)
    movl F(NB_STEP),%eax
    testl %eax,%eax
    jnz 1f
    fxrstor F(NB_GUEST_FP)
    pushl F(NB_FLAGS)
    movw F(NB_SEG),%es
    movw F(NB_SEG+16),%fs
    movw F(NB_SEG+20),%gs
    movl F(NB_GPR),%eax
    movl F(NB_GPR+4),%ecx
    movl F(NB_GPR+8),%edx
    movl F(NB_GPR+12),%ebx
    movl F(NB_GPR+20),%ebp
    movl F(NB_GPR+24),%esi
    movl F(NB_GPR+28),%edi
    popfl
    lss F(NB_STACK),%esp
    movw %cs:F(NB_SEG+12),%ds
    ljmp *%cs:F(NB_ENTRY)
1:  // Every register at once, the trap flag with them.
    subl $12,%esp
    pushl %eax
    call setcontext
.globl neo98_nb_failed
neo98_nb_failed:
    fxrstor F(NB_HOST_FP)
    jmp 2f

// The far call of an API entry (9Ah ptr16:32): EIP and CS of the guest lie on
// its stack. DS goes below them, as nothing can be written before a segment
// register holds a host selector and none may be lost. A fault of this push
// is served by the signal handler from the registers.
.p2align 4
.globl neo98_nb_gate
.type neo98_nb_gate,@function
neo98_nb_gate:
    pushl %ds
    movw %cs:F(NB_HOST_DS),%ds
    movl %eax,F(NB_GPR)
    popl %eax
    movw %ax,F(NB_SEG+12)
    movl %ecx,F(NB_GPR+4)
    movl %edx,F(NB_GPR+8)
    movl %ebx,F(NB_GPR+12)
    movl %esp,F(NB_GPR+16)
    movl %ebp,F(NB_GPR+20)
    movl %esi,F(NB_GPR+24)
    movl %edi,F(NB_GPR+28)
    movw %es,F(NB_SEG)
    movw %ss,F(NB_SEG+8)
    movw %fs,F(NB_SEG+16)
    movw %gs,F(NB_SEG+20)
    lss F(NB_HOST_SP),%esp
    pushfl
    popl F(NB_FLAGS)
    movl $1,F(NB_EVENT)
// Also where the signal handler goes on: host segments and stack, the
// guest's floating-point registers still in the processor.
.globl neo98_nb_finish
neo98_nb_finish:
    fxsave F(NB_GUEST_FP)
    fxrstor F(NB_HOST_FP)
2:  movl F(NB_HOST_SP),%esp
    pushl $0x202
    popfl
    movw F(NB_HOST_ES),%es
    movw F(NB_HOST_FS),%fs
    movw F(NB_HOST_GS),%gs
    movl $0,F(NB_ACTIVE)
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret
.size neo98_nb_gate,.-neo98_nb_gate
.globl neo98_nb_end
neo98_nb_end:
.section .note.GNU-stack,"",@progbits
