// SPDX-License-Identifier: GPL-2.0-or-later
// Native 32-/16-bit execution on NetBSD/i386, in the host process.
//
// Host and guest share the 3 GiB a NetBSD/i386 process has, so a guest
// cannot stand at its own addresses as it does on Linux x86-64: KERNEL32 at
// BFF70000h and the system arena above C0000000h are the kernel's there. All
// segments of the guest get a base of their own instead (Bias), and the
// linear address of a guest byte is its guest address plus Bias modulo
// 4 GiB. That moves the kernel's gigabyte to the guest addresses
// 2FBEF000h-6FFFFFFFh; what Usable leaves out no guest page can have.
//
// The bytes of a guest lie in memory files. They are mapped with the guest's
// rights where the guest runs, and readable and writable in views of the
// host (HostView) that are made when the host first looks.
//
// The instruction decoders are those of tools/host_native_cpu.cpp.
#include "../src/x86_cpu.h"
#include "../src/linux_shared_memory.h"
#include "netbsd_bridge.h"
#if !defined(__NetBSD__) || !defined(__i386__)
#error This engine requires NetBSD/i386
#endif
#include <array>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cpuid.h>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <machine/psl.h>
#include <machine/segments.h>
#include <machine/sysarch.h>
#include <machine/trap.h>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include <vector>

namespace X86
{
namespace
{
constexpr unsigned Page = 4096, Pages = 1u << 20, Mapped = 8;
constexpr uint64_t AddressBytes = 1ull << 32;
constexpr unsigned Bias = 0x90010000u;
inline unsigned char *Linear(unsigned address) { return reinterpret_cast<unsigned char *>(uintptr_t(address + Bias)); }
// Where a guest page can be. The private arena ends below the stack, the
// libraries and the allocator of the host, which NetBSD places from the top
// down; the shared and the system arena end below the image of the host
// (linked at 70000000h, guest DFFF0000h).
struct Span { unsigned begin, end; };
constexpr Span Usable[] = {{0x10000u, 0x28000000u}, {0x70000000u, 0xd0000000u}};
bool UsableRange(unsigned address, uint64_t size)
{
    for (const auto &span : Usable)
        if (address >= span.begin && uint64_t(address) + size <= span.end) return true;
    return false;
}
// The image FXSAVE writes in 32-bit code. The names are those of Linux's
// user_fpregs_struct, which the decoders use.
struct alignas(16) FloatImage
{
    uint16_t cwd = 0, swd = 0, ftw = 0, fop = 0;
    uint32_t rip = 0, fcs = 0, rdp = 0, fds = 0, mxcsr = 0, mxcr_mask = 0;
    uint32_t st_space[32] = {}, xmm_space[32] = {}, padding[56] = {};
};
static_assert(sizeof(FloatImage) == 512);
struct NativeContext
{
    unsigned regs[Reg::Count] = {};
    FloatImage fp = {};
    DescriptorTable gdtr, ldtr;
};
class PageBytes
{
    unsigned char *bytes;
  public:
    PageBytes() : bytes(static_cast<unsigned char *>(mmap(nullptr, Pages, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0)))
    { if (bytes == MAP_FAILED) abort(); }
    ~PageBytes() { munmap(bytes, Pages); }
    PageBytes(const PageBytes &) = delete;
    PageBytes &operator=(const PageBytes &) = delete;
    unsigned char &operator[](size_t page) { return bytes[page]; }
    const unsigned char &operator[](size_t page) const { return bytes[page]; }
};
// A memory file. id tells two files apart where NetBSD's fstat of a memory
// file does not; blocks of LinuxSharedMemory bring their own.
struct Backing
{
    int fd;
    uint64_t id;
    explicit Backing(int value, uint64_t name = 0) : fd(value), id(name)
    { static uint64_t next = 1ull << 63; if (!id) id = ++next; }
    ~Backing() { if (fd >= 0) close(fd); }
};
struct Mapping { unsigned address, size; uint64_t offset; std::shared_ptr<Backing> backing; };
// Pages the host maps for the guest with one call.
struct MapRun
{
    unsigned address, size;
    int prot;
    bool overlay; // the prepared gates instead of the bytes
    uint64_t id, offset;
    int fd;
    uint64_t End() const { return uint64_t(address) + size; }
    bool operator==(const MapRun &o) const
    { return address == o.address && size == o.size && prot == o.prot && overlay == o.overlay && id == o.id && offset == o.offset; }
};
class NetbsdCpu;
struct Frame { Frame *previous; bool stopped = false; };
struct RunRecord { RunRecord *previous; NetbsdCpu *cpu; Frame *saved_frame; };

extern "C" void neo98_nb_signal(int signal, siginfo_t *info, void *opaque)
{
    auto &frame = neo98_nb_frame;
    auto *r = static_cast<ucontext_t *>(opaque)->uc_mcontext.__gregs;
    const auto ip = unsigned(r[_REG_EIP]), ss = unsigned(r[_REG_SS]) & 0xffff;
    const bool bridge = ip >= uintptr_t(neo98_nb_begin) && ip < uintptr_t(neo98_nb_end) &&
                        ((r[_REG_CS] & 4) == 0);
    const bool asked = signal == SIGVTALRM || signal == SIGRTMIN + 6;
    auto leave = [&](void (*to)()) {
        r[_REG_EIP] = int(uintptr_t(to));
        r[_REG_CS] = GSEL(GUCODEBIG_SEL, SEL_UPL);
        r[_REG_SS] = int(frame.host_ss); r[_REG_UESP] = int(frame.host_sp);
        r[_REG_DS] = int(frame.host_ds); r[_REG_ES] = int(frame.host_es);
        r[_REG_FS] = int(frame.host_fs); r[_REG_GS] = int(frame.host_gs);
        r[_REG_EFL] = (r[_REG_EFL] & ~PSL_USER);
    };
    // In guest code, and in the bridge while it holds the guest's stack, SS
    // is a selector of the LDT behind those of the kernel; the stack of the
    // host has one of the kernel's (LUDATA_SEL).
    if (frame.active && (ss & 4) && (ss >> 3) >= NLDT && (!bridge || ip == uintptr_t(neo98_nb_gate)))
    {
        if (bridge && asked) { frame.stop |= signal != SIGVTALRM; return; } // the call goes on and ends the run
        const int from[] = {_REG_EAX, _REG_ECX, _REG_EDX, _REG_EBX, _REG_UESP, _REG_EBP, _REG_ESI, _REG_EDI};
        for (unsigned i = 0; i < 8; ++i) frame.gpr[i] = unsigned(r[from[i]]);
        frame.ip = ip; frame.flags = unsigned(r[_REG_EFL]);
        const int segments[] = {_REG_ES, _REG_CS, _REG_SS, _REG_DS, _REG_FS, _REG_GS};
        for (unsigned i = 0; i < 6; ++i) frame.segments[i] = unsigned(r[segments[i]]) & 0xffff;
        frame.signal = unsigned(signal); frame.code = unsigned(info->si_code);
        frame.trap = unsigned(r[_REG_TRAPNO]); frame.error = unsigned(r[_REG_ERR]);
        frame.address = unsigned(reinterpret_cast<uintptr_t>(info->si_addr));
        frame.event = bridge ? 1 : 2;
        leave(neo98_nb_finish);
        return;
    }
    if (frame.active && bridge && !asked)
    {
        // The guest state could not be loaded.
        frame.signal = unsigned(signal); frame.trap = unsigned(r[_REG_TRAPNO]); frame.error = unsigned(r[_REG_ERR]); frame.ip = ip;
        frame.reserved[1] = frame.event;
        leave(neo98_nb_failed);
        return;
    }
    if (asked)
    {
        // Not in the guest. A stop has to end the entry that may follow; the
        // tick only leaves its mark.
        if (signal == SIGVTALRM) frame.reserved[0] = 1;
        else frame.stop = 1;
        // On the way in, beyond the test of STOP: the guest has not run.
        if (signal != SIGVTALRM && frame.active && bridge && ip < uintptr_t(neo98_nb_gate) && frame.event == 3)
        { frame.event = 5; leave(neo98_nb_failed); }
        return;
    }
    // A fault of the host itself.
    struct sigaction action = {};
    action.sa_handler = SIG_DFL;
    sigaction(signal, &action, nullptr);
}

struct Arena
{
    std::recursive_mutex mutex;
    NetbsdCpu *owner = nullptr;
    std::vector<MapRun> runs; // what stands at the guest addresses
    bool initialized = false;
    RunRecord *records = nullptr;
    std::atomic<bool> running{false};
    pthread_t thread = {};
    bool timer = false;
    SwitchCost cost = {};
    // The LDT, by slot: the guest's LDT in the lower half, translated
    // descriptors of its GDT in the upper one, the flat segments of a guest
    // without tables at the end. value has the descriptor of the guest,
    // native what the processor gets. set_ldt copies the whole table each
    // time, so changes wait for Flush.
    static constexpr unsigned FlatCode = 8190, FlatData = 8191;
    unsigned long long value[8192] = {}, native[8192] = {};
    bool valid[8192] = {};
    unsigned dirty_begin = 8192, dirty_end = 0, gdt_end = 4096;
    unsigned ldt_end = 0;       // no slot of the LDT is valid from here on

    void Set(unsigned slot, unsigned long long desc)
    {
        const unsigned base = unsigned(((desc >> 16) & 0xffffff) | ((desc >> 32) & 0xff000000)) + Bias;
        unsigned long long out = desc & ~((0xffffffull << 16) | (0xffull << 56));
        out |= (static_cast<unsigned long long>(base & 0xffffff) << 16) | (static_cast<unsigned long long>(base >> 24) << 56);
        out |= 3ull << 45;           // ring 3
        out |= 1ull << 40;           // accessed: the processor must not write the table
        value[slot] = desc; valid[slot] = true;
        Put(slot, out);
    }
    void Clear(unsigned slot)
    {
        if (!valid[slot]) return;
        valid[slot] = false; value[slot] = 0;
        Put(slot, 0);
    }
    void Put(unsigned slot, unsigned long long out)
    {
        if (native[slot] == out) return;
        native[slot] = out;
        dirty_begin = std::min(dirty_begin, slot); dirty_end = std::max(dirty_end, slot + 1);
    }
    bool Flush()
    {
        if (dirty_begin >= dirty_end) return true;
        auto *table = reinterpret_cast<union descriptor *>(native);
        static_assert(sizeof(union descriptor) == 8);
        // NetBSD keeps the first NLDT slots (sys/arch/x86/x86/sys_machdep.c).
        const unsigned begin = std::max(dirty_begin, unsigned(NLDT));
        if (dirty_begin < NLDT)
            for (unsigned slot = dirty_begin; slot < std::min(dirty_end, unsigned(NLDT)); ++slot)
                if (native[slot])
                {
                    static bool said = false;
                    if (!said) { said = true; fprintf(stderr, "CPU netbsd: LDT slot %u belongs to the kernel\n", slot); }
                    return false;
                }
        if (begin < dirty_end && i386_set_ldt(int(begin), table + begin, int(dirty_end - begin)) < 0) return false;
        ++cost.descriptor_calls;
        dirty_begin = 8192; dirty_end = 0;
        return true;
    }
    static bool Reserve(unsigned address, unsigned size)
    {
        return mmap(Linear(address), size, PROT_NONE, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE | MAP_FIXED, -1, 0) != MAP_FAILED;
    }
    bool Initialize()
    {
        if (initialized) return true;
        // Nothing of the host may lie where the guest will: MAP_FIXED would
        // take it away without a word.
        for (const auto &span : Usable)
            for (uint64_t at = span.begin; at < span.end; at += 0x1000000)
            {
                const unsigned size = unsigned(std::min<uint64_t>(0x1000000, span.end - at));
                void *wanted = Linear(unsigned(at));
                void *got = mmap(wanted, size, PROT_NONE, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE | MAP_TRYFIXED, -1, 0);
                if (got != wanted)
                {
                    fprintf(stderr, "CPU netbsd: guest addresses %08x-%08x are taken (%s)\n", unsigned(at), unsigned(at + size - 1),
                            got == MAP_FAILED ? strerror(errno) : "moved");
                    return false;
                }
            }
        for (int resource : {RLIMIT_NOFILE, RLIMIT_DATA})
        {
            rlimit limit;
            if (!getrlimit(resource, &limit) && limit.rlim_cur < limit.rlim_max)
            { limit.rlim_cur = limit.rlim_max; setrlimit(resource, &limit); }
        }
        for (int signal : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGVTALRM, SIGRTMIN + 6})
        {
            struct sigaction action = {};
            action.sa_sigaction = neo98_nb_signal;
            action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART;
            sigfillset(&action.sa_mask);
            if (sigaction(signal, &action, nullptr)) return false;
        }
        Set(FlatCode, 0x00cffb000000ffffull);
        Set(FlatData, 0x00cff3000000ffffull);
        return initialized = Flush();
    }
    static uint64_t Microseconds()
    { timespec now; clock_gettime(CLOCK_MONOTONIC, &now); return uint64_t(now.tv_sec) * 1000000 + uint64_t(now.tv_nsec) / 1000; }
};
Arena &TheArena() { static auto *value = new Arena; return *value; }
// The guest's signals run on a stack of the host, one for each thread.
bool SignalStack()
{
    static thread_local bool done = false;
    if (done) return true;
    constexpr size_t bytes = 65536;
    void *memory = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (memory == MAP_FAILED) return false;
    stack_t stack = {}; stack.ss_sp = memory; stack.ss_size = bytes;
    return done = !sigaltstack(&stack, nullptr);
}

class NetbsdCpu;
std::vector<NetbsdCpu *> processors; // under the mutex of the arena
class NetbsdCpu final : public Cpu
{
    PageBytes rights, gate_ready, bp_gate;
    struct Shared { unsigned address, size; unsigned char *host; };
    std::vector<Shared> shared, state_shared;
    unsigned long long ldt_snapshot[4096] = {};
    unsigned ldt_snapshot_base = ~0u, ldt_snapshot_count = 0;
    unsigned ldt_used = 0;  // no descriptor of the snapshot is valid from here on
    bool ldt_whole = true;  // something may have been written anywhere in the table
    void LdtTouched(unsigned address, unsigned size)
    {
        if (state.ldtr.base && address <= state.ldtr.base + state.ldtr.limit && uint64_t(address) + size > state.ldtr.base) ldt_whole = true;
    }
    NativeContext state;
    std::atomic<bool> requested{false};
    Frame *frame = nullptr;
    unsigned gate_begin = 0, gate_end = 0;
    GateHook gate = nullptr;
    bool execute_gate_code = false, return_gates = false;
    struct InstructionTrace { unsigned address; TraceHook hook; void *context; };
    std::vector<InstructionTrace> instruction_traces;
    FaultHook fault = nullptr;
    InterruptHook interrupt = nullptr;
    PortInputHook port_in = nullptr;
    PortOutputHook port_out = nullptr;
    BudgetHook budget = nullptr, time_slice = nullptr;
    WriteHook write_hook = nullptr;
    void *write_context = nullptr;
    std::vector<unsigned char> write_armed;
    void *gate_context = nullptr, *fault_context = nullptr, *interrupt_context = nullptr;
    void *port_context = nullptr, *budget_context = nullptr, *time_context = nullptr;
    unsigned long long entries = 0, gate_calls = 0, signals = 0, steps = 0;

    std::vector<Mapping> mappings; // sorted by address
    std::vector<MapRun> layout;
    bool layout_stale = true;
    // Prepared gate pages: the guest's bytes with a far call in place of
    // each entry.
    std::shared_ptr<Backing> gate_backing;
    unsigned char *gate_bytes = nullptr;
    unsigned gate_pages = 0;
    // Small mappings share a file; a large one has its own, and closing it
    // gives its pages back.
    static constexpr unsigned PoolBytes = 0x400000, OwnFile = 0x40000;
    std::shared_ptr<Backing> pool;
    uint64_t pool_used = PoolBytes;

    // ---- Views of the host ------------------------------------------------
    // A view shows the guest addresses [begin, begin + size) in one piece.
    // Pointers into it stay good, so a view lives as long as the processor.
    struct HostView { unsigned begin; unsigned size; unsigned char *host; };
    static constexpr unsigned Chunk = 0x100000;
    std::vector<HostView> views;
    int chunk_view[4096];
    const Mapping *Find(unsigned address) const
    {
        auto it = std::upper_bound(mappings.begin(), mappings.end(), address, [](unsigned a, const Mapping &m) { return a < m.address; });
        if (it == mappings.begin()) return nullptr;
        --it;
        return address - it->address < it->size ? &*it : nullptr;
    }
    bool ShowInView(const HostView &view, const Mapping &map)
    {
        const uint64_t begin = std::max<uint64_t>(view.begin, map.address), end = std::min(uint64_t(view.begin) + view.size, uint64_t(map.address) + map.size);
        if (begin >= end) return true;
        return mmap(view.host + (begin - view.begin), size_t(end - begin), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, map.backing->fd,
                    off_t(map.offset + begin - map.address)) != MAP_FAILED;
    }
    void HideInViews(unsigned address, unsigned size)
    {
        for (const auto &view : views)
        {
            const uint64_t begin = std::max<uint64_t>(view.begin, address), end = std::min(uint64_t(view.begin) + view.size, uint64_t(address) + size);
            if (begin < end)
                mmap(view.host + (begin - view.begin), size_t(end - begin), PROT_NONE, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE | MAP_FIXED, -1, 0);
        }
    }
    // The host address of a guest byte whose view covers [address, address
    // + size); null when the host has no room for the view.
    unsigned char *View(unsigned address, unsigned size)
    {
        const unsigned first = address / Chunk, last = unsigned((uint64_t(address) + (size ? size : 1) - 1) / Chunk);
        if (const int index = chunk_view[first]; index >= 0)
        {
            const auto &view = views[size_t(index)];
            if (uint64_t(address) + size <= uint64_t(view.begin) + view.size) return view.host + (address - view.begin);
        }
        const uint64_t bytes = uint64_t(last - first + 1) * Chunk;
        if (bytes > 0x20000000) return nullptr;
        void *host = mmap(nullptr, size_t(bytes), PROT_NONE, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE, -1, 0);
        if (host == MAP_FAILED) return nullptr;
        const HostView view{first * Chunk, unsigned(bytes), static_cast<unsigned char *>(host)};
        for (const auto &map : mappings)
            if (!ShowInView(view, map)) { munmap(host, size_t(bytes)); return nullptr; }
        views.push_back(view);
        for (unsigned chunk = first; chunk <= last; ++chunk) chunk_view[chunk] = int(views.size() - 1);
        return view.host + (address - view.begin);
    }
    bool Copy(unsigned address, void *data, unsigned size, bool write)
    {
        auto *at = static_cast<unsigned char *>(data);
        while (size)
        {
            const unsigned part = std::min(size, Chunk - address % Chunk);
            unsigned char *host = View(address, part);
            if (!host) return false;
            if (write) memcpy(host, at, part); else memcpy(at, host, part);
            address += part; at += part; size -= part;
        }
        return true;
    }
    bool InGate(unsigned address) const { return gate && address >= gate_begin && address <= gate_end; }
    unsigned long long Descriptor(unsigned selector) const
    {
        if (!selector) return 0;
        const auto &table = selector & 4 ? state.ldtr : state.gdtr;
        unsigned long long result = 0;
        unsigned index = selector >> 3;
        if (table.base && index * 8 + 7 <= table.limit && Has(table.base + index * 8, 8))
            const_cast<NetbsdCpu *>(this)->Copy(table.base + index * 8, &result, 8, false);
        return result;
    }
    unsigned Base(unsigned selector) const
    {
        auto desc = Descriptor(selector);
        return ((desc >> 16) & 0xffffff) | ((desc >> 32) & 0xff000000);
    }
    bool Bits32(unsigned selector) const
    {
        const auto &table = selector & 4 ? state.ldtr : state.gdtr;
        return !table.base || (Descriptor(selector) & (1ull << 54));
    }
    unsigned InstructionAddress() const { return Base(state.regs[Reg::Cs]) + state.regs[Reg::Eip]; }
    // The faulting instruction of a device access, run against Read and
    // Write. These are the forms of VGA code: MOV between register or
    // immediate and memory, MOVZX/MOVSX, TEST and CMP, and MOVS, STOS and LODS
    // with or without REP. Any other instruction stops the run with CpuError::Device.
    bool DeviceInstruction()
    {
        const bool code32 = Bits32(state.regs[Reg::Cs]);
        const unsigned ip = InstructionAddress();
        unsigned char code[15] = {};
        unsigned length = 0, at = 0;
        while (length < sizeof code && !Read(ip + length, code + length, 1)) ++length;
        bool operand32 = code32, address32 = code32, rep = false;
        int segment = -1;
        for (;; ++at)
        {
            if (at >= length) return false;
            const unsigned char b = code[at];
            if (b == 0x66) operand32 = !code32;
            else if (b == 0x67) address32 = !code32;
            else if (b == 0xf3) rep = true;
            else if (b == 0x26 || b == 0x2e || b == 0x36 || b == 0x3e) segment = Reg::Es + ((b >> 3) & 3);
            else if (b == 0x64 || b == 0x65) segment = Reg::Fs + (b & 1);
            else break;
        }
        auto take = [&](unsigned bytes, unsigned &value) {
            if (at + bytes > length) return false;
            value = 0;
            for (unsigned n = 0; n < bytes; ++n) value |= unsigned(code[at++]) << (8 * n);
            return true;
        };
        // The register operand: 8-bit numbers 4 to 7 are AH, CH, DH and BH.
        auto get = [&](unsigned reg, unsigned size) -> unsigned {
            if (size == 1) return reg < 4 ? state.regs[reg] & 255 : (state.regs[reg - 4] >> 8) & 255;
            return size == 2 ? state.regs[reg] & 65535 : unsigned(state.regs[reg]);
        };
        auto set = [&](unsigned reg, unsigned size, unsigned value) {
            if (size == 4) state.regs[reg] = value;
            else if (size == 2) state.regs[reg] = (state.regs[reg] & 0xffff0000u) | (value & 65535);
            else if (reg < 4) state.regs[reg] = (state.regs[reg] & ~255u) | (value & 255);
            else state.regs[reg - 4] = (state.regs[reg - 4] & ~0xff00u) | ((value & 255) << 8);
        };
        auto memory = [&](unsigned address, unsigned size, unsigned &value, bool write) {
            if (write) return Write(address, &value, size) == CpuError::Ok;
            value = 0;
            return Read(address, &value, size) == CpuError::Ok;
        };
        // The linear address of a ModRM memory operand; false for a register.
        auto operand = [&](unsigned modrm, unsigned &address) {
            const unsigned mode = modrm >> 6, rm = modrm & 7;
            if (mode == 3) return false;
            unsigned offset = 0, displacement = 0, bytes = 0;
            int base_segment = Reg::Ds;
            if (address32)
            {
                unsigned base = rm;
                bytes = mode == 1 ? 1 : mode == 2 ? 4 : 0;
                if (rm == 4)
                {
                    unsigned sib = 0;
                    if (!take(1, sib)) return false;
                    base = sib & 7;
                    const unsigned index = (sib >> 3) & 7;
                    if (index != 4) offset += unsigned(state.regs[index]) << (sib >> 6);
                }
                if (mode == 0 && base == 5) bytes = 4;
                else
                {
                    offset += state.regs[base];
                    if (base == Reg::Esp || base == Reg::Ebp) base_segment = Reg::Ss;
                }
            }
            else
            {
                static const int first[8] = {Reg::Ebx, Reg::Ebx, Reg::Ebp, Reg::Ebp, Reg::Esi, Reg::Edi, Reg::Ebp, Reg::Ebx};
                static const int second[8] = {Reg::Esi, Reg::Edi, Reg::Esi, Reg::Edi, -1, -1, -1, -1};
                bytes = mode == 1 ? 1 : mode == 2 ? 2 : 0;
                if (mode == 0 && rm == 6) bytes = 2;
                else
                {
                    offset = state.regs[first[rm]] + (second[rm] >= 0 ? state.regs[second[rm]] : 0);
                    if (first[rm] == Reg::Ebp) base_segment = Reg::Ss;
                }
            }
            if (!take(bytes, displacement)) return false;
            if (bytes == 1) displacement = unsigned(int(static_cast<signed char>(displacement)));
            offset += displacement;
            if (!address32) offset &= 65535;
            address = Base(state.regs[segment >= 0 ? segment : base_segment]) + offset;
            return true;
        };
        unsigned op = code[at++], value = 0, address = 0;
        const unsigned wide = operand32 ? 4 : 2;
        if (op == 0x88 || op == 0x89 || op == 0x8a || op == 0x8b || op == 0xc6 || op == 0xc7)
        {
            unsigned modrm = 0;
            if (!take(1, modrm) || !operand(modrm, address)) return false;
            const unsigned size = op & 1 ? wide : 1, reg = (modrm >> 3) & 7;
            if (op >= 0xc6)
            {
                if (reg || !take(size, value) || !memory(address, size, value, true)) return false;
            }
            else if (op & 2)
            {
                if (!memory(address, size, value, false)) return false;
                set(reg, size, value);
            }
            else if (value = get(reg, size), !memory(address, size, value, true)) return false;
        }
        else if (op == 0x84 || op == 0x85 || (op >= 0x38 && op <= 0x3b) || op == 0xf6 || op == 0xf7 ||
                 op == 0x80 || op == 0x81 || op == 0x83)
        {
            // TEST and CMP read the memory operand and leave only the flags:
            // the way a program probes for the VGA window before it draws.
            unsigned modrm = 0, other = 0;
            if (!take(1, modrm) || !operand(modrm, address)) return false;
            const unsigned digit = (modrm >> 3) & 7, size = op & 1 ? wide : 1;
            const bool test = op == 0x84 || op == 0x85 || op >= 0xf6;
            if (op >= 0x80)
            {
                if (digit != (test ? 0u : 7u) || !take(op == 0x83 ? 1 : size, other)) return false;
                if (op == 0x83) other = unsigned(int(static_cast<signed char>(other)));
            }
            else other = get(digit, size);
            if (!memory(address, size, value, false)) return false;
            const unsigned sign = 1u << (8 * size - 1), range = sign | (sign - 1);
            other &= range;
            const bool reversed = op == 0x3a || op == 0x3b;
            const unsigned left = reversed ? other : value, right = reversed ? value : other;
            unsigned result = left & right, flags = 0;
            if (!test)
            {
                result = (left - right) & range;
                if (left < right) flags |= 1;
                if ((left ^ right ^ result) & 0x10) flags |= 0x10;
                if ((left ^ right) & (left ^ result) & sign) flags |= 0x800;
            }
            if (!result) flags |= 0x40;
            if (result & sign) flags |= 0x80;
            if (!(__builtin_popcount(result & 255) & 1)) flags |= 4;
            state.regs[Reg::Eflags] = (state.regs[Reg::Eflags] & ~0x8d5u) | flags;
        }
        else if (op == 0x0f)
        {
            unsigned second = 0, modrm = 0;
            if (!take(1, second) || (second != 0xb6 && second != 0xb7 && second != 0xbe && second != 0xbf) ||
                !take(1, modrm) || !operand(modrm, address))
                return false;
            const unsigned size = second & 1 ? 2 : 1;
            if (!memory(address, size, value, false)) return false;
            if (second & 8) value = size == 1 ? unsigned(int(static_cast<signed char>(value))) : unsigned(int(static_cast<short>(value)));
            set((modrm >> 3) & 7, wide, value);
        }
        else if (op >= 0xa0 && op <= 0xa3)
        {
            unsigned offset = 0;
            if (!take(address32 ? 4 : 2, offset)) return false;
            address = Base(state.regs[segment >= 0 ? segment : Reg::Ds]) + offset;
            const unsigned size = op & 1 ? wide : 1;
            if (op & 2)
            {
                value = get(Reg::Eax, size);
                if (!memory(address, size, value, true)) return false;
            }
            else
            {
                if (!memory(address, size, value, false)) return false;
                set(Reg::Eax, size, value);
            }
        }
        else if (op == 0xa4 || op == 0xa5 || op == 0xaa || op == 0xab || op == 0xac || op == 0xad)
        {
            const unsigned size = op & 1 ? wide : 1, mask = address32 ? ~0u : 65535u;
            const unsigned step = (state.regs[Reg::Eflags] & 0x400) ? -size : size;
            const unsigned source = Base(state.regs[segment >= 0 ? segment : Reg::Ds]), target = Base(state.regs[Reg::Es]);
            auto advance = [&](int reg) { state.regs[reg] = (state.regs[reg] & ~mask) | ((state.regs[reg] + step) & mask); };
            unsigned count = rep ? state.regs[Reg::Ecx] & mask : 1;
            for (; count; --count)
            {
                if (op != 0xaa && op != 0xab)
                {
                    if (!memory(source + (state.regs[Reg::Esi] & mask), size, value, false)) return false;
                    if (op >= 0xac) set(Reg::Eax, size, value);
                }
                else value = get(Reg::Eax, size);
                if (op < 0xac && !memory(target + (state.regs[Reg::Edi] & mask), size, value, true)) return false;
                if (op != 0xaa && op != 0xab) advance(Reg::Esi);
                if (op < 0xac) advance(Reg::Edi);
                if (rep) state.regs[Reg::Ecx] = (state.regs[Reg::Ecx] & ~mask) | ((count - 1) & mask);
            }
        }
        else
            return false;
        const unsigned eip = state.regs[Reg::Eip] + at;
        state.regs[Reg::Eip] = code32 ? eip : eip & 65535;
        return true;
    }
    // Name the instruction the engine stops at, for the log and the crash
    // report: the bytes say which form is missing.
    void ReportInstruction(const char *what)
    {
        unsigned char code[15] = {};
        unsigned length = 0;
        const unsigned ip = InstructionAddress();
        while (length < sizeof code && !Read(ip + length, code + length, 1)) ++length;
        char text[3 * sizeof code + 1] = {};
        for (unsigned i = 0; i < length; ++i) snprintf(text + 3 * i, 4, " %02x", code[i]);
        fprintf(stderr, "CPU native %s at %08x:%s\n", what, ip, text);
    }
    // CPUID as a program of Win98's time expects it: the features of this
    // processor, but at most leaf 2 and extended leaf 0x80000008. Programs of
    // that time read the highest leaf as a small number; one of them takes
    // only its low four bits and finds no CPUID on a processor that reports
    // 0x10 or 0x20.
    bool CpuidInstruction()
    {
        unsigned char op[2] = {};
        if (Read(InstructionAddress(), op, 2) || op[0] != 0x0f || op[1] != 0xa2) return false;
        const unsigned leaf = state.regs[Reg::Eax], sub = state.regs[Reg::Ecx];
        unsigned top = 0, extended = 0, a = 0, b = 0, c = 0, d = 0;
        __cpuid_count(0, 0, top, b, c, d);
        __cpuid_count(0x80000000u, 0, extended, b, c, d);
        top = std::min(top, 2u);
        extended = std::min(extended, 0x80000008u);
        a = b = c = d = 0;
        if (leaf <= top || (leaf >= 0x80000000u && leaf <= extended))
            __cpuid_count(leaf, sub, a, b, c, d);
        if (leaf == 0) a = top;
        else if (leaf == 0x80000000u) a = extended;
        // The AMD features of leaf 0x80000001 are empty on a processor
        // without 3DNow!, which is every one since 2011. Today's processors
        // of both makers report features there that came after Win98, and a
        // program of its time takes that register as being about 3DNow!:
        // Expendable tests it against 0xFFFFFFFF where bit 31 was meant and
        // runs FEMMS on anything that is not zero. Empty is what the first
        // Pentium 4 answered.
        if (leaf == 0x80000001u && !(d & (1u << 31))) c = d = 0;
        state.regs[Reg::Eax] = a; state.regs[Reg::Ebx] = b; state.regs[Reg::Ecx] = c; state.regs[Reg::Edx] = d;
        state.regs[Reg::Eip] += 2;
        return true;
    }
    bool ClockInstruction()
    {
        unsigned char op[3] = {};
        if (Read(InstructionAddress(), op, 3) || op[0] != 0x0f) return false;
        const bool rdtscp = op[1] == 1 && op[2] == 0xf9;
        if (op[1] != 0x31 && !rdtscp) return false;
        // Use nanoseconds, as the existing Unicorn host does. Machine pauses
        // are excluded from this counter as well as the Win98 clock APIs.
        timespec now; clock_gettime(CLOCK_MONOTONIC, &now);
        const auto ticks = static_cast<unsigned long long>(now.tv_sec) * 1000000000 + now.tv_nsec - CounterPause() * 1000;
        state.regs[Reg::Eax] = ticks; state.regs[Reg::Edx] = ticks >> 32;
        if (rdtscp) state.regs[Reg::Ecx] = 0;
        state.regs[Reg::Eip] += rdtscp ? 3 : 2;
        return true;
    }
    // 3DNow! on a processor without it. AMD dropped these instructions in
    // 2011, but a program of 1999 may run them without asking CPUID for the
    // feature in the right way: Expendable begins with FEMMS on every
    // processor of today. The invalid-opcode break carries each one out on
    // the MMX registers of the guest: 0F 0E (FEMMS) and 0F 0F /r ib with the
    // operation in the last byte, in 32-bit code with 32-bit addresses.
    // This way is slow. Where CPUID can be answered, the program is not
    // led here (CpuidInstruction); this is for the processors and kernels
    // that cannot trap CPUID, and for a program that does not ask at all.
    bool ThreeDNowInstruction(unsigned until, bool single)
    {
        // These instructions come in runs; each one after the first saves a
        // break and the way back into the guest. Not past the end of the
        // run, and not while the run or the guest counts instructions.
        if (!ThreeDNowStep()) return false;
        for (unsigned more = 0; more < 64 && !single && InstructionAddress() != until &&
                                !(state.regs[Reg::Eflags] & 0x100) && ThreeDNowStep(); ++more) {}
        return true;
    }
    bool ThreeDNowStep()
    {
        if (!Bits32(state.regs[Reg::Cs])) return false;
        const unsigned ip = InstructionAddress();
        unsigned char code[15] = {};
        unsigned length = 0, at = 0;
        while (length < sizeof code && !Read(ip + length, code + length, 1)) ++length;
        int segment = -1;
        for (;; ++at)
        {
            if (at >= length) return false;
            const unsigned char b = code[at];
            if (b == 0x26 || b == 0x2e || b == 0x36 || b == 0x3e) segment = Reg::Es + ((b >> 3) & 3);
            else if (b == 0x64 || b == 0x65) segment = Reg::Fs + (b & 1);
            else break;
        }
        if (at + 2 > length || code[at] != 0x0f) return false;
        if (code[at + 1] != 0x0e && code[at + 1] != 0x0f) return false;
        // Said once: this way is slow, and a program should not need it
        // where CPUID can be answered (CpuidInstruction).
        static bool said = false;
        if (!said) { said = true; fprintf(stderr, "CPU native carries out 3DNow! at %08x\n", ip); }
        if (code[at + 1] == 0x0e)
        {
            // FEMMS: every register empty; their contents are undefined.
            state.fp.ftw = 0;
            state.regs[Reg::Eip] += at + 2;
            return true;
        }
        if (code[at + 1] != 0x0f) return false;
        at += 2;
        auto take = [&](unsigned bytes, unsigned &value) {
            if (at + bytes > length) return false;
            value = 0;
            for (unsigned n = 0; n < bytes; ++n) value |= unsigned(code[at++]) << (8 * n);
            return true;
        };
        unsigned modrm = 0;
        if (!take(1, modrm)) return false;
        const unsigned mode = modrm >> 6, rm = modrm & 7, target = (modrm >> 3) & 7;
        // An MMX register is the significand of a physical x87 register. The
        // saved image lists the registers from the top of the stack, and an
        // MMX instruction leaves the top at 0: turn the image that way first.
        auto *image = reinterpret_cast<unsigned char *>(state.fp.st_space);
        if (const unsigned top = (state.fp.swd >> 11) & 7)
        {
            unsigned char turned[8 * 16];
            for (unsigned physical = 0; physical < 8; ++physical)
                memcpy(turned + physical * 16, image + ((physical - top) & 7) * 16, 16);
            memcpy(image, turned, sizeof turned);
            state.fp.swd &= ~0x3800;
        }
        union Value { unsigned long long q; unsigned d[2]; int i[2]; float f[2]; unsigned short w[4]; short s[4]; unsigned char b[8]; };
        Value a, b;
        memcpy(&a, image + target * 16, 8);
        if (mode == 3) memcpy(&b, image + rm * 16, 8);
        else
        {
            unsigned offset = 0, displacement = 0, bytes = mode == 1 ? 1 : mode == 2 ? 4 : 0, base = rm;
            int base_segment = Reg::Ds;
            if (rm == 4)
            {
                unsigned sib = 0;
                if (!take(1, sib)) return false;
                base = sib & 7;
                const unsigned index = (sib >> 3) & 7;
                if (index != 4) offset += unsigned(state.regs[index]) << (sib >> 6);
            }
            if (mode == 0 && base == 5) bytes = 4;
            else
            {
                offset += state.regs[base];
                if (base == Reg::Esp || base == Reg::Ebp) base_segment = Reg::Ss;
            }
            if (bytes && !take(bytes, displacement)) return false;
            if (bytes == 1) displacement = unsigned(int(static_cast<signed char>(displacement)));
            if (Read(Base(state.regs[segment < 0 ? base_segment : segment]) + offset + displacement, &b, 8)) return false;
        }
        unsigned operation = 0;
        if (!take(1, operation)) return false;
        auto integer = [](float value, long long low, long long high) -> int {
            // Truncation with saturation; a NaN gives the lowest number.
            if (!(value == value)) return int(low);
            const double wide = value;
            return wide <= double(low) ? int(low) : wide >= double(high) ? int(high) : int(wide);
        };
        Value r = a;
        switch (operation)
        {
        case 0x0c: for (int n = 0; n < 2; ++n) r.f[n] = float(b.s[n * 2]); break;                       // PI2FW
        case 0x0d: for (int n = 0; n < 2; ++n) r.f[n] = float(b.i[n]); break;                           // PI2FD
        case 0x1c: for (int n = 0; n < 2; ++n) r.i[n] = integer(b.f[n], -32768, 32767); break;          // PF2IW
        case 0x1d: for (int n = 0; n < 2; ++n) r.i[n] = integer(b.f[n], -2147483648ll, 2147483647ll); break; // PF2ID
        case 0x8a: r.f[0] = a.f[0] - a.f[1]; r.f[1] = b.f[0] - b.f[1]; break;                           // PFNACC
        case 0x8e: r.f[0] = a.f[0] - a.f[1]; r.f[1] = b.f[0] + b.f[1]; break;                           // PFPNACC
        case 0x90: for (int n = 0; n < 2; ++n) r.d[n] = a.f[n] >= b.f[n] ? ~0u : 0; break;              // PFCMPGE
        case 0x94: for (int n = 0; n < 2; ++n) r.f[n] = b.f[n] < a.f[n] ? b.f[n] : a.f[n]; break;       // PFMIN
        case 0x96: r.f[0] = r.f[1] = 1.0f / b.f[0]; break;                                              // PFRCP
        case 0x97:                                                                                      // PFRSQRT
            r.f[0] = 1.0f / __builtin_sqrtf(__builtin_fabsf(b.f[0]));
            r.d[0] |= b.d[0] & 0x80000000u;
            r.d[1] = r.d[0];
            break;
        case 0x9a: for (int n = 0; n < 2; ++n) r.f[n] = a.f[n] - b.f[n]; break;                         // PFSUB
        case 0x9e: for (int n = 0; n < 2; ++n) r.f[n] = a.f[n] + b.f[n]; break;                         // PFADD
        case 0xa0: for (int n = 0; n < 2; ++n) r.d[n] = a.f[n] > b.f[n] ? ~0u : 0; break;               // PFCMPGT
        case 0xa4: for (int n = 0; n < 2; ++n) r.f[n] = b.f[n] > a.f[n] ? b.f[n] : a.f[n]; break;       // PFMAX
        // PFRCP and PFRSQRT above give the full precision at once, so the
        // steps that refine their estimate hand the operand on: PFRCPIT1,
        // PFRSQIT1 and PFRCPIT2 then end with the estimate, which is exact.
        case 0xa6: case 0xa7: case 0xb6: r = b; break;
        case 0xaa: for (int n = 0; n < 2; ++n) r.f[n] = b.f[n] - a.f[n]; break;                         // PFSUBR
        case 0xae: r.f[0] = a.f[0] + a.f[1]; r.f[1] = b.f[0] + b.f[1]; break;                           // PFACC
        case 0xb0: for (int n = 0; n < 2; ++n) r.d[n] = a.f[n] == b.f[n] ? ~0u : 0; break;              // PFCMPEQ
        case 0xb4: for (int n = 0; n < 2; ++n) r.f[n] = a.f[n] * b.f[n]; break;                         // PFMUL
        case 0xb7: for (int n = 0; n < 4; ++n) r.w[n] = (unsigned short)((int(a.s[n]) * int(b.s[n]) + 0x8000) >> 16); break; // PMULHRW
        case 0xbb: r.d[0] = b.d[1]; r.d[1] = b.d[0]; break;                                             // PSWAPD
        case 0xbf: for (int n = 0; n < 8; ++n) r.b[n] = (unsigned char)((a.b[n] + b.b[n] + 1) >> 1); break; // PAVGUSB
        default: return false;
        }
        // As after every MMX instruction: all registers in use, and the
        // exponent of the one written all ones.
        memcpy(image + target * 16, &r, 8);
        memset(image + target * 16 + 8, 0xff, 2);
        state.fp.ftw = 0xff;
        state.regs[Reg::Eip] += at;
        return true;
    }
    int Protection(unsigned address, unsigned prot) const
    {
        int result = prot & 7;
        if (write_hook && (result & PROT_WRITE) && write_armed[address / Page]) result &= ~PROT_WRITE;
        return result;
    }
    unsigned Range(unsigned address, unsigned size, int occupied) const
    {
        if (!size || (address % Page) || (size % Page) ||
            static_cast<unsigned long long>(address) + size > AddressBytes)
            return CpuError::Argument;
        for (unsigned long long a = address; a < static_cast<unsigned long long>(address) + size; a += Page)
            if (bool(rights[a / Page] & Mapped) != bool(occupied))
                return occupied ? CpuError::NoMemory : CpuError::Map;
        return CpuError::Ok;
    }
    // The device range of MapDevice stays unmapped in the guest, so every
    // guest access there faults; DeviceInstruction then performs it through
    // Read and Write, which reach the device.
    DeviceAccess device_access = nullptr;
    void *device_context = nullptr;
    unsigned device_base = 0, device_size = 0;
    bool InDevice(unsigned long long address) const
    { return device_access && address >= device_base && address < static_cast<unsigned long long>(device_base) + device_size; }
    bool WithinDevice(unsigned address, unsigned size) const
    { return size && InDevice(address) && InDevice(static_cast<unsigned long long>(address) + size - 1); }
    bool Has(unsigned address, unsigned size) const
    {
        if (static_cast<unsigned long long>(address) + size > AddressBytes) return false;
        for (unsigned long long a = address; a < static_cast<unsigned long long>(address) + size;)
        {
            if (!(rights[a / Page] & Mapped)) return false;
            a = (a / Page + 1) * Page;
        }
        return true;
    }
    // Segment values in Win98's GDT differ from Linux's selectors. These
    // instructions need service even though arithmetic and memory code run
    // unchanged. The first backend supports register operands only.
    bool SegmentInstruction()
    {
        const unsigned ip = InstructionAddress();
        unsigned char op[3] = {};
        if (Read(ip, op, 2)) return false;
        unsigned prefix = op[0] == 0x66;
        const bool wide = Bits32(state.regs[Reg::Cs]) != bool(prefix);
        if (prefix && Read(ip + 1, op, 2)) return false;
        if ((op[0] != 0x8e && op[0] != 0x8c) || (op[1] & 0xc0) != 0xc0) return false;
        const unsigned seg = (op[1] >> 3) & 7, reg = op[1] & 7;
        if (seg > 5 || (op[0] == 0x8e && seg == 1)) return false;
        // A selector without a present descriptor faults at the load, as on
        // the processor: the general protection fault goes to the interrupt
        // handler with the load as its instruction. Taken as it is, the
        // register would make the next entry fail instead.
        if (op[0] == 0x8e && (state.regs[reg] & 0xfffc) &&
            Selector(state.regs[reg] & 0xffff, false) == ~0u) return false;
        if (op[0] == 0x8e) state.regs[Reg::Es + seg] = state.regs[reg] & 0xffff;
        else state.regs[reg] = !wide ? (state.regs[reg] & 0xffff0000) | state.regs[Reg::Es + seg]
                                    : state.regs[Reg::Es + seg];
        state.regs[Reg::Eip] += 2 + prefix;
        return true;
    }
    bool PortInstruction()
    {
        unsigned char op[2];
        const unsigned ip = InstructionAddress();
        if (Read(ip, op, 2)) return false;
        const unsigned prefix = op[0] == 0x66;
        if (prefix && Read(ip + 1, op, 2)) return false;
        if (op[0] < 0xe4 || op[0] > 0xef || (op[0] >= 0xe8 && op[0] <= 0xeb)) return false;
        bool output = op[0] & 2, immediate = op[0] < 0xe8;
        const bool wide = Bits32(state.regs[Reg::Cs]) != bool(prefix);
        unsigned size = (op[0] & 1) ? (wide ? 4 : 2) : 1, mask = size == 1 ? 255 : size == 2 ? 65535 : ~0u;
        unsigned port = immediate ? op[1] : state.regs[Reg::Edx] & 0xffff;
        if (output && port_out) port_out(*this, port, size, state.regs[Reg::Eax] & mask, port_context);
        else if (!output && port_in)
            state.regs[Reg::Eax] = (state.regs[Reg::Eax] & ~mask) | (port_in(*this, port, size, port_context) & mask);
        else return false;
        state.regs[Reg::Eip] += (immediate ? 2 : 1) + prefix;
        return true;
    }
    // An alignment check (trap 17) is none of the guest's faults. The flag AC
    // checks accesses only with AM set in CR0. Linux sets it, Windows 98 does
    // not, and the usual test for a 486 turns the flag over and leaves it:
    // Enter the Matrix goes on with it set and reads a dword at an odd
    // address in its next function. The flag goes, and the instruction runs
    // again. PUSHF on a stack that is not aligned is done here instead, with
    // the flag in what it stores: the test asks for it that way, and a
    // processor that loses the flag is a 386. False without the flag: a
    // kernel with split_lock_detect=fatal reports a LOCK across two cache
    // lines with this trap too, and running that again changes nothing.
    bool AlignmentCheck()
    {
        constexpr unsigned Ac = 0x40000;
        if (!(state.regs[Reg::Eflags] & Ac)) return false;
        const unsigned ip = InstructionAddress();
        unsigned char op = 0;
        const bool prefix = !Read(ip, &op, 1) && op == 0x66;
        if ((!prefix || !Read(ip + 1, &op, 1)) && op == 0x9c)
        {
            const unsigned size = Bits32(state.regs[Reg::Cs]) != prefix ? 4 : 2;
            const unsigned mask = Bits32(state.regs[Reg::Ss]) ? ~0u : 0xffffu;
            const unsigned top = (state.regs[Reg::Esp] - size) & mask;
            const unsigned address = Base(state.regs[Reg::Ss]) + top;
            constexpr unsigned Writable = Mapped | Prot::Write;
            if (top <= mask - (size - 1) && (rights[address / Page] & Writable) == Writable &&
                (rights[(address + size - 1) / Page] & Writable) == Writable)
            {
                // RF and VM are clear in the stored flags.
                const unsigned flags = state.regs[Reg::Eflags] & 0xfcffff;
                if (!Write(address, &flags, size))
                {
                    state.regs[Reg::Esp] = (state.regs[Reg::Esp] & ~mask) | top;
                    state.regs[Reg::Eip] += 1 + prefix;
                    return true;
                }
            }
        }
        state.regs[Reg::Eflags] &= ~Ac;
        return true;
    }
    // UMIP prevents legacy ring-3 reads of CPU status on current Linux.
    // Windows 98 DLLs use SMSW to check that the FPU is enabled. The thread
    // pool of .NET tells the processors apart by the address SGDT stores.
    // SGDT and SIDT answer what Linux and FEX answer a program there: a table
    // of no entries at an address no program can reach.
    bool SystemStatusInstruction()
    {
        const unsigned ip = InstructionAddress();
        unsigned char op[15] = {};
        unsigned length = 0, prefix = 0, segment = Reg::Ds;
        bool segment_override = false;
        auto byte = [&](unsigned &value) {
            if (length == sizeof op || Read(ip + length, op + length, 1)) return false;
            value = op[length++]; return true;
        };
        unsigned first;
        if (!byte(first)) return false;
        while (first == 0x66 || first == 0x64 || first == 0x65 || first == 0x36 || first == 0x3e)
        {
            if (first == 0x66) prefix = 1;
            else { segment_override = true; segment = first == 0x64 ? Reg::Fs : first == 0x65 ? Reg::Gs : first == 0x36 ? Reg::Ss : Reg::Ds; }
            if (!byte(first)) return false;
        }
        unsigned second, modrm;
        if (first != 0x0f || !byte(second) || second != 0x01 || !byte(modrm) || !Bits32(state.regs[Reg::Cs])) return false;
        const unsigned value = state.regs[Reg::Cr0] & 0xffff, mode = modrm >> 6, rm = modrm & 7, kind = (modrm >> 3) & 7;
        const bool table = kind < 2 && mode != 3; // SGDT, SIDT
        if (kind != 4 && !table) return false;
        const unsigned bytes = table ? 6 : 2;
        unsigned char stored[6] = {(unsigned char)value, (unsigned char)(value >> 8)};
        if (table)
        {
            const unsigned base = kind ? 0xffff0000u : 0xfffe0000u;
            stored[0] = stored[1] = 0;
            memcpy(stored + 2, &base, 4);
        }
        if (mode == 3)
            state.regs[rm] = prefix ? (state.regs[rm] & 0xffff0000) | value : value;
        else
        {
            unsigned address = 0, base = rm, displacement = 0, disp_bytes = mode == 1 ? 1 : mode == 2 ? 4 : 0;
            if (rm == 4)
            {
                unsigned sib; if (!byte(sib)) return false;
                base = sib & 7; unsigned index = (sib >> 3) & 7;
                if (index != 4) address += state.regs[index] << (sib >> 6);
            }
            if (mode == 0 && base == 5) disp_bytes = 4;
            else { address += state.regs[base]; if (!segment_override && (base == Reg::Ebp || base == Reg::Esp)) segment = Reg::Ss; }
            for (unsigned n = 0; n < disp_bytes; ++n) { unsigned b; if (!byte(b)) return false; displacement |= b << (8 * n); }
            if (disp_bytes == 1) displacement = static_cast<unsigned>(static_cast<int>(static_cast<signed char>(displacement)));
            address += displacement + Base(state.regs[segment]);
            for (unsigned n = 0; n < bytes; ++n)
            {
                const unsigned p = (address + n) / Page;
                if (!(rights[p] & Mapped) || !(rights[p] & Prot::Write))
                {
                    unsigned reason = (rights[p] & Mapped) ? CpuFault::WriteProtected : CpuFault::WriteUnmapped;
                    if (!fault || !fault(*this, reason, address + n, 1, fault_context)) return false;
                }
            }
            if (Write(address, stored, bytes)) return false;
        }
        state.regs[Reg::Eip] += length; return true;
    }
    // The port models flat Win32 setup at ring zero, then enters Win16 with
    // a RETF that also switches SS:SP. Linux keeps both at hardware ring
    // three, so this one transition needs an explicit register change.
    bool EnterWin16()
    {
        if ((state.regs[Reg::Cs] & 3) || !Bits32(state.regs[Reg::Cs])) return false;
        unsigned char opcode;
        if (Read(InstructionAddress(), &opcode, 1) || opcode != 0xcb) return false;
        unsigned target[4];
        if (Read(Base(state.regs[Reg::Ss]) + state.regs[Reg::Esp], target, sizeof target) || (target[1] & 7) != 7) return false;
        state.regs[Reg::Eip] = target[0]; state.regs[Reg::Cs] = target[1] & 0xffff;
        state.regs[Reg::Esp] = target[2]; state.regs[Reg::Ss] = target[3] & 0xffff;
        return true;
    }
    unsigned FullTag() const
    {
        unsigned tag = 0, top = (state.fp.swd >> 11) & 7;
        for (unsigned physical = 0; physical < 8; ++physical)
        {
            unsigned kind = 3;
            if (state.fp.ftw & (1u << physical))
            {
                const auto *data = reinterpret_cast<const unsigned char *>(state.fp.st_space) + ((physical - top) & 7) * 16;
                uint64_t mantissa; uint16_t exponent;
                memcpy(&mantissa, data, 8); memcpy(&exponent, data + 8, 2);
                exponent &= 0x7fff;
                kind = !exponent && !mantissa ? 1 : exponent == 0x7fff || !(mantissa >> 63) ? 2 : 0;
            }
            tag |= kind << (physical * 2);
        }
        return tag;
    }
  public:
    CpuBackend Backend() const override { return CpuBackend::Native; }
    bool Runs16Bit() const override { return true; }
    // A descriptor of the guest GDT lies in the upper half of the Linux LDT
    // (Selector), and the guest reads that LDT selector with MOV from a
    // segment register.
    unsigned GuestSelector(unsigned value) const override
    {
        const unsigned slot = (value & 0xffff) >> 3;
        return (value & 4) && slot >= 4096 ? (slot - 4096) * 8 | (value & 3) : value;
    }
    unsigned Get(int reg, unsigned &value) override
    {
        if (reg < 0 || reg >= Reg::Fp0) return CpuError::Argument;
        switch (reg)
        {
        case Reg::Fpcw: value = state.fp.cwd; break;
        case Reg::Fpsw: value = state.fp.swd; break;
        case Reg::Fptag: value = FullTag(); break;
        case Reg::Fip: value = state.fp.rip; break;
        case Reg::Fdp: value = state.fp.rdp; break;
        case Reg::Fop: value = state.fp.fop; break;
        case Reg::Mxcsr: value = state.fp.mxcsr; break;
        default: value = state.regs[reg];
        }
        return CpuError::Ok;
    }
    unsigned Set(int reg, unsigned value) override
    {
        if (reg < 0 || reg >= Reg::Fp0) return CpuError::Argument;
        switch (reg)
        {
        case Reg::Fpcw: state.fp.cwd = value; break;
        case Reg::Fpsw: state.fp.swd = value; break;
        case Reg::Fptag:
            state.fp.ftw = 0;
            for (unsigned i = 0; i < 8; ++i) if (((value >> (i * 2)) & 3) != 3) state.fp.ftw |= 1u << i;
            break;
        case Reg::Fip: state.fp.rip = value; break;
        case Reg::Fdp: state.fp.rdp = value; break;
        case Reg::Fop: state.fp.fop = value; break;
        case Reg::Mxcsr: state.fp.mxcsr = value; break;
        default: state.regs[reg] = value;
        }
        return CpuError::Ok;
    }
    unsigned GetWide(int reg, void *out) override
    {
        if (!out) return CpuError::Argument;
        if (reg == Reg::Gdtr || reg == Reg::Ldtr) *static_cast<DescriptorTable *>(out) = reg == Reg::Gdtr ? state.gdtr : state.ldtr;
        else if (reg >= Reg::Fp0 && reg <= Reg::Fp7) memcpy(out, state.fp.st_space + (((reg - Reg::Fp0) - ((state.fp.swd >> 11) & 7)) & 7) * 4, 16);
        else if (reg >= Reg::Xmm0 && reg <= Reg::Xmm7) memcpy(out, state.fp.xmm_space + (reg - Reg::Xmm0) * 4, 16);
        else return CpuError::Argument;
        return CpuError::Ok;
    }
    unsigned SetWide(int reg, const void *in) override
    {
        if (!in) return CpuError::Argument;
        if (reg == Reg::Gdtr || reg == Reg::Ldtr) (reg == Reg::Gdtr ? state.gdtr : state.ldtr) = *static_cast<const DescriptorTable *>(in);
        else if (reg >= Reg::Fp0 && reg <= Reg::Fp7) memcpy(state.fp.st_space + (((reg - Reg::Fp0) - ((state.fp.swd >> 11) & 7)) & 7) * 4, in, 16);
        else if (reg >= Reg::Xmm0 && reg <= Reg::Xmm7) memcpy(state.fp.xmm_space + (reg - Reg::Xmm0) * 4, in, 16);
        else return CpuError::Argument;
        return CpuError::Ok;
    }
    unsigned NewContext(CpuContext *&out) override
    {
        out = reinterpret_cast<CpuContext *>(new (std::nothrow) NativeContext);
        return out ? CpuError::Ok : CpuError::NoMemory;
    }
    void FreeContext(CpuContext *context) override { delete reinterpret_cast<NativeContext *>(context); }
    unsigned Save(CpuContext *context) override
    {
        if (!context) return CpuError::Argument;
        *reinterpret_cast<NativeContext *>(context) = state; return CpuError::Ok;
    }
    unsigned Restore(const CpuContext *context) override
    {
        if (!context) return CpuError::Argument;
        state = *reinterpret_cast<const NativeContext *>(context); return CpuError::Ok;
    }
    unsigned ContextGet(const CpuContext *context, int reg, unsigned &value) override
    {
        if (!context) return CpuError::Argument;
        auto previous = state;
        state = *reinterpret_cast<const NativeContext *>(context);
        unsigned result = Get(reg, value); state = previous; return result;
    }
    unsigned MapDevice(unsigned address, unsigned size, DeviceAccess access, void *context) override
    {
        if (device_access || !access || Range(address, size, 0)) return CpuError::Argument;
        device_base = address; device_size = size; device_access = access; device_context = context;
        return CpuError::Ok;
    }
    unsigned InvalidateCode(unsigned, unsigned) override { return CpuError::Ok; }
    unsigned FlushCode() override { return CpuError::Ok; }
    unsigned SetFaultHook(FaultHook hook, void *context) override { fault = hook; fault_context = context; return CpuError::Ok; }
    unsigned SetInterruptHook(InterruptHook hook, void *context) override { interrupt = hook; interrupt_context = context; return CpuError::Ok; }
    unsigned SetPortHooks(PortInputHook in, PortOutputHook out, void *context) override
    { port_in = in; port_out = out; port_context = context; return CpuError::Ok; }
    unsigned SetBudgetHook(BudgetHook hook, void *context, bool &counted) override
    { budget = hook; budget_context = context; counted = false; return CpuError::Ok; }
    unsigned WatchWrites(WriteHook hook, void *context) override
    {
        if (write_armed.empty()) write_armed.assign(Pages, 0);
        write_hook = hook; write_context = context;
        return CpuError::Ok;
    }
    void UnwatchWrites() override
    {
        if (!write_hook) return;
        write_hook = nullptr;
        for (size_t p = 0; p < write_armed.size(); ++p)
            if (write_armed[p])
            {
                write_armed[p] = 0;
                if (rights[p] & Mapped) ApplyPage(unsigned(p * Page));
            }
    }
    void RearmWrites(unsigned address, unsigned size) override
    {
        if (!write_hook || !size) return;
        for (unsigned long long p = address / Page; p <= (static_cast<unsigned long long>(address) + size - 1) / Page; ++p)
            if (!write_armed[p])
            {
                write_armed[p] = 1;
                if ((rights[p] & Mapped) && (rights[p] & Prot::Write)) ApplyPage(unsigned(p * Page));
            }
    }
    // The first write of the guest to an armed page: report it and give the
    // page its write access back.
    bool WatchedWrite(unsigned address)
    {
        const unsigned p = address / Page;
        if (!write_hook || !write_armed[p] || !(rights[p] & Mapped) || !(rights[p] & Prot::Write)) return false;
        write_armed[p] = 0;
        if (!ApplyPage(p * Page)) return false;
        write_hook(*this, p * Page, Page, write_context);
        return true;
    }
    const char *StateRefusal() const override { return nullptr; }
    unsigned ContextBytes() override { return sizeof(NativeContext); }
    bool ContextExport(const CpuContext *context, void *out) override
    { if (!context || !out) return false; memcpy(out, context, sizeof(NativeContext)); return true; }
    bool ContextImport(CpuContext *context, const void *in) override
    { if (!context || !in) return false; memcpy(context, in, sizeof(NativeContext)); return true; }
    bool Regions(RegionVisitor visitor, void *context) override
    {
        for (unsigned p = 0; p < Pages;)
        {
            if (!(rights[p] & Mapped)) { ++p; continue; }
            unsigned end = p + 1;
            auto host_at = [&](unsigned page) -> unsigned char * {
                for (const auto &range : state_shared)
                    if (uint64_t(page) * Page >= range.address && uint64_t(page) * Page < uint64_t(range.address) + range.size)
                        return range.host + uint64_t(page) * Page - range.address;
                return nullptr;
            };
            unsigned char *host = host_at(p);
            while (end < Pages && rights[end] == rights[p] && host_at(end) == (host ? host + uint64_t(end - p) * Page : nullptr)) ++end;
            visitor(context, p * Page, (end - p) * Page, rights[p] & 7, host);
            p = end;
        }
        return true;
    }
  private:
    // ---- Segments ----------------------------------------------------------
    unsigned Selector(unsigned value, bool code)
    {
        auto &arena = TheArena();
        if (!value) return code ? Arena::FlatCode * 8 + 7 : 0;
        const auto &table = (value & 4) ? state.ldtr : state.gdtr;
        const unsigned index = value >> 3;
        if (!table.base && !(value & 4)) return (code ? Arena::FlatCode : Arena::FlatData) * 8 + 7;
        unsigned long long desc = 0;
        if (index * 8 + 7 > table.limit || Read(table.base + index * 8, &desc, 8)) return ~0u;
        const unsigned slot = index + ((value & 4) ? 0 : 4096);
        if (slot >= Arena::FlatCode || ((value & 4) && index >= 4096) || !(desc & (1ull << 47))) return ~0u;
        // A system descriptor is no segment of a program.
        if (!(desc & (1ull << 44))) return ~0u;
        if (!arena.valid[slot] || arena.value[slot] != desc) arena.Set(slot, desc);
        if (slot >= 4096 && slot >= arena.gdt_end) arena.gdt_end = slot + 1;
        if (slot < 4096 && slot >= arena.ldt_end) arena.ldt_end = slot + 1;
        return slot * 8 + 7;
    }
    // As DirectCpu::SyncGdt and SyncLdt of the Linux engine.
    void SyncGdt()
    {
        auto &arena = TheArena();
        for (unsigned slot = 4096; slot < arena.gdt_end; ++slot)
        {
            if (!arena.valid[slot]) continue;
            const unsigned selector = (slot - 4096) * 8;
            if (Descriptor(selector) != arena.value[slot] && (!state.gdtr.base || Selector(selector, false) == ~0u)) arena.Clear(slot);
        }
    }
    // The table and its snapshot are as large as the first cache of a Pentium M, and this runs at every entry. So only the
    // part in use is compared. What the host writes beyond it is known (Write, HostPointer); what a program writes
    // there itself is found when the use of the new selector faults (Run). True: a descriptor changed.
    bool SyncLdt(bool changed, bool whole = false)
    {
        if (!state.ldtr.base) return false;
        auto &arena = TheArena();
        const unsigned count = std::min(4096u, (state.ldtr.limit + 1) / 8);
        whole |= ldt_whole;
        const auto *table = static_cast<const unsigned char *>(HostPointer(state.ldtr.base, count * 8));
        ldt_whole = !table;
        const bool same_table = table && ldt_snapshot_base == state.ldtr.base && ldt_snapshot_count == count;
        const bool same = same_table && !memcmp(ldt_snapshot, table, (whole ? count : ldt_used) * 8);
        if (same && !changed) return false;
        if (!same)
        {
            if (table) memcpy(ldt_snapshot, table, count * 8);
            else for (unsigned index = 0; index < count; ++index) ldt_snapshot[index] = Descriptor(index * 8 + 7);
            ldt_used = 0;
            for (unsigned index = count; index-- > 0;) if (ldt_snapshot[index] & (1ull << 47)) { ldt_used = index + 1; break; }
        }
        for (unsigned index = 0; index < std::max(ldt_used, arena.ldt_end); ++index)
        {
            const auto desc = index < ldt_used ? ldt_snapshot[index] : 0;
            if (!(desc & (1ull << 47)) || !(desc & (1ull << 44))) { if (arena.valid[index]) arena.Clear(index); }
            else if (!arena.valid[index] || arena.value[index] != desc) arena.Set(index, desc);
        }
        arena.ldt_end = ldt_used;
        ldt_snapshot_base = table ? state.ldtr.base : ~0u; ldt_snapshot_count = count;
        return !same;
    }
    unsigned NativeBase(unsigned selector) const
    {
        if (!(selector & 4)) return 0;
        const auto desc = TheArena().value[(selector >> 3) & 8191];
        return unsigned(((desc >> 16) & 0xffffff) | ((desc >> 32) & 0xff000000));
    }
    unsigned Push(Neo98NetbsdFrame &f)
    {
        for (unsigned i = 0; i < 8; ++i) f.gpr[i] = state.regs[i];
        f.ip = state.regs[Reg::Eip];
        f.flags = (state.regs[Reg::Eflags] & 0x240dd5) | 0x202;
        auto data = [&](unsigned value) {
            const unsigned selector = Selector(value, false);
            return selector == ~0u && !(Descriptor(value) & (1ull << 47)) ? 0u : selector;
        };
        f.segments[0] = data(state.regs[Reg::Es]);
        f.segments[1] = Selector(state.regs[Reg::Cs], true);
        f.segments[2] = Selector(state.regs[Reg::Ss], false);
        f.segments[3] = data(state.regs[Reg::Ds]);
        f.segments[4] = data(state.regs[Reg::Fs]);
        f.segments[5] = data(state.regs[Reg::Gs]);
        for (unsigned selector : f.segments) if (selector == ~0u) return CpuError::Exception;
        if (!f.segments[2]) f.segments[2] = Arena::FlatData * 8 + 7;
        // FXRSTOR refuses reserved bits of MXCSR, and setcontext drops them
        // without a word.
        static const unsigned allowed = [] {
            FloatImage image; asm volatile("fxsave %0" : "=m"(image));
            return image.mxcr_mask ? image.mxcr_mask : 0xffbfu;
        }();
        if (state.fp.mxcsr & ~allowed) return CpuError::Exception;
        memcpy(f.guest_fp, &state.fp, sizeof state.fp);
        f.entry[0] = f.ip; f.entry[1] = f.segments[1];
        f.stack[0] = f.gpr[Reg::Esp]; f.stack[1] = f.segments[2];
        return CpuError::Ok;
    }
    void Segment(unsigned reg, unsigned selector)
    {
        const unsigned slot = selector >> 3;
        if (slot == Arena::FlatCode || slot == Arena::FlatData) return;
        if (selector & 4) state.regs[reg] = slot >= 4096 ? ((slot - 4096) * 8 | (state.regs[reg] & 3)) : (slot * 8 | 4 | (state.regs[reg] & 3));
        else if (!(selector & ~3u)) state.regs[reg] = 0;
    }
    unsigned Pull(Neo98NetbsdFrame &f)
    {
        if (f.event == 1)
        {
            unsigned saved[2];
            const unsigned sp = Bits32(state.regs[Reg::Ss]) ? f.gpr[Reg::Esp] : f.gpr[Reg::Esp] & 0xffff;
            if (Read(NativeBase(f.segments[2]) + sp, saved, sizeof saved)) return CpuError::Exception;
            f.gpr[Reg::Esp] += 8;
            f.segments[1] = saved[1] & 0xffff;
            f.ip = saved[0] - 7;
        }
        // On a general protection fault NetBSD puts its own code selector
        // into the frame of the program (pmap_exec_fixup, the emulated NX
        // of i386). What it replaced was that of the entry: far transfers
        // to another code segment happen in 16-bit programs only, which
        // need the kernel in kernel/ of windows98-eeepc701.
        if (!(f.segments[1] & 4)) f.segments[1] = f.entry[1];
        // The way through the kernel leaves only SP of a 16-bit stack.
        if (f.event == 2 && f.segments[2] == f.stack[1] && (f.segments[2] & 4) &&
            !(TheArena().value[(f.segments[2] >> 3) & 8191] & (1ull << 54)))
            f.gpr[Reg::Esp] = (f.gpr[Reg::Esp] & 0xffff) | (f.stack[0] & 0xffff0000u);
        for (unsigned i = 0; i < 8; ++i) state.regs[i] = f.gpr[i];
        state.regs[Reg::Eip] = f.ip; state.regs[Reg::Eflags] = f.flags;
        for (unsigned i = 0; i < 6; ++i) Segment(Reg::Es + i, f.segments[i]);
        memcpy(&state.fp, f.guest_fp, sizeof state.fp);
        return CpuError::Ok;
    }

    // ---- Pages -------------------------------------------------------------
    bool GatePage(unsigned page) const
    { return gate && execute_gate_code && page * uint64_t(Page) <= gate_end && (page + 1) * uint64_t(Page) > gate_begin; }
    bool GateEntry(unsigned address)
    {
        unsigned char op = 0;
        if (!InGate(address) || !Copy(address, &op, 1, false)) return false;
        return op == 0xf4 || (return_gates && !((address - gate_begin) & 15) && (op == 0xc2 || op == 0xc3));
    }
    // While gate bodies do not run, their pages cannot be accessed at all, as
    // the processor of i386 has no right to execute apart from that to read.
    // An instruction that reads them or stands beside an entry is stepped
    // with the pages shown.
    bool shown = false;
    bool HiddenPage(unsigned page) const
    { return gate && !execute_gate_code && page * uint64_t(Page) <= gate_end && (page + 1) * uint64_t(Page) > gate_begin; }
    void Show(bool value) { if (shown != value) { shown = value; layout_stale = true; } }
    int HostRights(unsigned address) const
    { return !shown && HiddenPage(address / Page) ? 0 : Protection(address, rights[address / Page]); }
    // An entry begins as INT3, whose trap leaves the frame of the guest as it
    // is in 32- and in 16-bit code. The first call from flat code turns it
    // into a far call, which needs no signal; 16-bit code would read those
    // bytes as another instruction, so its entries stay as they are. bp_gate
    // counts what a page has: 0 nothing known, 1 has far calls.
    std::vector<bool> far_gate;
    bool PrepareGate(unsigned page)
    {
        if (gate_ready[page]) return true;
        const unsigned first = gate_begin / Page, count = gate_end / Page - first + 1;
        if (!gate_backing || gate_pages != count)
        {
            if (gate_bytes) munmap(gate_bytes, gate_pages * size_t(Page));
            gate_bytes = nullptr;
            const int fd = memfd_create("neo98-gates", MFD_CLOEXEC);
            if (fd < 0) return false;
            gate_backing = std::make_shared<Backing>(fd);
            if (ftruncate(fd, off_t(count) * Page)) return false;
            void *host = mmap(nullptr, count * size_t(Page), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            if (host == MAP_FAILED) return false;
            gate_bytes = static_cast<unsigned char *>(host); gate_pages = count;
        }
        unsigned char source[Page], *out = gate_bytes + size_t(page - first) * Page;
        if (!Copy(page * Page, source, Page, false)) return false;
        memcpy(out, source, Page);
        const uint64_t begin = std::max<uint64_t>(gate_begin, page * uint64_t(Page)), end = std::min(uint64_t(gate_end) + 1, (page + 1) * uint64_t(Page));
        for (uint64_t at = begin; at < end; at += 8)
        {
            const unsigned offset = unsigned(at) % Page;
            const bool entry = source[offset] == 0xf4 ||
                (return_gates && !((at - gate_begin) & 15) && (source[offset] == 0xc2 || source[offset] == 0xc3));
            if (!entry) continue;
            const size_t slot = size_t((at - gate_begin) / 8);
            if (slot < far_gate.size() && far_gate[slot] && at + 7 <= end)
            {
                const unsigned target = unsigned(uintptr_t(neo98_nb_gate));
                const unsigned short cs = GSEL(GUCODEBIG_SEL, SEL_UPL);
                out[offset] = 0x9a; memcpy(out + offset + 1, &target, 4); memcpy(out + offset + 5, &cs, 2);
            }
            else out[offset] = 0xcc;
        }
        gate_ready[page] = 1;
        return true;
    }
    void LearnGate(unsigned address)
    {
        if ((address - gate_begin) & 7) return;
        // Callbacks of 32- and of 16-bit code return to the same entry
        // (CallbackReturn of Neo98): the second would read the far call as
        // one with a 16-bit address, and fault.
        if (address == 0x7000fff0) return;
        const size_t slot = (address - gate_begin) / 8;
        if (far_gate.size() <= slot) far_gate.resize(size_t(gate_end - gate_begin) / 8 + 1);
        far_gate[slot] = true; gate_ready[address / Page] = 0;
        PrepareGate(address / Page); // the same file: the guest sees it at once
    }
    void RefreshGates(unsigned address, unsigned size)
    {
        if (!size) return;
        for (unsigned p = address / Page; p <= unsigned((uint64_t(address) + size - 1) / Page); ++p)
            if (GatePage(p) && gate_ready[p])
            {
                gate_ready[p] = 0;
                if (rights[p] & Mapped) PrepareGate(p);
            }
    }
    const std::vector<MapRun> &Layout()
    {
        if (!layout_stale) return layout;
        layout.clear();
        for (const auto &map : mappings)
            for (uint64_t at = map.address, end = uint64_t(map.address) + map.size; at < end;)
            {
                const unsigned p = unsigned(at / Page);
                const bool overlay = GatePage(p);
                const int prot = HostRights(unsigned(at));
                uint64_t stop = at + Page;
                while (stop < end && GatePage(unsigned(stop / Page)) == overlay && HostRights(unsigned(stop)) == prot) stop += Page;
                if (overlay)
                {
                    for (uint64_t a = at; a < stop; a += Page) PrepareGate(unsigned(a / Page));
                    layout.push_back({unsigned(at), unsigned(stop - at), prot, true, gate_backing ? gate_backing->id : 0,
                                      (at / Page - gate_begin / Page) * Page, gate_backing ? gate_backing->fd : -1});
                }
                else layout.push_back({unsigned(at), unsigned(stop - at), prot, false, map.backing->id, map.offset + at - map.address, map.backing->fd});
                auto &last = layout.back();
                if (layout.size() > 1)
                {
                    auto &before = layout[layout.size() - 2];
                    if (before.End() == last.address && before.prot == last.prot && before.overlay == last.overlay && before.id == last.id &&
                        before.offset + before.size == last.offset)
                    { before.size += last.size; layout.pop_back(); }
                }
                at = stop;
            }
        layout_stale = false;
        return layout;
    }
    // This guest at the guest addresses, or its changes there. Runs that
    // both have stay with their page tables.
    unsigned Activate()
    {
        auto &arena = TheArena();
        const bool change = arena.owner != this;
        if (!change && !layout_stale) return CpuError::Ok;
        const auto &after = Layout();
        std::vector<bool> kept(after.size());
        size_t b = 0;
        for (const auto &run : arena.runs)
        {
            while (b < after.size() && after[b].address < run.address) ++b;
            if (b < after.size() && after[b] == run) { kept[b] = true; continue; }
            ++arena.cost.map_calls;
            if (!Arena::Reserve(run.address, run.size)) return CpuError::Map;
        }
        for (size_t i = 0; i < after.size(); ++i)
        {
            if (kept[i]) continue;
            const auto &run = after[i];
            ++arena.cost.map_calls;
            if (mmap(Linear(run.address), run.size, run.prot, MAP_SHARED | MAP_FIXED, run.fd, off_t(run.offset)) == MAP_FAILED)
            { arena.owner = nullptr; arena.runs = after; return CpuError::Map; }
        }
        arena.runs = after;
        if (change) { arena.owner = this; ++arena.cost.switches; SyncGdt(); }
        return CpuError::Ok;
    }
    bool ApplyPage(unsigned) { layout_stale = true; return true; }
    unsigned AddMapping(unsigned address, unsigned size, unsigned prot, std::shared_ptr<Backing> backing, uint64_t offset)
    {
        const unsigned error = Range(address, size, 0);
        if (error || (prot & ~7u)) return error ? error : CpuError::Argument;
        if (!UsableRange(address, size)) return CpuError::Map;
        Mapping map{address, size, offset, std::move(backing)};
        for (const auto &view : views) if (!ShowInView(view, map)) return CpuError::NoMemory;
        mappings.insert(std::upper_bound(mappings.begin(), mappings.end(), address, [](unsigned a, const Mapping &m) { return a < m.address; }), map);
        for (uint64_t at = address; at < uint64_t(address) + size; at += Page) { rights[at / Page] = (unsigned char)(prot | Mapped); gate_ready[at / Page] = 0; }
        layout_stale = true;
        return CpuError::Ok;
    }
    // For NEO98_TRACE_CPU: why a run ended with CpuError::Exception.
    void Refused(const char *what, const Neo98NetbsdFrame &f)
    {
        static const bool trace = getenv("NEO98_TRACE_CPU");
        if (!trace) return;
        fprintf(stderr, "CPU netbsd %s: signal=%u trap=%u error=%x ip=%08x address=%08x step=%x cs=%04x ss=%04x ds=%04x es=%04x fs=%04x gs=%04x\n", what,
                f.signal, f.trap, f.error, f.ip, f.address, f.step, f.segments[1], f.segments[2], f.segments[3], f.segments[0], f.segments[4], f.segments[5]);
        fprintf(stderr, "CPU netbsd state cs=%04x ss=%04x ds=%04x es=%04x fs=%04x gs=%04x eip=%08x esp=%08x flags=%08x gdt=%08x/%x ldt=%08x/%x entries=%llu\n",
                state.regs[Reg::Cs], state.regs[Reg::Ss], state.regs[Reg::Ds], state.regs[Reg::Es], state.regs[Reg::Fs], state.regs[Reg::Gs],
                state.regs[Reg::Eip], state.regs[Reg::Esp], state.regs[Reg::Eflags], state.gdtr.base, state.gdtr.limit, state.ldtr.base, state.ldtr.limit, entries);
    }

  public:
    NetbsdCpu() { std::fill(chunk_view, chunk_view + 4096, -1); std::lock_guard<std::recursive_mutex> lock(TheArena().mutex); processors.push_back(this); }
    // Where the memory of the programs is: for each processor what is mapped, what of it is there, and what is there but zero.
    static void Memory()
    {
        std::lock_guard<std::recursive_mutex> lock(TheArena().mutex);
        std::map<uint64_t, std::pair<std::shared_ptr<Backing>, std::array<size_t, 4>>> files; // size, mapped, there, zero
        for (const auto *cpu : processors)
        {
            size_t mapped = 0;
            for (const auto &m : cpu->mappings)
            {
                mapped += m.size;
                auto &f = files[m.backing->id];
                f.first = m.backing; f.second[1] += m.size; f.second[0] = std::max(f.second[0], size_t(m.offset + m.size));
            }
            fprintf(stderr, "NEO98 MEMORY processor %p mapped=%zuK mappings=%zu\n", static_cast<const void *>(cpu), mapped >> 10, cpu->mappings.size());
        }
        size_t there = 0, zero = 0, unmapped = 0;
        for (auto &[id, f] : files)
        {
            auto *at = static_cast<unsigned char *>(mmap(nullptr, f.second[0], PROT_READ, MAP_SHARED, f.first->fd, 0));
            if (at == MAP_FAILED) continue;
            std::vector<char> in(f.second[0] / Page + 1);
            mincore(at, f.second[0], in.data());
            static const unsigned char nothing[Page] = {};
            for (size_t p = 0; p * Page < f.second[0]; ++p) if (in[p]) { ++f.second[2]; if (!memcmp(at + p * Page, nothing, Page)) ++f.second[3]; }
            munmap(at, f.second[0]);
            there += f.second[2]; zero += f.second[3];
            const size_t m = std::min(f.second[1], f.second[0]) / Page; if (f.second[2] > m) unmapped += f.second[2] - m;
            if (f.second[2] >= 256) fprintf(stderr, "NEO98 MEMORY file size=%zuK mapped=%zuK there=%zuK zero=%zuK\n", f.second[0] >> 10, f.second[1] >> 10, f.second[2] * 4, f.second[3] * 4);
        }
        fprintf(stderr, "NEO98 MEMORY files=%zu there=%zuK zero=%zuK surplus=%zuK\n", files.size(), there * 4, zero * 4, unmapped * 4);
    }
    ~NetbsdCpu() override
    {
        auto &arena = TheArena();
        std::lock_guard<std::recursive_mutex> lock(arena.mutex);
        processors.erase(std::remove(processors.begin(), processors.end(), this), processors.end());
        if (arena.owner == this)
        {
            for (const auto &run : arena.runs) Arena::Reserve(run.address, run.size);
            arena.runs.clear(); arena.owner = nullptr;
        }
        for (const auto &view : views) munmap(view.host, view.size);
        if (gate_bytes) munmap(gate_bytes, gate_pages * size_t(Page));
        if (getenv("NEO98_NATIVE_STATS"))
            fprintf(stderr, "NETBSD STATS entries=%llu gates=%llu signals=%llu steps=%llu switches=%llu maps=%llu ldt=%llu\n", entries, gate_calls,
                    signals, steps, arena.cost.switches, arena.cost.map_calls, arena.cost.descriptor_calls);
    }
    unsigned Open()
    {
        auto &arena = TheArena();
        std::lock_guard<std::recursive_mutex> lock(arena.mutex);
        if (!arena.Initialize()) return CpuError::Arch;
        state.regs[Reg::Cs] = 8;
        state.regs[Reg::Ss] = state.regs[Reg::Ds] = state.regs[Reg::Es] = 16;
        state.regs[Reg::Eflags] = 0x202; state.regs[Reg::Cr0] = 1;
        state.fp.cwd = 0x37f; state.fp.mxcsr = 0x1f80;
        if (getenv("NEO98_TRACE_CPU")) fprintf(stderr, "CPU native mode=netbsd-i386\n");
        return CpuError::Ok;
    }
    unsigned Map(unsigned address, unsigned size, unsigned prot) override
    {
        const unsigned error = Range(address, size, 0);
        if (error) return error;
        auto file = [](uint64_t bytes) -> std::shared_ptr<Backing> {
            const int fd = memfd_create("neo98-guest", MFD_CLOEXEC);
            if (fd < 0) return nullptr;
            auto made = std::make_shared<Backing>(fd);
            return ftruncate(fd, off_t(bytes)) ? nullptr : made;
        };
        if (size >= OwnFile)
        {
            auto own = file(size);
            return own ? AddMapping(address, size, prot, own, 0) : unsigned(CpuError::NoMemory);
        }
        if (!pool || pool_used + size > PoolBytes)
        {
            pool = file(PoolBytes); pool_used = 0;
            if (!pool) return CpuError::NoMemory;
        }
        // Pages of a pool are given out once, so they read as zero.
        const uint64_t offset = pool_used; pool_used += size;
        return AddMapping(address, size, prot, pool, offset);
    }
    unsigned MapHost(unsigned address, unsigned size, unsigned prot, void *host) override
    {
        if (!host) return CpuError::Argument;
        int backing = -1; uint64_t offset = 0;
        if (LinuxSharedMemory::Find(host, size, backing, offset))
        {
            // One descriptor for all mappings of a file.
            static std::map<uint64_t, std::weak_ptr<Backing>> files;
            const uint64_t id = LinuxSharedMemory::Id(host);
            auto file = files[id].lock();
            if (!file)
            {
                for (auto it = files.begin(); it != files.end();) it = it->second.expired() ? files.erase(it) : std::next(it);
                const int copy = fcntl(backing, F_DUPFD_CLOEXEC, 0);
                if (copy < 0) return CpuError::Resource;
                files[id] = file = std::make_shared<Backing>(copy, id);
            }
            const unsigned result = AddMapping(address, size, prot, file, offset);
            if (!result) state_shared.push_back({address, size, static_cast<unsigned char *>(host)});
            return result;
        }
        const unsigned error = Map(address, size, prot);
        if (error) return error;
        state_shared.push_back({address, size, static_cast<unsigned char *>(host)});
        shared.push_back({address, size, static_cast<unsigned char *>(host)});
        return Copy(address, host, size, true) ? CpuError::Ok : CpuError::NoMemory;
    }
    unsigned Unmap(unsigned address, unsigned size) override
    {
        const unsigned error = Range(address, size, 1);
        if (error) return error;
        const uint64_t end = uint64_t(address) + size;
        std::vector<Mapping> kept;
        for (auto &map : mappings)
        {
            const uint64_t stop = uint64_t(map.address) + map.size;
            if (stop <= address || map.address >= end) { kept.push_back(map); continue; }
            if (map.address < address) kept.push_back({map.address, address - map.address, map.offset, map.backing});
            if (stop > end) kept.push_back({unsigned(end), unsigned(stop - end), map.offset + end - map.address, map.backing});
        }
        mappings.swap(kept);
        auto forget = [&](std::vector<Shared> &ranges) {
            std::vector<Shared> left;
            for (auto s : ranges)
            {
                const uint64_t stop = uint64_t(s.address) + s.size;
                if (stop <= address || s.address >= end) { left.push_back(s); continue; }
                if (s.address < address) left.push_back({s.address, address - s.address, s.host});
                if (stop > end) left.push_back({unsigned(end), unsigned(stop - end), s.host + (end - s.address)});
            }
            ranges.swap(left);
        };
        forget(shared); forget(state_shared);
        for (uint64_t at = address; at < end; at += Page) rights[at / Page] = gate_ready[at / Page] = 0;
        HideInViews(address, size);
        layout_stale = true;
        return CpuError::Ok;
    }
    unsigned Protect(unsigned address, unsigned size, unsigned prot) override
    {
        const unsigned error = Range(address, size, 1);
        if (error || (prot & ~7u)) return error ? error : CpuError::Argument;
        for (uint64_t at = address; at < uint64_t(address) + size; at += Page)
            if (rights[at / Page] != (prot | Mapped)) { rights[at / Page] = (unsigned char)(prot | Mapped); layout_stale = true; }
        ++TheArena().cost.protect_calls;
        return CpuError::Ok;
    }
    unsigned Read(unsigned address, void *out, unsigned size) override
    {
        if (out && WithinDevice(address, size))
        { device_access(device_context, address, static_cast<unsigned char *>(out), size, false); return CpuError::Ok; }
        if (!Has(address, size) || (!out && size)) return CpuError::ReadUnmapped;
        if (!Copy(address, out, size, false)) return CpuError::NoMemory;
        for (const auto &s : shared)
        {
            const uint64_t begin = std::max(address, s.address), end = std::min(uint64_t(address) + size, uint64_t(s.address) + s.size);
            if (end > begin) memcpy(static_cast<unsigned char *>(out) + (begin - address), s.host + (begin - s.address), size_t(end - begin));
        }
        return CpuError::Ok;
    }
    unsigned Write(unsigned address, const void *in, unsigned size) override
    {
        if (in && WithinDevice(address, size))
        { device_access(device_context, address, static_cast<unsigned char *>(const_cast<void *>(in)), size, true); return CpuError::Ok; }
        if (!Has(address, size) || (!in && size)) return CpuError::WriteUnmapped;
        if (!Copy(address, const_cast<void *>(in), size, true)) return CpuError::NoMemory;
        for (const auto &s : shared)
        {
            const uint64_t begin = std::max(address, s.address), end = std::min(uint64_t(address) + size, uint64_t(s.address) + s.size);
            if (end > begin) memcpy(s.host + (begin - s.address), static_cast<const unsigned char *>(in) + (begin - address), size_t(end - begin));
        }
        RefreshGates(address, size);
        LdtTouched(address, size);
        return CpuError::Ok;
    }
    void *HostPointer(unsigned address, unsigned size) override
    {
        LdtTouched(address, size);
        if (!Has(address, size)) return nullptr;
        for (const auto &s : shared)
        {
            if (address >= s.address && uint64_t(address) + size <= uint64_t(s.address) + s.size) return s.host + (address - s.address);
            if (uint64_t(address) + size > s.address && address < uint64_t(s.address) + s.size) return nullptr;
        }
        return View(address, size);
    }
    void Sync(bool to_guest)
    { for (const auto &s : shared) Copy(s.address, s.host, s.size, to_guest); }
    unsigned SetGateHook(unsigned begin, unsigned end, GateHook hook, void *context) override
    {
        if (begin > end) return CpuError::Argument;
        if (begin != gate_begin || end != gate_end) far_gate.clear();
        for (unsigned p = gate_begin / Page; gate && p <= gate_end / Page; ++p) gate_ready[p] = 0;
        gate_begin = begin; gate_end = end; gate = hook; gate_context = context;
        for (unsigned p = begin / Page; p <= end / Page; ++p) gate_ready[p] = 0;
        layout_stale = true;
        return CpuError::Ok;
    }
    unsigned SetGateCodeExecution(bool enabled) override
    {
        execute_gate_code = enabled; layout_stale = true;
        for (unsigned p = gate_begin / Page; gate && p <= gate_end / Page; ++p) gate_ready[p] = 0;
        return CpuError::Ok;
    }
    unsigned SetReturnGateExecution(bool enabled) override { return_gates = enabled; return SetGateCodeExecution(enabled); }
    unsigned SetTimeSliceHook(BudgetHook hook, void *context) override { time_slice = hook; time_context = context; return CpuError::Ok; }
    unsigned AddTrace(TraceKind kind, unsigned begin, unsigned end, TraceHook hook, void *context) override
    {
        if (kind != TraceKind::Instruction || begin != end || !hook || instruction_traces.size() == 4) return CpuError::Hook;
        instruction_traces.push_back({begin, hook, context});
        return CpuError::Ok;
    }
    bool LateTick() override { const bool late = neo98_nb_frame.reserved[0]; neo98_nb_frame.reserved[0] = 0; return late; }
    bool SwitchCosts(SwitchCost &out) const override { out = TheArena().cost; return true; }
    void Stop() override { if (frame) frame->stopped = true; }
    void Budget(int) override {}
    void RequestStop() override
    {
        requested = true;
        auto &arena = TheArena();
        if (arena.running) pthread_kill(arena.thread, SIGRTMIN + 6);
    }
    void *DetachFrame() override
    {
        auto &arena = TheArena();
        auto *saved = arena.records;
        if (!saved) { frame = nullptr; return nullptr; }
        arena.records = nullptr;
        for (auto *run = saved; run; run = run->previous)
        { run->saved_frame = run->cpu->frame; run->cpu->frame = nullptr; arena.mutex.unlock(); }
        return saved;
    }
    void AttachFrame(void *opaque) override
    {
        auto *saved = static_cast<RunRecord *>(opaque);
        if (!saved) { frame = nullptr; return; }
        auto &arena = TheArena();
        for (auto *run = saved; run; run = run->previous)
        { arena.mutex.lock(); if (run->saved_frame) run->cpu->frame = run->saved_frame; }
        arena.records = saved;
    }
    unsigned Run(unsigned begin, unsigned until, unsigned instructions) override
    {
        auto &arena = TheArena();
        std::lock_guard<std::recursive_mutex> lock(arena.mutex);
        if (!SignalStack()) return CpuError::Resource;
        if (time_slice && !arena.timer)
        {
            // The clock of the guest's turn counts the time of this process
            // only; NetBSD rounds it to its tick (10 ms).
            itimerval timer = {}; timer.it_value.tv_usec = timer.it_interval.tv_usec = 10000;
            if (setitimer(ITIMER_VIRTUAL, &timer, nullptr)) return CpuError::Resource;
            arena.timer = true;
        }
        RunRecord record{arena.records, this, nullptr};
        arena.records = &record;
        Frame local{frame};
        frame = &local;
        struct Scope
        {
            NetbsdCpu &cpu; Arena &arena; RunRecord &record; Frame *previous;
            ~Scope() { cpu.frame = previous; arena.records = record.previous; }
        } scope{*this, arena, record, local.previous};
        requested = false;
        state.regs[Reg::Eip] = begin;
        unsigned count = 0;
        // Without NX the processor would run any readable page; the first
        // instruction at least is looked at.
        if (const unsigned p = InstructionAddress() / Page; (rights[p] & Mapped) && !(rights[p] & Prot::Exec))
        {
            if (!fault || !fault(*this, CpuFault::FetchProtected, InstructionAddress(), 1, fault_context)) return CpuError::FetchProtected;
        }
        bool service_gate = InGate(InstructionAddress()), show_next = false;
        unsigned char until_opcode = 0;
        const bool checked_until = until && Has(until, 1) &&
            (!InGate(until) || (execute_gate_code && (Read(until, &until_opcode, 1) || until_opcode != 0xf4)));
        const bool step = instructions || budget || checked_until || !instruction_traces.empty();
        while (!local.stopped && !requested)
        {
            const unsigned ip = InstructionAddress();
            if ((until && ip == until) || (instructions && count >= instructions)) return CpuError::Ok;
            if (InGate(ip) && (!execute_gate_code || service_gate))
            {
                service_gate = false;
                if (time_slice) { time_slice(*this, ip, time_context); if (local.stopped || requested) break; }
                gate(*this, ip, gate_context);
                if (local.stopped || requested) break;
                if (InstructionAddress() != ip) continue;
                if (return_gates)
                {
                    unsigned char code[3];
                    if (!Read(ip, code, sizeof code) && (code[0] == 0xc2 || code[0] == 0xc3))
                    {
                        unsigned ret; const unsigned sp = state.regs[Reg::Esp];
                        if (Read(Base(state.regs[Reg::Ss]) + sp, &ret, 4)) return CpuError::ReadUnmapped;
                        state.regs[Reg::Esp] = sp + 4 + (code[0] == 0xc2 ? code[1] | (unsigned(code[2]) << 8) : 0);
                        state.regs[Reg::Eip] = ret; ++count;
                        continue;
                    }
                }
                if (!(state.regs[Reg::Cs] & 4) && Bits32(state.regs[Reg::Cs]))
                {
                    unsigned char jump[5];
                    if (!Read(ip, jump, sizeof jump) && jump[0] == 0xe9)
                    {
                        unsigned displacement = 0; memcpy(&displacement, jump + 1, 4);
                        state.regs[Reg::Eip] += 5 + displacement; ++count;
                        continue;
                    }
                }
            }
            if (budget) { budget(*this, ip, budget_context); if (local.stopped || requested) break; }
            for (const auto &trace : instruction_traces) if (trace.address == ip) trace.hook(*this, ip, 0, trace.context);
            if (local.stopped || requested) break;
            if (EnterWin16() || SegmentInstruction() || PortInstruction() || ClockInstruction() || CpuidInstruction() || SystemStatusInstruction())
            { ++count; continue; }
            Show(show_next || HiddenPage(ip / Page) || HiddenPage((ip + 14) / Page));
            show_next = false;
            const bool stepping = step || shown;
            auto &f = neo98_nb_frame;
            const bool changed = arena.owner != this;
            if (unsigned error = Activate()) return error;
            SyncLdt(changed);
            f.stop = 0;
            if (requested) break;
            if (unsigned error = Push(f)) { Refused("state refused", f); return error; }
            if (!arena.Flush()) return CpuError::Mode;
            Sync(true);
            arena.thread = pthread_self(); arena.running = true;
            ++entries;
            f.step = 0;
            if (stepping) { ++steps; Step(f); }
            else neo98_nb_enter();
            arena.running = false;
            if (f.event == 5) { Sync(false); continue; }
            if (f.event == 3)
            {
                Refused("entry refused", f);
                return CpuError::Exception;
            }
            const unsigned event = f.event, signal = f.signal, code = f.code, error_code = f.error, where = f.address;
            unsigned trap = f.trap;
            if (!(state.regs[Reg::Eflags] & 0x100)) f.flags &= ~0x100u;
            Sync(false);
            if (unsigned error = Pull(f)) { Refused("no return address", f); return error; }
            if (getenv("NEO98_TRACE_DIRECT") && entries < 4000)
                fprintf(stderr, "NETBSD enter=%08x next=%08x event=%u signal=%u trap=%u err=%x addr=%08x esp=%08x cs=%04x ss=%04x fs=%04x\n", ip,
                        InstructionAddress(), event, signal, trap, error_code, where - Bias, state.regs[Reg::Esp], state.regs[Reg::Cs],
                        state.regs[Reg::Ss], state.regs[Reg::Fs]);
            if (until && InstructionAddress() == until) return CpuError::Ok;
            if (event == 1) { ++gate_calls; service_gate = true; continue; }
            ++signals;
            if (requested) break;
            if (signal == SIGVTALRM || signal == unsigned(SIGRTMIN + 6))
            {
                if (signal == SIGVTALRM && time_slice) time_slice(*this, InstructionAddress(), time_context);
                continue;
            }
            if (signal == SIGTRAP && trap == T_TRCTRAP)
            {
                ++count;
                service_gate = InGate(InstructionAddress()) && (!execute_gate_code || GateEntry(InstructionAddress()));
                continue;
            }
            if (signal == SIGTRAP)
            {
                // INT3 stands behind itself.
                const unsigned at = InstructionAddress() - 1;
                if (execute_gate_code && GateEntry(at))
                {
                    state.regs[Reg::Eip] -= 1;
                    if (Bits32(state.regs[Reg::Cs])) LearnGate(at);
                    service_gate = true;
                    continue;
                }
                if (!interrupt) { Refused("breakpoint", f); return CpuError::Exception; }
                interrupt(*this, 3, interrupt_context);
                continue;
            }
            if (signal == SIGILL)
            {
                if (ThreeDNowInstruction(until, step)) continue;
                return CpuError::InvalidInstruction;
            }
            if (signal == SIGFPE)
            {
                if (!interrupt) { Refused("arithmetic", f); return CpuError::Exception; }
                interrupt(*this, 0, interrupt_context);
                continue;
            }
            if (signal != SIGSEGV && signal != SIGBUS) { Refused("unknown signal", f); return CpuError::Exception; }
            const unsigned next = InstructionAddress();
            if (InGate(next) && (!execute_gate_code || GateEntry(next))) { service_gate = true; continue; }
            // The processor's numbers for NetBSD's.
            switch (trap & ~unsigned(T_USER))
            {
            case T_PAGEFLT: trap = 14; break;
            case T_ALIGNFLT: trap = 17; break;
            case T_OFLOW: trap = 4; break;
            case T_BOUND: trap = 5; break;
            case T_SEGNPFLT: trap = 11; break;
            case T_STKFLT: trap = 12; break;
            default: trap = 13;
            }
            if (trap == 17 && AlignmentCheck()) continue;
            if (trap != 14)
            {
                if (SyncLdt(false, true)) continue; // a selector the program has just made itself
                if (SegmentInstruction() || PortInstruction() || ClockInstruction() || CpuidInstruction() || SystemStatusInstruction()) continue;
                unsigned char op[2] = {};
                const bool fetched = !Read(next, op, 2);
                if (fetched && trap == 13 && (op[0] == 0xfa || op[0] == 0xfb)) { state.regs[Reg::Eip] += 1; continue; }
                if (interrupt && fetched && op[0] == 0xcd)
                { state.regs[Reg::Eip] += 2; interrupt(*this, op[1], interrupt_context); continue; }
                if (interrupt) { interrupt(*this, trap, interrupt_context); continue; }
                (void)code;
                Refused("unhandled exception", f);
                return CpuError::Exception;
            }
            const unsigned address = where - Bias;
            if (!shown && HiddenPage(address / Page) && (rights[address / Page] & Mapped))
            {
                if (address != next || !InGate(next)) { show_next = true; continue; }
                service_gate = true;
                continue;
            }
            if (InDevice(address)) { if (DeviceInstruction()) continue; return CpuError::Device; }
            // Without NX the error of a fetch is that of a read.
            const bool write = error_code & 2, fetch = !write && ((error_code & 16) || address == next), mapped = rights[address / Page] & Mapped;
            if (write && mapped && WatchedWrite(address)) continue;
            const unsigned kind = fetch   ? (mapped ? CpuFault::FetchProtected : CpuFault::FetchUnmapped)
                                  : write ? (mapped ? CpuFault::WriteProtected : CpuFault::WriteUnmapped)
                                          : (mapped ? CpuFault::ReadProtected : CpuFault::ReadUnmapped);
            if (fault && fault(*this, kind, address, 1, fault_context)) continue;
            return fetch   ? (mapped ? CpuError::FetchProtected : CpuError::FetchUnmapped)
                   : write ? (mapped ? CpuError::WriteProtected : CpuError::WriteUnmapped)
                           : (mapped ? CpuError::ReadProtected : CpuError::ReadUnmapped);
        }
        return CpuError::Ok;
    }
    // One instruction. The trap flag cannot be set by the bridge itself, whose
    // own next instruction would trap; setcontext loads it with the rest.
    void Step(Neo98NetbsdFrame &f)
    {
        static ucontext_t context;
        getcontext(&context);
        context.uc_flags = (context.uc_flags & ~unsigned(_UC_XSAVE | _UC_TLSBASE | _UC_STACK | _UC_SIGMASK)) | _UC_CPU | _UC_FPU | _UC_FXSAVE;
        auto *r = context.uc_mcontext.__gregs;
        const int to[] = {_REG_EAX, _REG_ECX, _REG_EDX, _REG_EBX, _REG_UESP, _REG_EBP, _REG_ESI, _REG_EDI};
        for (unsigned i = 0; i < 8; ++i) r[to[i]] = int(f.gpr[i]);
        const int segments[] = {_REG_ES, _REG_CS, _REG_SS, _REG_DS, _REG_FS, _REG_GS};
        for (unsigned i = 0; i < 6; ++i) r[segments[i]] = int(f.segments[i]);
        r[_REG_EIP] = int(f.ip);
        r[_REG_EFL] = int((unsigned(r[_REG_EFL]) & ~unsigned(PSL_USER)) | (f.flags & PSL_USER) | PSL_T);
        memcpy(&context.uc_mcontext.__fpregs, f.guest_fp, 512);
        f.step = unsigned(uintptr_t(&context));
        neo98_nb_enter();
    }
};
unsigned MakeNetbsd(Cpu *&out)
{
    auto *cpu = new (std::nothrow) NetbsdCpu;
    if (!cpu) return CpuError::NoMemory;
    const unsigned error = cpu->Open();
    if (error) { delete cpu; return error; }
    out = cpu;
    return CpuError::Ok;
}
struct Register { Register() { RegisterCpuBackend(CpuBackend::Native, MakeNetbsd); } } registration;
} // namespace
} // namespace X86
extern "C" void neo98_nb_memory() { X86::NetbsdCpu::Memory(); }
