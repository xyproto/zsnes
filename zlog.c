#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "zlog.h"
#include "ver.h"
#include "zpath.h"

#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef __WIN32__
#include <windows.h>
#else
#include <fcntl.h>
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

#define ZLOG_NAME "zsnes.log"
#define ZLOG_OLD_NAME "zsnes-previous.log"
#define ZLOG_MAX_LINES 2000

static FILE* log_file = NULL;
static char log_path[PATH_SIZE + sizeof(ZLOG_NAME)];
static int log_lines = 0;

static void write_line(char const* const text)
{
    time_t const now = time(NULL);
    struct tm const* const t = localtime(&now);
    char stamp[16] = "";
    size_t const len = strlen(text);

    if (!log_file || log_lines > ZLOG_MAX_LINES) {
        return;
    }
    if (t) {
        strftime(stamp, sizeof(stamp), "%H:%M:%S", t);
    }
    if (log_lines++ == ZLOG_MAX_LINES) {
        fprintf(log_file, "%s The log is full\n", stamp);
    } else {
        fprintf(log_file, "%s %s%s", stamp, text, len && text[len - 1] == '\n' ? "" : "\n");
    }
    fflush(log_file);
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
        zlog("%s %s+0x%lx", what, name, (unsigned long)((char const*)address - (char const*)module));
    } else {
        zlog("%s %p", what, address);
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
    log_lines = 0;
    zlog("Crashed with exception 0x%08lx", info->ExceptionRecord->ExceptionCode);
    log_address("  at", info->ExceptionRecord->ExceptionAddress);
    if (info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION
        && info->ExceptionRecord->NumberParameters >= 2) {
        ULONG_PTR const kind = info->ExceptionRecord->ExceptionInformation[0];

        zlog("  %s address %p", kind == 8 ? "running code at" : kind == 1 ? "writing to"
                                                                          : "reading from",
            (void*)info->ExceptionRecord->ExceptionInformation[1]);
    }
    count = CaptureStackBackTrace(0, 32, frames, NULL);
    for (i = 0; i < count; i++) {
        log_address("  from", frames[i]);
    }
    if (log_file) {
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
static int crash_fd = -1;

static void put(int const fd, char const* const text)
{
    ssize_t const written = write(fd, text, strlen(text));

    (void)written;
}

static void on_crash(int const sig)
{
    char number[4] = { (char)('0' + sig / 10 % 10), (char)('0' + sig % 10), '\n', 0 };
    int const fds[2] = { crash_fd, STDERR_FILENO };
    int i;
#ifdef __GLIBC__
    void* frames[48];
    int const count = backtrace(frames, 48);
#endif

    for (i = 0; i < 2; i++) {
        put(fds[i], "Crashed with signal ");
        put(fds[i], number);
#ifdef __GLIBC__
        backtrace_symbols_fd(frames, count, fds[i]);
#endif
    }
    put(STDERR_FILENO, "Details are in ");
    put(STDERR_FILENO, log_path);
    put(STDERR_FILENO, "\n");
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

    crash_fd = fileno(log_file);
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

void zlog_open(void)
{
    static char old_path[PATH_SIZE + sizeof(ZLOG_OLD_NAME)];
    char date[32] = "";
    time_t const now = time(NULL);
    struct tm const* const t = localtime(&now);

    snprintf(log_path, sizeof(log_path), "%s%s", ZCfgPath, ZLOG_NAME);
    snprintf(old_path, sizeof(old_path), "%s%s", ZCfgPath, ZLOG_OLD_NAME);
    remove(old_path);
    rename(log_path, old_path);
    log_file = fopen(log_path, "w");
    if (!log_file) {
        return;
    }
#ifndef __WIN32__
    fcntl(fileno(log_file), F_SETFD, FD_CLOEXEC);
#endif
    if (t) {
        strftime(date, sizeof(date), "%Y-%m-%d", t);
    }
    zlog("ZSNES %s, %s %s, %s", ZVER, VERSION_PLATFORM, VERSION_ARCH, date);
    log_system();
#ifndef ZLOG_NO_CRASH_HANDLER
    catch_crashes();
#endif
    atexit(log_exit);
}
