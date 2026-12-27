#ifdef __SWITCH__
#include "platform.h"
#ifndef APP_VERSION_STR
#define APP_VERSION_STR "dev"
#endif

#include <switch.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cxxabi.h>
#include <exception>
#include <sys/stat.h>
#include <unistd.h>

// "nag crash po" is not a bug report, so the app snitches on itself. no malloc n no std::string in here ha, when we get here the heap is prolly the thing thats broken
#define NOTE "/switch/activity-log/crash-new.txt"

struct Crumb { const char* what; int n; u64 at; u32 who; };
static Crumb g_crumb[64];
static std::atomic<u32> g_crumbs{0}, g_dying{0};
static u32 g_main = 0;
static u64 g_base = 0, g_size = 0;

void platMark(const char* what, int n) { g_crumb[g_crumbs.fetch_add(1) % 64] = Crumb{what, n, armGetSystemTick(), threadGetCurHandle()}; }

static char g_txt[0x3000];
static int g_len = 0;
static void say(const char* f, ...) {
    va_list a;
    va_start(a, f);
    const int n = vsnprintf(g_txt + g_len, sizeof(g_txt) - g_len, f, a);
    va_end(a);
    if (n > 0) g_len = std::min(g_len + n, (int)sizeof(g_txt) - 1);
}
static void save() {
    FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc");
    FsFile f;
    if (!sd) return;
    fsFsCreateFile(sd, NOTE, 0, 0);
    if (R_FAILED(fsFsOpenFile(sd, NOTE, FsOpenMode_Write | FsOpenMode_Append, &f))) return;
    fsFileSetSize(&f, g_len);
    fsFileWrite(&f, 0, g_txt, g_len, FsWriteOption_Flush);
    fsFileClose(&f);
}

static MemoryInfo area(u64 a) {
    MemoryInfo m = {};
    u32 page;
    if (R_FAILED(svcQueryMemory(&m, &page, a))) m = MemoryInfo{};
    return m;
}
static void spot(const char* name, u64 a) {
    if (a - g_base < g_size) say("%s app+%llx\n", name, (unsigned long long)(a - g_base));
    else say("%s %llx\n", name, (unsigned long long)a);
}

extern char *fake_heap_start, *fake_heap_end;
static bool begin(const char* why) {
    const u32 me = threadGetCurHandle();
    u32 nobody = 0;
    if (!g_dying.compare_exchange_strong(nobody, me)) {
        if (nobody != me) svcSleepThread(3000000000ULL);   // somebody else is already dying. pila tayo, let em finish writing
        return false;
    }
    const time_t t = time(nullptr);
    struct tm d = {};
    gmtime_r(&t, &d);
    const u32 v = hosversionGet();
    say("Activity Log %s crashed. Please attach this file when you report it.\n\n", APP_VERSION_STR " (" __DATE__ " " __TIME__ ")");
    say("%s\n%d-%02d-%02d %02d:%02d UTC, firmware %u.%u.%u%s, %s mode\n", why, d.tm_year + 1900, d.tm_mon + 1, d.tm_mday, d.tm_hour, d.tm_min,
        HOSVER_MAJOR(v), HOSVER_MINOR(v), HOSVER_MICRO(v), hosversionIsAtmosphere() ? " with Atmosphere" : "", appletGetAppletType() == AppletType_Application ? "game" : "applet");
    say("memory %d of %d MB\nthread %x, main is %x\n", (int)(((char*)sbrk(0) - fake_heap_start) >> 20), (int)((fake_heap_end - fake_heap_start) >> 20), me, g_main);
    return true;
}
static void crumbs() {
    const u32 end = g_crumbs;
    const u64 now = armGetSystemTick();
    say("\nlast steps, seconds before the crash\n");
    for (u32 i = end > 64 ? end - 64 : 0; i < end; i++) {
        const Crumb c = g_crumb[i % 64];
        const u32 ms = (u32)(armTicksToNs(now - c.at) / 1000000);
        if (c.what) say("%4u.%02u %6x %s %d\n", ms / 1000, ms % 1000 / 10, c.who, c.what, c.n);
    }
}
static void calls(u64 fp) {
    say("\ncame from\n");
    for (int i = 0; i < 40; i++) {
        const MemoryInfo m = area(fp);
        if (!fp || fp & 7 || !(m.perm & Perm_R) || fp + 16 > m.addr + m.size) break;
        const u64 up = ((u64*)fp)[0];
        spot("", ((u64*)fp)[1]);
        if (up <= fp) break;
        fp = up;
    }
}

extern "C" {
alignas(16) u8 __nx_exception_stack[0x8000];
u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);

void __libnx_exception_handler(ThreadExceptionDump* d) {
    if (!begin(d->error_desc == ThreadExceptionDesc_InstructionAbort ? "Jumped to a bad address" : d->error_desc == ThreadExceptionDesc_Other ? "Touched a bad address" : "Bad instruction")) return;
    const MemoryInfo m = area(d->sp.x);
    say("type %x, esr %x, address %llx\n", d->error_desc, d->esr, (unsigned long long)d->far.x);
    say("stack %lld of %lld bytes left\n\n", m.perm & Perm_R ? (long long)(d->sp.x - m.addr) : 0LL, (long long)m.size);
    spot("pc", d->pc.x);
    spot("lr", d->lr.x);
    crumbs();
    save();
    calls(d->fp.x);
    say("\n");
    for (int i = 0; i < 29; i++) say("x%d %llx%s", i, (unsigned long long)d->cpu_gprs[i].x, i % 4 == 3 ? "\n" : "  ");
    say("sp %llx\n", (unsigned long long)d->sp.x);
    save();
}

// the libnx one just drops u back in the homebrew menu like nothing happened. nah, crash with ur whole chest
void abort() {
    if (begin("Gave up (abort)")) { crumbs(); save(); calls((u64)__builtin_frame_address(0)); save(); }
    diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_ShouldNotHappen));
}
}

static void uncaught() {
    static char why[200] = "Gave up (terminate)";
    if (std::type_info* t = abi::__cxa_current_exception_type()) {
        snprintf(why, sizeof(why), "Nobody caught %s", t->name());
        try { throw; }
        catch (const std::exception& e) { snprintf(why, sizeof(why), "Nobody caught %s: %s", t->name(), e.what()); }
        catch (...) {}
    }
    if (begin(why)) { crumbs(); save(); calls((u64)__builtin_frame_address(0)); save(); }
    diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_ShouldNotHappen));
}

// frozen = no crash, no report, nothing. so this one naps n looks if the frames still count up. 10 secs w/o one = write down where main is stuck
extern std::atomic<u32> gBeat;
static Thread g_dog;
static std::atomic<bool> g_watching{false};
static void frozen() {
    if (!begin("The picture froze")) return;
    say("\n");
    ThreadContext c;
    if (envIsSyscallHinted(0x32) && envIsSyscallHinted(0x33) && R_SUCCEEDED(svcSetThreadActivity(g_main, ThreadActivity_Paused))) {
        if (R_SUCCEEDED(svcGetThreadContext3(&c, g_main))) { spot("pc", c.pc.x); spot("lr", c.lr); calls(c.fp); }
        svcSetThreadActivity(g_main, ThreadActivity_Runnable);
    }
    crumbs();
    save();
}
static void falseAlarm() {
    if (g_dying != threadGetCurHandle()) return;
    if (FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc")) fsFsDeleteFile(sd, NOTE);
    g_len = 0;
    g_dying = 0;
}
static void watch(void*) {
    for (u32 was = 0, stuck = 0; g_watching;) {
        svcSleepThread(100000000ULL);
        const u32 now = gBeat;
        stuck = now == was ? stuck + 1 : 0;
        was = now;
        if (stuck == 100) frozen();
        if (!stuck) falseAlarm();
    }
    falseAlarm();
}
void watchStop() {
    if (!g_watching.exchange(false)) return;
    threadWaitForExit(&g_dog);
    threadClose(&g_dog);
}

bool platCrashed() {
    const MemoryInfo us = area((u64)&platMark);
    g_base = us.addr;
    g_size = us.size;
    g_main = threadGetCurHandle();
    std::set_terminate(uncaught);
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/activity-log", 0777);
    bool died = !access("sdmc:" NOTE, F_OK);
    if (died) { remove("sdmc:/switch/activity-log/crash.txt"); died = !rename("sdmc:" NOTE, "sdmc:/switch/activity-log/crash.txt"); }
    if (R_SUCCEEDED(threadCreate(&g_dog, watch, nullptr, nullptr, 0x8000, 0x2B, -2))) {
        g_watching = true;
        if (R_FAILED(threadStart(&g_dog))) { g_watching = false; threadClose(&g_dog); }
    }
    return died;
}
#endif
