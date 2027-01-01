// Gives the mod access to the PC's local time. Built as realtime_native.dll (Windows) and realtime_native.so (Linux).
#include <stdint.h>

// Leading part of the recompiler's register context: r0 to r31 as 64-bit values. Results are returned in r2 ($v0).
typedef struct {
    uint64_t r[32];
} recomp_context;

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define EXPORT __declspec(dllexport)
#else
#include <time.h>
#define EXPORT __attribute__((visibility("default")))
#endif

EXPORT uint32_t recomp_api_version = 1;

static uint32_t to_seconds(int year, int month, int day, int hour, int minute, int second) {
    static const int days_before_month[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    int is_leap = ((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0);
    int y = year - 1;
    // 737424 is the same sum for the end of 2019.
    int days = (y * 365) + (y / 4) - (y / 100) + (y / 400) - 737424;

    days += days_before_month[month - 1] + ((month > 2) && is_leap) + (day - 1);
    return ((uint32_t)days * 86400u) + (uint32_t)((hour * 3600) + (minute * 60) + second);
}

EXPORT void realtime_local_seconds(uint8_t* rdram, recomp_context* ctx) {
    uint32_t seconds;
#ifdef _WIN32
    SYSTEMTIME st;

    GetLocalTime(&st);
    seconds = to_seconds(st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
#else
    time_t now = time(NULL);
    struct tm tm;

    localtime_r(&now, &tm);
    seconds = to_seconds(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min,
                         tm.tm_sec > 59 ? 59 : tm.tm_sec);
#endif
    (void)rdram;
    // 32-bit results are kept sign-extended.
    ctx->r[2] = (uint64_t)(int64_t)(int32_t)seconds;
}

#ifdef _WIN32
BOOL WINAPI DllMainCRTStartup(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    (void)instance; (void)reason; (void)reserved;
    return TRUE;
}
#endif
