// SPDX-License-Identifier: GPL-2.0-or-later
// SysV i386 cooperative contexts, in the slots of fiber_x86_64.S (eight bytes
// each): 0 EBX, 1 ESI, 2 EDI, 10 EBP, 11 the continuation, 12 ESP.
.text
.p2align 4
.globl neo98_switch_context
.type neo98_switch_context,@function
neo98_switch_context:
    movl 4(%esp),%eax
    movl 8(%esp),%edx
    movl %ebx,0(%eax)
    movl %esi,8(%eax)
    movl %edi,16(%eax)
    movl %ebp,80(%eax)
    movl (%esp),%ecx
    movl %ecx,88(%eax)
    leal 4(%esp),%ecx
    movl %ecx,96(%eax)
    stmxcsr 176(%eax)
    fnstcw 184(%eax)
    movl 0(%edx),%ebx
    movl 8(%edx),%esi
    movl 16(%edx),%edi
    movl 80(%edx),%ebp
    movl 96(%edx),%esp
    ldmxcsr 176(%edx)
    fldcw 184(%edx)
    jmp *88(%edx)
.size neo98_switch_context,.-neo98_switch_context
.p2align 4
.globl neo98_fiber_entry
.type neo98_fiber_entry,@function
neo98_fiber_entry:
    andl $-16,%esp
    subl $12,%esp
    pushl %ebx
    call neo98_fiber_run
    ud2
.size neo98_fiber_entry,.-neo98_fiber_entry
.section .note.GNU-stack,"",@progbits
