#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "zlog.h"
#include "ver.h"
#include "zpath.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#ifdef __WIN32__
#include <direct.h>
#include <io.h>
#include <windows.h>
#else
#include <sys/utsname.h>
#include <unistd.h>
#endif
#ifdef __GLIBC__
#include <execinfo.h>
#endif

#ifdef __has_feature
#if __has_feature(address_sanitizer)
#define ZLOG_NO_CRASH_HANDLER
#endif
#endif
#ifdef __SANITIZE_ADDRESS__
#define ZLOG_NO_CRASH_HANDLER
#endif

#define ZLOG_MARK " ZSNES "
#define ZLOG_STAMP_SIZE 8

static FILE* log_file = NULL;
static char log_path[PATH_SIZE + 32];
static char recent[65536];
static size_t recent_len = 0;
static atomic_flag log_lock = ATOMIC_FLAG_INIT;

static void remember(char const* const line, size_t const len)
{
    if (recent_len + len > sizeof(recent)) {
        char const* const middle = recent + recent_len / 2;
        char const* const end = memchr(middle, '\n', recent_len - recent_len / 2);
        size_t const dropped = end ? (size_t)(end + 1 - recent) : recent_len;

        recent_len -= dropped;
        memmove(recent, recent + dropped, recent_len);
    }
    memcpy(recent + recent_len, line, len);
    recent_len += len;
}

static void write_line(char const* const text)
{
    time_t const now = time(NULL);
    char stamp[ZLOG_STAMP_SIZE + 1] = "--:--:--";
    char line[1100];
    struct tm const* t;
    size_t len = strlen(text);

    while (atomic_flag_test_and_set_explicit(&log_lock, memory_order_acquire)) {
    }
    t = localtime(&now);
    if (t) {
        strftime(stamp, sizeof(stamp), "%H:%M:%S", t);
    }
    if (len && text[len - 1] == '\n') {
        len--;
    }
    len = (size_t)snprintf(line, sizeof(line), "%s %.*s\n", stamp, (int)len, text);
    if (log_file) {
        fwrite(line, 1, len, log_file);
        fflush(log_file);
    } else {
        remember(line, len);
    }
    atomic_flag_clear_explicit(&log_lock, memory_order_release);
}

void zlog(char const* const format, ...)
{
    char text[1024];
    va_list ap;

    va_start(ap, format);
    vsnprintf(text, sizeof(text), format, ap);
    va_end(ap);
    write_line(text);
}

void zlog_error(char const* const format, ...)
{
    char text[1024];
    va_list ap;

    va_start(ap, format);
    vsnprintf(text, sizeof(text), format, ap);
    va_end(ap);
    fputs(text, stderr);
    write_line(text);
}

static void log_exit(void)
{
    write_line("Exited");
}

#ifndef ZLOG_NO_CRASH_HANDLER
static char crash_parent[PATH_SIZE];
static char crash_dir[PATH_SIZE + 8];
static int crash_fd = -1;

static void put_bytes(int const fd, char const* const text, size_t const len)
{
    if (fd >= 0) {
        long const written = (long)write(fd, text, len);

        (void)written;
    }
}

static void put(int const fd, char const* const text)
{
    put_bytes(fd, text, strlen(text));
}

static void set_crash_path(void)
{
#ifdef __WIN32__
    char const* const local = getenv("LOCALAPPDATA");

    snprintf(crash_parent, sizeof(crash_parent), "%s", local ? local : "");
    snprintf(crash_dir, sizeof(crash_dir), "%s\\ZSNES", crash_parent);
    snprintf(log_path, sizeof(log_path), "%s\\zsnes-crash.log", crash_dir);
#else
    char const* const cache = getenv("XDG_CACHE_HOME");
    char const* const home = getenv("HOME");

    if (cache && *cache == '/') {
        snprintf(crash_parent, sizeof(crash_parent), "%s", cache);
    } else if (home && *home) {
        snprintf(crash_parent, sizeof(crash_parent), "%s/.cache", home);
    }
    snprintf(crash_dir, sizeof(crash_dir), "%s/zsnes", crash_parent);
    snprintf(log_path, sizeof(log_path), "%s/zsnes-crash.log", crash_dir);
#endif
}

static void open_crash_log(void)
{
    if (log_file) {
        crash_fd = fileno(log_file);
        return;
    }
    if (!*crash_parent) {
        return;
    }
#ifdef __WIN32__
    mkdir(crash_dir);
#else
    mkdir(crash_parent, 0700);
    mkdir(crash_dir, 0700);
#endif
    crash_fd = open(log_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    put_bytes(crash_fd, recent, recent_len);
}
#endif

#ifdef __WIN32__
static void log_system(void)
{
    typedef LONG(WINAPI * GetVersionFunction)(OSVERSIONINFOW*);
    typedef char const*(CDECL * GetWineVersionFunction)(void);
    HMODULE const ntdll = GetModuleHandleA("ntdll.dll");
    GetVersionFunction const get_version
        = ntdll ? (GetVersionFunction)(void (*)(void))GetProcAddress(ntdll, "RtlGetVersion") : NULL;
    GetWineVersionFunction const get_wine_version
        = ntdll ? (GetWineVersionFunction)(void (*)(void))GetProcAddress(ntdll, "wine_get_version") : NULL;
    OSVERSIONINFOW version;
    DISPLAY_DEVICEA device;
    DWORD i;

    memset(&version, 0, sizeof(version));
    version.dwOSVersionInfoSize = sizeof(version);
    if (get_version && get_version(&version) == 0) {
        zlog("Windows %lu.%lu.%lu", version.dwMajorVersion, version.dwMinorVersion, version.dwBuildNumber);
    }
    if (get_wine_version) {
        zlog("Wine %s", get_wine_version());
    }
    memset(&device, 0, sizeof(device));
    device.cb = sizeof(device);
    for (i = 0; EnumDisplayDevicesA(NULL, i, &device, 0); i++) {
        if (device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) {
            zlog("Display: %s", device.DeviceString);
        }
    }
    zlog("Screen: %dx%d", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
}

#ifndef ZLOG_NO_CRASH_HANDLER
static void crash_line(char const* const format, ...)
{
    char text[512];
    va_list ap;

    va_start(ap, format);
    vsnprintf(text, sizeof(text), format, ap);
    va_end(ap);
    put(crash_fd, text);
}

static void log_address(char const* const what, void const* const address)
{
    HMODULE module = NULL;
    char path[MAX_PATH] = "";
    char const* name = path;
    char const* p;

    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (LPCSTR)address, &module)) {
        GetModuleFileNameA(module, path, sizeof(path) - 1);
        for (p = path; *p; p++) {
            if (*p == '\\' || *p == '/') {
                name = p + 1;
            }
        }
        crash_line("%s %s+0x%lx\n", what, name, (unsigned long)((char const*)address - (char const*)module));
    } else {
        crash_line("%s %p\n", what, address);
    }
}

static LONG WINAPI on_crash(EXCEPTION_POINTERS* const info)
{
    static LONG crashed = 0;
    static char message[sizeof(log_path) + 128];
    void* frames[32];
    USHORT count, i;

    if (InterlockedExchange(&crashed, 1)) {
        return EXCEPTION_EXECUTE_HANDLER;
    }
    open_crash_log();
    crash_line("Crashed with exception 0x%08lx\n", info->ExceptionRecord->ExceptionCode);
    log_address("  at", info->ExceptionRecord->ExceptionAddress);
    if (info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION
        && info->ExceptionRecord->NumberParameters >= 2) {
        ULONG_PTR const kind = info->ExceptionRecord->ExceptionInformation[0];

        crash_line("  %s address %p\n", kind == 8 ? "running code at" : kind == 1 ? "writing to"
                                                                                  : "reading from",
            (void*)info->ExceptionRecord->ExceptionInformation[1]);
    }
    count = CaptureStackBackTrace(0, 32, frames, NULL);
    for (i = 0; i < count; i++) {
        log_address("  from", frames[i]);
    }
    if (crash_fd >= 0) {
        snprintf(message, sizeof(message), "ZSNES stopped unexpectedly. Details are in this file:\n\n%s", log_path);
        MessageBoxA(NULL, message, "ZSNES", MB_ICONERROR | MB_SETFOREGROUND);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

static void catch_crashes(void)
{
    SetUnhandledExceptionFilter(on_crash);
}
#endif
#else
static void log_system(void)
{
    struct utsname u;
    char const* const desktop = getenv("XDG_CURRENT_DESKTOP");
    char const* const session = getenv("XDG_SESSION_TYPE");

    if (uname(&u) == 0) {
        zlog("%s %s %s", u.sysname, u.release, u.machine);
    }
    if (desktop || session) {
        zlog("Desktop: %s, session: %s", desktop ? desktop : "unknown", session ? session : "unknown");
    }
}

#ifndef ZLOG_NO_CRASH_HANDLER
static void on_crash(int const sig)
{
    char number[4] = { (char)('0' + sig / 10 % 10), (char)('0' + sig % 10), '\n', 0 };
    int fds[2] = { -1, STDERR_FILENO };
    int i;
#ifdef __GLIBC__
    void* frames[48];
    int const count = backtrace(frames, 48);
#endif

    open_crash_log();
    fds[0] = crash_fd;
    for (i = 0; i < 2; i++) {
        put(fds[i], "Crashed with signal ");
        put(fds[i], number);
#ifdef __GLIBC__
        if (fds[i] >= 0) {
            backtrace_symbols_fd(frames, count, fds[i]);
        }
#endif
    }
    if (crash_fd >= 0) {
        put(STDERR_FILENO, "Details are in ");
        put(STDERR_FILENO, log_path);
        put(STDERR_FILENO, "\n");
    }
    raise(sig);
}

static void catch_crashes(void)
{
    static int const signals[] = { SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL };
    static char stack[65536];
    stack_t alternate;
    struct sigaction action;
    size_t i;
#ifdef __GLIBC__
    void* frame;

    backtrace(&frame, 1);
#endif

    memset(&alternate, 0, sizeof(alternate));
    alternate.ss_sp = stack;
    alternate.ss_size = sizeof(stack);
    sigaltstack(&alternate, NULL);
    memset(&action, 0, sizeof(action));
    action.sa_handler = on_crash;
    action.sa_flags = SA_ONSTACK | (int)SA_RESETHAND;
    sigemptyset(&action.sa_mask);
    for (i = 0; i < sizeof(signals) / sizeof(*signals); i++) {
        sigaction(signals[i], &action, NULL);
    }
}
#endif
#endif

void zlog_start(void)
{
    char date[32] = "";
    time_t const now = time(NULL);
    struct tm const* const t = localtime(&now);

    if (t) {
        strftime(date, sizeof(date), "%Y-%m-%d", t);
    }
    zlog("ZSNES %s, %s %s, %s", ZVER, VERSION_PLATFORM, VERSION_ARCH, date);
    log_system();
#ifndef ZLOG_NO_CRASH_HANDLER
    set_crash_path();
    catch_crashes();
#endif
    atexit(log_exit);
}

static bool is_other_file(char const* const path)
{
    char head[ZLOG_STAMP_SIZE + sizeof(ZLOG_MARK) - 1];
    struct stat info;
    size_t got;
    FILE* f;

    if (stat(path, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size == 0) {
        return false;
    }
    f = fopen(path, "rb");
    if (!f) {
        return true;
    }
    got = fread(head, 1, sizeof(head), f);
    fclose(f);
    return got != sizeof(head) || memcmp(head + ZLOG_STAMP_SIZE, ZLOG_MARK, sizeof(ZLOG_MARK) - 1) != 0;
}

bool zlog_to_file(char const* const path)
{
    FILE* f;

    if (is_other_file(path)) {
        fprintf(stderr, "%s exists and is not a ZSNES log, so it is left alone\n", path);
        return false;
    }
    f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "Could not open the log file %s: %s\n", path, strerror(errno));
        return false;
    }
#ifndef __WIN32__
    fcntl(fileno(f), F_SETFD, FD_CLOEXEC);
#endif
    if (log_file) {
        fclose(log_file);
    } else {
        fwrite(recent, 1, recent_len, f);
        fflush(f);
    }
    snprintf(log_path, sizeof(log_path), "%s", path);
    log_file = f;
    return true;
}
