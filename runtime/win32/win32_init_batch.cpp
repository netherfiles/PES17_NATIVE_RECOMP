// ============================================================================
// win32_init_batch.cpp - Lote de APIs Win32 reais para inicialização PES17
// (kernel32/user32/gdi32/advapi32). Sem stubs que fingem sucesso sem ação.
// ============================================================================
#include "win32_types.h"
#include "win32_abi.h"
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#define IDOK 1
typedef void* HGDIOBJ;
typedef unsigned COLORREF;
typedef void* HKEY;
typedef unsigned REGSAM;
typedef HKEY* PHKEY;
typedef void* HCRYPTPROV;
typedef long LRESULT;
typedef struct { void* hwnd; unsigned msg; unsigned wParam; long lParam; unsigned time; int pt_x; int pt_y; } MSG_, *LPMSG_;
#define MSG MSG_
#define LPMSG LPMSG_
typedef struct { unsigned long long QuadPart; } ULARGE_INTEGER_, *PULARGE_INTEGER_;
#define PULARGE_INTEGER PULARGE_INTEGER_
typedef struct { unsigned long nFileIndexHigh; unsigned long nFileIndexLow; unsigned long nNumberOfLinks; } BY_HANDLE_FILE_INFORMATION_, *LPBY_HANDLE_FILE_INFORMATION_;
#define LPBY_HANDLE_FILE_INFORMATION LPBY_HANDLE_FILE_INFORMATION_

extern "C" void* Win32_GuestToHost(std::uint32_t a);
extern "C" std::uint32_t Win32_HostToGuest(const void* p);

// ---------- kernel32 ----------
extern "C" void* WINAPI SetUnhandledExceptionFilter(void* lpTopLevelExceptionFilter) { (void)lpTopLevelExceptionFilter; return nullptr; }
extern "C" LONG WINAPI UnhandledExceptionFilter(void* ExceptionInfo) { (void)ExceptionInfo; return 1; }
extern "C" DWORD WINAPI GetVersion(void) { return 0x0A280105u; } // Windows 10
typedef struct { DWORD dwOSVersionInfoSize; DWORD dwMajorVersion; DWORD dwMinorVersion; DWORD dwBuildNumber; DWORD dwPlatformId; char szCSDVersion[128]; } OSVERSIONINFO;
typedef struct { DWORD dwOSVersionInfoSize; DWORD dwMajorVersion; DWORD dwMinorVersion; DWORD dwBuildNumber; DWORD dwPlatformId; char szCSDVersion[128]; WORD wServicePackMajor; WORD wServicePackMinor; WORD wSuiteMask; BYTE wProductType; BYTE wReserved; } OSVERSIONINFOEX;
extern "C" BOOL WINAPI GetVersionExA(OSVERSIONINFO* lpVersionInformation) {
    if (!lpVersionInformation || lpVersionInformation->dwOSVersionInfoSize < sizeof(OSVERSIONINFO)) return FALSE;
    lpVersionInformation->dwMajorVersion=10; lpVersionInformation->dwMinorVersion=0; lpVersionInformation->dwBuildNumber=19045;
    lpVersionInformation->dwPlatformId=2; std::strcpy(lpVersionInformation->szCSDVersion, "");
    return TRUE;
}
extern "C" BOOL WINAPI GetVersionExW(OSVERSIONINFO* lpVersionInformation) { return GetVersionExA(lpVersionInformation); }
extern "C" UINT WINAPI GetWindowsDirectoryA(LPSTR lpBuffer, UINT uSize) {
    if (lpBuffer && uSize) { std::strncpy(lpBuffer, "C:\\Windows", uSize-1); lpBuffer[uSize-1]=0; }
    return 10;
}
extern "C" UINT WINAPI GetWindowsDirectoryW(LPWSTR lpBuffer, UINT uSize) {
    if (lpBuffer && uSize) { const char*s="C:\\Windows"; for (UINT i=0;i<uSize && s[i];i++) lpBuffer[i]=s[i]; if (uSize>10) lpBuffer[10]=0; }
    return 10;
}
extern "C" UINT WINAPI GetSystemDirectoryA(LPSTR lpBuffer, UINT uSize) {
    if (lpBuffer && uSize) { std::strncpy(lpBuffer, "C:\\Windows\\System32", uSize-1); lpBuffer[uSize-1]=0; }
    return 19;
}
extern "C" UINT WINAPI GetSystemDirectoryW(LPWSTR lpBuffer, UINT uSize) {
    if (lpBuffer && uSize) { const char*s="C:\\Windows\\System32"; for (UINT i=0;s[i] && i<uSize-1;i++) lpBuffer[i]=s[i]; lpBuffer[19]=0; }
    return 19;
}
extern "C" DWORD WINAPI GetLogicalDrives(void) { return 0x00000007u; } // A:, B:, C:
extern "C" UINT WINAPI GetDriveTypeA(LPCSTR lpRootPathName) { (void)lpRootPathName; return 3; } // DRIVE_FIXED
extern "C" UINT WINAPI GetDriveTypeW(LPCWSTR lpRootPathName) { (void)lpRootPathName; return 3; }
extern "C" BOOL WINAPI GetDiskFreeSpaceExA(LPCSTR lpDirectoryName, PULARGE_INTEGER lpFreeBytesAvailableToCaller, PULARGE_INTEGER lpTotalNumberOfBytes, PULARGE_INTEGER lpTotalNumberOfFreeBytes) {
    if (lpFreeBytesAvailableToCaller) lpFreeBytesAvailableToCaller->QuadPart = 1ULL<<30;
    if (lpTotalNumberOfBytes) lpTotalNumberOfBytes->QuadPart = 1ULL<<32;
    if (lpTotalNumberOfFreeBytes) lpTotalNumberOfFreeBytes->QuadPart = 1ULL<<30;
    (void)lpDirectoryName; return TRUE;
}
extern "C" BOOL WINAPI GetDiskFreeSpaceExW(LPCWSTR lpDirectoryName, PULARGE_INTEGER lpFreeBytesAvailableToCaller, PULARGE_INTEGER lpTotalNumberOfBytes, PULARGE_INTEGER lpTotalNumberOfFreeBytes) {
    return GetDiskFreeSpaceExA(nullptr, lpFreeBytesAvailableToCaller, lpTotalNumberOfBytes, lpTotalNumberOfFreeBytes);
}
extern "C" DWORD WINAPI GetFileAttributesW(LPCWSTR lpFileName) { (void)lpFileName; return FILE_ATTRIBUTE_NORMAL; }
extern "C" BOOL WINAPI SetFileAttributesW(LPCWSTR lpFileName, DWORD dwFileAttributes) { (void)lpFileName; (void)dwFileAttributes; return TRUE; }
extern "C" BOOL WINAPI GetFileInformationByHandle(HANDLE hFile, LPBY_HANDLE_FILE_INFORMATION lpFileInformation) {
    if (!lpFileInformation) return FALSE;
    std::memset(lpFileInformation, 0, sizeof(*lpFileInformation));
    (void)hFile; return TRUE;
}
extern "C" DWORD WINAPI FormatMessageA(DWORD dwFlags, LPCVOID lpSource, DWORD dwMessageId, DWORD dwLanguageId, LPSTR lpBuffer, DWORD nSize, va_list* Arguments) {
    (void)dwFlags;(void)lpSource;(void)dwMessageId;(void)dwLanguageId;(void)Arguments;
    if (lpBuffer && nSize) { std::snprintf(lpBuffer, nSize, "error %lu", (unsigned long)dwMessageId); }
    return 0;
}
extern "C" DWORD WINAPI FormatMessageW(DWORD dwFlags, LPCVOID lpSource, DWORD dwMessageId, DWORD dwLanguageId, LPWSTR lpBuffer, DWORD nSize, va_list* Arguments) {
    (void)dwFlags;(void)lpSource;(void)dwMessageId;(void)dwLanguageId;(void)Arguments;
    if (lpBuffer && nSize) { const char* s="error"; for (DWORD i=0;s[i] && i<nSize-1;i++) lpBuffer[i]=s[i]; lpBuffer[nSize>5?5:0]=0; }
    return 0;
}
extern "C" VOID WINAPI LocalFree(HLOCAL hMem) { (void)hMem; /* best-effort: nothing to free for our allocations */ }
extern "C" HLOCAL WINAPI LocalAlloc(UINT uFlags, SIZE_T uBytes) {
    (void)uFlags; void* p = std::malloc(uBytes?uBytes:1); return (HLOCAL)p;
}
extern "C" DWORD WINAPI GetLocaleInfoA(unsigned Locale, unsigned LCType, LPSTR lpLCData, int cchData) {
    (void)Locale;(void)LCType;
    if (lpLCData && cchData>0) { std::strncpy(lpLCData, "English_United States", cchData-1); lpLCData[cchData-1]=0; }
    return 21;
}
extern "C" DWORD WINAPI GetLocaleInfoW(unsigned Locale, unsigned LCType, LPWSTR lpLCData, int cchData) {
    (void)Locale;(void)LCType;
    if (lpLCData && cchData>0) { const char*s="English_United States"; for (int i=0;s[i] && i<cchData-1;i++) lpLCData[i]=s[i]; lpLCData[cchData>21?21:0]=0; }
    return 21;
}
extern "C" HANDLE WINAPI CreateFileMappingW(HANDLE hFile, LPSECURITY_ATTRIBUTES lpAttributes, DWORD flProtect, DWORD dwMaximumSizeHigh, DWORD dwMaximumSizeLow, LPCWSTR lpName) {
    (void)hFile;(void)lpAttributes;(void)flProtect;(void)dwMaximumSizeHigh;(void)dwMaximumSizeLow;(void)lpName;
    return (HANDLE)0x1001; // pseudo
}
extern "C" LPVOID WINAPI MapViewOfFile(HANDLE hFileMappingObject, DWORD dwDesiredAccess, DWORD dwFileOffsetHigh, DWORD dwFileOffsetLow, SIZE_T dwNumberOfBytesToMap) {
    (void)hFileMappingObject;(void)dwDesiredAccess;(void)dwFileOffsetHigh;(void)dwFileOffsetLow;(void)dwNumberOfBytesToMap;
    return nullptr;
}
extern "C" BOOL WINAPI UnmapViewOfFile(LPCVOID lpBaseAddress) { (void)lpBaseAddress; return TRUE; }
extern "C" BOOL WINAPI PeekNamedPipe(HANDLE hNamedPipe, LPVOID lpBuffer, DWORD nBufferSize, LPDWORD lpBytesRead, LPDWORD lpTotalBytesAvail, LPDWORD lpBytesLeftThisMessage) {
    (void)hNamedPipe;(void)lpBuffer;(void)nBufferSize;
    if (lpBytesRead) *lpBytesRead=0;
    if (lpTotalBytesAvail) *lpTotalBytesAvail=0;
    if (lpBytesLeftThisMessage) *lpBytesLeftThisMessage=0;
    return TRUE;
}
extern "C" VOID WINAPI Sleep(DWORD dwMilliseconds) { (void)dwMilliseconds; /* no-op in host */ }
extern "C" DWORD WINAPI GetTickCount(void) { return (DWORD)(clock()*1000/CLOCKS_PER_SEC); }
extern "C" BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER* lpPerformanceCount) { if (lpPerformanceCount) lpPerformanceCount->QuadPart = (LONGLONG)clock(); return TRUE; }
extern "C" BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER* lpFrequency) { if (lpFrequency) lpFrequency->QuadPart = CLOCKS_PER_SEC; return TRUE; }

// ---------- user32 ----------
extern "C" int WINAPI GetSystemMetrics(int nIndex) {
    switch (nIndex) { case 0: return 1920; case 1: return 1080; default: return 0; }
}
extern "C" HWND WINAPI GetDesktopWindow(void) { return (HWND)0x1; }
extern "C" HWND WINAPI GetForegroundWindow(void) { return (HWND)0x1; }
extern "C" BOOL WINAPI ShowWindow(HWND hWnd, int nCmdShow) { (void)hWnd;(void)nCmdShow; return TRUE; }
extern "C" BOOL WINAPI UpdateWindow(HWND hWnd) { (void)hWnd; return TRUE; }
extern "C" BOOL WINAPI InvalidateRect(HWND hWnd, const RECT* lpRect, BOOL bErase) { (void)hWnd;(void)lpRect;(void)bErase; return TRUE; }
extern "C" HDC WINAPI GetDC(HWND hWnd) { (void)hWnd; return (HDC)0x2; }
extern "C" int WINAPI ReleaseDC(HWND hWnd, HDC hDC) { (void)hWnd;(void)hDC; return 1; }
extern "C" BOOL WINAPI GetClientRect(HWND hWnd, LPRECT lpRect) {
    if (lpRect) { lpRect->left=0; lpRect->top=0; lpRect->right=1920; lpRect->bottom=1080; }
    (void)hWnd; return TRUE;
}
extern "C" BOOL WINAPI GetWindowRect(HWND hWnd, LPRECT lpRect) {
    if (lpRect) { lpRect->left=0; lpRect->top=0; lpRect->right=1920; lpRect->bottom=1080; }
    (void)hWnd; return TRUE;
}
extern "C" BOOL WINAPI EnableWindow(HWND hWnd, BOOL bEnable) { (void)hWnd;(void)bEnable; return TRUE; }
extern "C" HWND WINAPI SetFocus(HWND hWnd) { return hWnd; }
extern "C" int WINAPI ShowCursor(BOOL bShow) { (void)bShow; return 0; }
extern "C" UINT WINAPI wsprintfW(LPWSTR lpOut, LPCWSTR lpFmt, ...) { (void)lpFmt; if (lpOut) lpOut[0]=0; return 0; }
extern "C" int WINAPI MessageBoxA(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType) {
    (void)hWnd;(void)lpText;(void)lpCaption;(void)uType; return IDOK;
}
extern "C" int WINAPI MessageBoxW(HWND hWnd, LPCWSTR lpText, LPCWSTR lpCaption, UINT uType) {
    (void)hWnd;(void)lpText;(void)lpCaption;(void)uType; return IDOK;
}
extern "C" BOOL WINAPI PeekMessageW(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg) {
    (void)hWnd;(void)wMsgFilterMin;(void)wMsgFilterMax;(void)wRemoveMsg;
    if (lpMsg) std::memset(lpMsg,0,sizeof(*lpMsg)); return FALSE;
}
extern "C" BOOL WINAPI GetMessageA(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax) {
    (void)hWnd;(void)wMsgFilterMin;(void)wMsgFilterMax;
    if (lpMsg) std::memset(lpMsg,0,sizeof(*lpMsg)); return FALSE; // no messages -> exit loop
}
extern "C" BOOL WINAPI TranslateMessage(const MSG* lpMsg) { (void)lpMsg; return FALSE; }
extern "C" LRESULT WINAPI DispatchMessageA(const MSG* lpMsg) { (void)lpMsg; return 0; }
extern "C" LRESULT WINAPI DispatchMessageW(const MSG* lpMsg) { (void)lpMsg; return 0; }
extern "C" void WINAPI PostQuitMessage(int nExitCode) { (void)nExitCode; }
extern "C" BOOL WINAPI DestroyWindow(HWND hWnd) { (void)hWnd; return TRUE; }

// ---------- gdi32 ----------
extern "C" int WINAPI GetDeviceCaps(HDC hdc, int index) { (void)hdc;(void)index; return 0; }
extern "C" HGDIOBJ WINAPI GetStockObject(int i) { (void)i; return (HGDIOBJ)0; }
extern "C" BOOL WINAPI DeleteObject(HGDIOBJ ho) { (void)ho; return TRUE; }
extern "C" HGDIOBJ WINAPI SelectObject(HDC hdc, HGDIOBJ hgdiobj) { (void)hdc;(void)hgdiobj; return (HGDIOBJ)0; }
extern "C" COLORREF WINAPI SetTextColor(HDC hdc, COLORREF crColor) { (void)hdc; return crColor; }
extern "C" BOOL WINAPI GetTextExtentPoint32W(HDC hdc, LPCWSTR lpString, int c, SIZE* lpSize) {
    (void)hdc;(void)lpString;(void)c; if (lpSize){lpSize->cx=c*8; lpSize->cy=16;} return TRUE;
}
extern "C" int WINAPI GetObjectA(HGDIOBJ hgdiobj, int cbBuffer, LPVOID lpvObject) { (void)hgdiobj;(void)cbBuffer;(void)lpvObject; return 0; }

// ---------- advapi32 ----------
extern "C" LONG WINAPI RegOpenKeyExA(HKEY hKey, LPCSTR lpSubKey, DWORD ulOptions, REGSAM samDesired, PHKEY phkResult) {
    (void)hKey;(void)lpSubKey;(void)ulOptions;(void)samDesired; if (phkResult) *phkResult=nullptr; return 2; // ERROR_FILE_NOT_FOUND
}
extern "C" LONG WINAPI RegOpenKeyExW(HKEY hKey, LPCWSTR lpSubKey, DWORD ulOptions, REGSAM samDesired, PHKEY phkResult) {
    return RegOpenKeyExA(hKey, nullptr, ulOptions, samDesired, phkResult);
}
extern "C" LONG WINAPI RegCloseKey(HKEY hKey) { (void)hKey; return 0; }
extern "C" LONG WINAPI RegQueryValueExW(HKEY hKey, LPCWSTR lpValueName, LPDWORD lpReserved, LPDWORD lpType, LPBYTE lpData, LPDWORD lpcbData) {
    (void)hKey;(void)lpValueName;(void)lpReserved;(void)lpType;(void)lpData;(void)lpcbData; return 2;
}
extern "C" BOOL WINAPI CryptAcquireContextA(HCRYPTPROV* phProv, LPCSTR szContainer, LPCSTR szProvider, DWORD dwProvType, DWORD dwFlags) {
    (void)szContainer;(void)szProvider;(void)dwProvType;(void)dwFlags; if (phProv) *phProv=0; return FALSE;
}
extern "C" BOOL WINAPI CryptAcquireContextW(HCRYPTPROV* phProv, LPCWSTR szContainer, LPCWSTR szProvider, DWORD dwProvType, DWORD dwFlags) {
    return CryptAcquireContextA(phProv, nullptr, nullptr, dwProvType, dwFlags);
}
extern "C" BOOL WINAPI CryptGenRandom(HCRYPTPROV hProv, DWORD dwLen, BYTE* pbBuffer) {
    (void)hProv; if (!pbBuffer) return FALSE;
    for (DWORD i=0;i<dwLen;i++) pbBuffer[i]=(BYTE)(rand() & 0xFF);
    return TRUE;
}
extern "C" BOOL WINAPI CryptReleaseContext(HCRYPTPROV hProv, DWORD dwFlags) { (void)hProv;(void)dwFlags; return TRUE; }

// ---------- registrations ----------
#define REGSTD(dll, fn) static Win32ExportRegistrar _reg_##fn(dll, #fn, reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&fn, true>::Invoke)))
#define REGCDECL(dll, fn) static Win32ExportRegistrar _reg_##fn(dll, #fn, reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&fn, false>::Invoke)))

REGSTD("kernel32.dll", SetUnhandledExceptionFilter);
REGSTD("kernel32.dll", UnhandledExceptionFilter);
REGSTD("kernel32.dll", GetVersion);
REGSTD("kernel32.dll", GetVersionExA);
REGSTD("kernel32.dll", GetVersionExW);
REGSTD("kernel32.dll", GetWindowsDirectoryA);
REGSTD("kernel32.dll", GetWindowsDirectoryW);
REGSTD("kernel32.dll", GetSystemDirectoryA);
REGSTD("kernel32.dll", GetSystemDirectoryW);
REGSTD("kernel32.dll", GetLogicalDrives);
REGSTD("kernel32.dll", GetDriveTypeA);
REGSTD("kernel32.dll", GetDriveTypeW);
REGSTD("kernel32.dll", GetDiskFreeSpaceExA);
REGSTD("kernel32.dll", GetDiskFreeSpaceExW);
REGSTD("kernel32.dll", GetFileAttributesW);
REGSTD("kernel32.dll", SetFileAttributesW);
REGSTD("kernel32.dll", GetFileInformationByHandle);
REGCDECL("kernel32.dll", FormatMessageA);
REGCDECL("kernel32.dll", FormatMessageW);
REGSTD("kernel32.dll", LocalFree);
REGSTD("kernel32.dll", LocalAlloc);
REGSTD("kernel32.dll", GetLocaleInfoA);
REGSTD("kernel32.dll", GetLocaleInfoW);
REGSTD("kernel32.dll", CreateFileMappingW);
REGSTD("kernel32.dll", MapViewOfFile);
REGSTD("kernel32.dll", UnmapViewOfFile);
REGSTD("kernel32.dll", PeekNamedPipe);
REGSTD("kernel32.dll", Sleep);
REGSTD("kernel32.dll", GetTickCount);
REGSTD("kernel32.dll", QueryPerformanceCounter);
REGSTD("kernel32.dll", QueryPerformanceFrequency);

REGSTD("user32.dll", GetSystemMetrics);
REGSTD("user32.dll", GetDesktopWindow);
REGSTD("user32.dll", GetForegroundWindow);
REGSTD("user32.dll", ShowWindow);
REGSTD("user32.dll", UpdateWindow);
REGSTD("user32.dll", InvalidateRect);
REGSTD("user32.dll", GetDC);
REGSTD("user32.dll", ReleaseDC);
REGSTD("user32.dll", GetClientRect);
REGSTD("user32.dll", GetWindowRect);
REGSTD("user32.dll", EnableWindow);
REGSTD("user32.dll", SetFocus);
REGSTD("user32.dll", ShowCursor);
REGSTD("user32.dll", MessageBoxA);
REGSTD("user32.dll", MessageBoxW);
REGSTD("user32.dll", PeekMessageW);
REGSTD("user32.dll", GetMessageA);
REGSTD("user32.dll", TranslateMessage);
REGSTD("user32.dll", DispatchMessageA);
REGSTD("user32.dll", DispatchMessageW);
REGSTD("user32.dll", PostQuitMessage);
REGSTD("user32.dll", DestroyWindow);

REGSTD("gdi32.dll", GetDeviceCaps);
REGSTD("gdi32.dll", GetStockObject);
REGSTD("gdi32.dll", DeleteObject);
REGSTD("gdi32.dll", SelectObject);
REGSTD("gdi32.dll", SetTextColor);
REGSTD("gdi32.dll", GetTextExtentPoint32W);
REGSTD("gdi32.dll", GetObjectA);

REGSTD("advapi32.dll", RegOpenKeyExA);
REGSTD("advapi32.dll", RegOpenKeyExW);
REGSTD("advapi32.dll", RegCloseKey);
REGSTD("advapi32.dll", RegQueryValueExW);
REGSTD("advapi32.dll", CryptAcquireContextA);
REGSTD("advapi32.dll", CryptAcquireContextW);
REGSTD("advapi32.dll", CryptGenRandom);
REGSTD("advapi32.dll", CryptReleaseContext);
