// SPDX-License-Identifier: GPL-2.0-or-later
// The frame between host C++ and guest code on NetBSD/i386
// (tools/host_netbsd_cpu.cpp, tools/netbsd_bridge.S). There is one frame: the
// engine runs one guest at a time, and a Run copies it in and out. Guest code
// leaves no register free to point at it, so the bridge names it.
#pragma once
#define NB_GPR 0
#define NB_IP 32
#define NB_FLAGS 36
#define NB_SEG 40
#define NB_HOST_SP 64
#define NB_HOST_SS 68
#define NB_HOST_DS 72
#define NB_HOST_ES 76
#define NB_HOST_FS 80
#define NB_HOST_GS 84
#define NB_ACTIVE 88
#define NB_STOP 92
#define NB_EVENT 96
#define NB_STEP 100
#define NB_ENTRY 104
#define NB_STACK 112
#define NB_HOST_FP 160
#define NB_GUEST_FP 672
#ifndef __ASSEMBLER__
#include <cstddef>
#include <cstdint>
struct alignas(16) Neo98NetbsdFrame
{
    uint32_t gpr[8];        // EAX ECX EDX EBX ESP EBP ESI EDI
    uint32_t ip, flags;
    uint32_t segments[6];   // ES CS SS DS FS GS
    uint32_t host_sp, host_ss, host_ds, host_es, host_fs, host_gs;
    volatile uint32_t active, stop;
    volatile uint32_t event; // 1 gate call, 2 signal in the guest, 3 the entry failed, 5 not entered
    uint32_t step;           // an ucontext_t to enter through (single step), or 0
    uint32_t entry[2];       // EIP, CS
    uint32_t stack[2];       // ESP, SS
    uint32_t signal, code, trap, error, address;
    uint32_t reserved[5];
    unsigned char host_fp[512], guest_fp[512];
};
static_assert(offsetof(Neo98NetbsdFrame, host_sp) == NB_HOST_SP);
static_assert(offsetof(Neo98NetbsdFrame, active) == NB_ACTIVE);
static_assert(offsetof(Neo98NetbsdFrame, event) == NB_EVENT);
static_assert(offsetof(Neo98NetbsdFrame, entry) == NB_ENTRY);
static_assert(offsetof(Neo98NetbsdFrame, stack) == NB_STACK);
static_assert(offsetof(Neo98NetbsdFrame, host_fp) == NB_HOST_FP);
static_assert(offsetof(Neo98NetbsdFrame, guest_fp) == NB_GUEST_FP);
extern "C" Neo98NetbsdFrame neo98_nb_frame;
extern "C" void neo98_nb_enter();
extern "C" void neo98_nb_gate();
extern "C" void neo98_nb_finish();
extern "C" const unsigned char neo98_nb_begin[], neo98_nb_end[];
extern "C" void neo98_nb_failed();
#endif
