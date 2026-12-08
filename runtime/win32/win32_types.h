#pragma once
// ============================================================================
// win32_types.h - Tipos/constantes Win32 em C++ puro (sem <windows.h>)
// Alvo: Android ARM64 (NDK 27, C++20). O "guest" é x86 de 32 bits.
// ============================================================================

#include <cstdint>
#include <cstddef>

#if defined(__clang__)
#pragma clang diagnostic ignored "-Wgnu-anonymous-struct"
#pragma clang diagnostic ignored "-Wnested-anon-types"
#endif

// Convenções de chamada / exportação
#define WINAPI
#define CALLBACK
#define APIENTRY
#define STDMETHODCALLTYPE
#define CDECL
#define WIN32_API extern "C" __attribute__((visibility("default")))

#ifndef NULL
#define NULL nullptr
#endif
#define TRUE  1
#define FALSE 0
#define MAX_PATH 260
#define INFINITE 0xFFFFFFFFu

// Tipos escalares
typedef void            VOID;
typedef char            CHAR;
typedef uint16_t        WCHAR;
typedef uint8_t         BYTE;
typedef uint16_t        WORD;
typedef uint32_t        DWORD;
typedef int32_t         LONG;
typedef uint32_t        ULONG;
typedef int32_t         BOOL;
typedef int32_t         INT;
typedef uint32_t        UINT;
typedef int16_t         SHORT;
typedef uint16_t        USHORT;
typedef float           FLOAT;
typedef long long       LONGLONG;
typedef unsigned long long ULONGLONG;
typedef uint64_t        DWORD64;
typedef uint32_t        GPTR;

typedef size_t          SIZE_T;
typedef intptr_t        INT_PTR;
typedef uintptr_t       UINT_PTR;
typedef uintptr_t       ULONG_PTR;
typedef uintptr_t       DWORD_PTR;
typedef intptr_t        LONG_PTR;

typedef BYTE*           LPBYTE;
typedef DWORD*          LPDWORD;
typedef LONG*           PLONG;
typedef LONG*           LPLONG;
typedef BOOL*           LPBOOL;
typedef void*           PVOID;
typedef void*           LPVOID;
typedef const void*     LPCVOID;
typedef char*           LPSTR;
typedef const char*     LPCSTR;
typedef WCHAR*          LPWSTR;
typedef const WCHAR*    LPCWSTR;

typedef int32_t         HRESULT;
typedef DWORD           LCID;
typedef WORD            ATOM;
typedef UINT_PTR        WPARAM;
typedef LONG_PTR        LPARAM;
typedef LONG_PTR        LRESULT;

// Handles
typedef void* HANDLE;
typedef void* HMODULE;
typedef void* HINSTANCE;
typedef void* HWND;
typedef void* HDC;
typedef void* HMENU;
typedef void* HICON;
typedef void* HCURSOR;
typedef void* HBRUSH;
typedef void* HMONITOR;
typedef void* HGLOBAL;
typedef void* HLOCAL;
typedef HANDLE* PHANDLE;

#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)

typedef intptr_t (*FARPROC)(void);
typedef FARPROC  PROC;

// Structs
struct POINT { LONG x; LONG y; };
struct SIZE  { LONG cx; LONG cy; };
struct RECT  { LONG left; LONG top; LONG right; LONG bottom; };
typedef POINT* LPPOINT;
typedef RECT*  LPRECT;

struct FILETIME { DWORD dwLowDateTime; DWORD dwHighDateTime; };

typedef struct _WIN32_FIND_DATAA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
    DWORD dwReserved0;
    DWORD dwReserved1;
    char  cFileName[MAX_PATH];
    char  cAlternateFileName[14];
} WIN32_FIND_DATAA, *LPWIN32_FIND_DATAA;

typedef struct _WIN32_FIND_DATAW {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
    DWORD dwReserved0;
    DWORD dwReserved1;
    WCHAR cFileName[MAX_PATH];
    WCHAR cAlternateFileName[14];
} WIN32_FIND_DATAW, *LPWIN32_FIND_DATAW;

// Layout compatível com o guest x86 (ponteiros e SIZE_T de 32 bits).
typedef struct _MEMORY_BASIC_INFORMATION {
    std::uint32_t BaseAddress;
    std::uint32_t AllocationBase;
    DWORD AllocationProtect;
    std::uint32_t RegionSize;
    DWORD State;
    DWORD Protect;
    DWORD Type;
} MEMORY_BASIC_INFORMATION, *PMEMORY_BASIC_INFORMATION;

#define MEM_COMMIT   0x1000u
#define MEM_RESERVE  0x2000u
#define MEM_FREE     0x10000u
#define PAGE_NOACCESS 0x01u
#define PAGE_READONLY 0x02u
#define PAGE_READWRITE 0x04u

struct CRITICAL_SECTION { void* DebugInfo; LONG LockCount; LONG RecursionCount; HANDLE OwningThread; HANDLE LockSemaphore; ULONG_PTR SpinCount; };
typedef CRITICAL_SECTION* LPCRITICAL_SECTION;

typedef struct _STARTUPINFOW {
    DWORD cb; LPWSTR lpReserved; LPWSTR lpDesktop; LPWSTR lpTitle;
    DWORD dwX; DWORD dwY; DWORD dwXSize; DWORD dwYSize;
    DWORD dwXCountChars; DWORD dwYCountChars; DWORD dwFillAttribute; DWORD dwFlags;
    WORD wShowWindow; WORD cbReserved2; LPBYTE lpReserved2;
    HANDLE hStdInput; HANDLE hStdOutput; HANDLE hStdError;
} STARTUPINFOW, *LPSTARTUPINFOW;

typedef struct _MEMORYSTATUS {
    DWORD dwLength; SIZE_T dwMemoryLoad; SIZE_T dwTotalPhys; SIZE_T dwAvailPhys;
    SIZE_T dwTotalPageFile; SIZE_T dwAvailPageFile; SIZE_T dwTotalVirtual; SIZE_T dwAvailVirtual;
} MEMORYSTATUS, *LPMEMORYSTATUS;

struct SYSTEMTIME {
    WORD wYear; WORD wMonth; WORD wDayOfWeek; WORD wDay;
    WORD wHour; WORD wMinute; WORD wSecond; WORD wMilliseconds;
};

typedef struct _SYSTEM_INFO {
    union { DWORD dwOemId; struct { WORD wProcessorArchitecture; WORD wReserved; }; };
    DWORD dwPageSize;
    GPTR  lpMinimumApplicationAddress;
    GPTR  lpMaximumApplicationAddress;
    DWORD_PTR dwActiveProcessorMask;
    DWORD dwNumberOfProcessors;
    DWORD dwProcessorType;
    DWORD dwAllocationGranularity;
    WORD  wProcessorLevel;
    WORD  wProcessorRevision;
} SYSTEM_INFO;

typedef struct _OSVERSIONINFOEXW {
    DWORD dwOSVersionInfoSize;
    DWORD dwMajorVersion;
    DWORD dwMinorVersion;
    DWORD dwBuildNumber;
    DWORD dwPlatformId;
    WCHAR szCSDVersion[128];
    WORD  wServicePackMajor;
    WORD  wServicePackMinor;
    WORD  wSuiteMask;
    BYTE  wProductType;
    BYTE  wReserved;
} OSVERSIONINFOEXW;

struct _TIME_ZONE_INFORMATION {
    LONG Bias;
    WCHAR StandardName[32];
    SYSTEMTIME StandardDate;
    LONG StandardBias;
    WCHAR DaylightName[32];
    SYSTEMTIME DaylightDate;
    LONG DaylightBias;
};
typedef struct _TIME_ZONE_INFORMATION TIME_ZONE_INFORMATION;
typedef TIME_ZONE_INFORMATION* LPTIME_ZONE_INFORMATION;
typedef OSVERSIONINFOEXW* LPOSVERSIONINFOEXW;
typedef SYSTEM_INFO* LPSYSTEM_INFO;
typedef SYSTEMTIME* LPSYSTEMTIME;
typedef FILETIME* LPFILETIME;
typedef unsigned long long DWORDLONG;

union LARGE_INTEGER {
    struct { DWORD LowPart; LONG HighPart; };
    LONGLONG QuadPart;
};
typedef LARGE_INTEGER* PLARGE_INTEGER;

union ULARGE_INTEGER {
    struct { DWORD LowPart; DWORD HighPart; };
    ULONGLONG QuadPart;
};

struct GUID {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t  Data4[8];
};
typedef GUID  IID;
typedef GUID  CLSID;

struct SECURITY_ATTRIBUTES {
    DWORD nLength;
    GPTR  lpSecurityDescriptor;
    BOOL  bInheritHandle;
};
typedef SECURITY_ATTRIBUTES* LPSECURITY_ATTRIBUTES;

struct OVERLAPPED {
    DWORD Internal;
    DWORD InternalHigh;
    DWORD Offset;
    DWORD OffsetHigh;
    GPTR  hEvent;
};
typedef OVERLAPPED* LPOVERLAPPED;

// Macros utilitárias
#define LOWORD(l)      ((WORD)((DWORD_PTR)(l) & 0xFFFF))
#define HIWORD(l)      ((WORD)(((DWORD_PTR)(l) >> 16) & 0xFFFF))
#define LOBYTE(w)      ((BYTE)((DWORD_PTR)(w) & 0xFF))
#define HIBYTE(w)      ((BYTE)(((DWORD_PTR)(w) >> 8) & 0xFF))
#define MAKEWORD(a, b) ((WORD)(((BYTE)(a)) | ((WORD)((BYTE)(b))) << 8))
#define MAKELONG(a, b) ((LONG)(((WORD)(a)) | ((DWORD)((WORD)(b))) << 16))

#define SUCCEEDED(hr)  (((HRESULT)(hr)) >= 0)
#define FAILED(hr)     (((HRESULT)(hr)) < 0)

// HRESULT
#define S_OK            ((HRESULT)0)
#define S_FALSE         ((HRESULT)1)
#define E_NOTIMPL       ((HRESULT)0x80004001L)
#define E_NOINTERFACE   ((HRESULT)0x80004002L)
#define E_POINTER       ((HRESULT)0x80004003L)
#define E_ABORT         ((HRESULT)0x80004004L)
#define E_FAIL          ((HRESULT)0x80004005L)
#define E_OUTOFMEMORY   ((HRESULT)0x8007000EL)
#define E_INVALIDARG    ((HRESULT)0x80070057L)

// Códigos de erro
#define ERROR_SUCCESS               0u
#define ERROR_FILE_NOT_FOUND        2u
#define ERROR_PATH_NOT_FOUND        3u
#define ERROR_TOO_MANY_OPEN_FILES   4u
#define ERROR_ACCESS_DENIED         5u
#define ERROR_INVALID_HANDLE        6u
#define ERROR_NOT_ENOUGH_MEMORY     8u
#define ERROR_INVALID_DATA          13u
#define ERROR_OUTOFMEMORY           14u
#define ERROR_HANDLE_EOF            38u
#define ERROR_FILE_EXISTS           80u
#define ERROR_INVALID_PARAMETER     87u
#define ERROR_MOD_NOT_FOUND         126u
#define ERROR_PROC_NOT_FOUND        127u
#define ERROR_ALREADY_EXISTS          183u
#define ERROR_INVALID_ADDRESS         487u
#define ERROR_INSUFFICIENT_BUFFER     122u
#define ERROR_CALL_NOT_IMPLEMENTED    120u
#define ERROR_NOT_SUPPORTED           50u
#define ERROR_INVALID_SID             1305u
#define ERROR_NONE_MAPPED             1332u
#define ERROR_RESOURCE_NAME_NOT_FOUND 1814u
#define ERROR_RESOURCE_TYPE_NOT_FOUND 1815u

// Memória virtual
#define MEM_COMMIT       0x00001000u
#define MEM_RESERVE      0x00002000u
#define MEM_DECOMMIT     0x00004000u
#define MEM_RELEASE      0x00008000u
#define MEM_FREE         0x00010000u
#define MEM_RESET        0x00080000u
#define MEM_TOP_DOWN     0x00100000u

#define PAGE_NOACCESS           0x01u
#define PAGE_READONLY           0x02u
#define PAGE_READWRITE          0x04u
#define PAGE_WRITECOPY          0x08u
#define PAGE_EXECUTE            0x10u
#define PAGE_EXECUTE_READ       0x20u
#define PAGE_EXECUTE_READWRITE  0x40u
#define PAGE_EXECUTE_WRITECOPY  0x80u

// Arquivos
#define GENERIC_READ     0x80000000u
#define GENERIC_WRITE    0x40000000u
#define GENERIC_EXECUTE  0x20000000u
#define GENERIC_ALL      0x10000000u

#define FILE_SHARE_READ    0x00000001u
#define FILE_SHARE_WRITE   0x00000002u
#define FILE_SHARE_DELETE  0x00000004u

#define CREATE_NEW         1u
#define CREATE_ALWAYS      2u
#define OPEN_EXISTING      3u
#define OPEN_ALWAYS        4u
#define TRUNCATE_EXISTING  5u

#define FILE_ATTRIBUTE_READONLY   0x00000001u
#define FILE_ATTRIBUTE_DIRECTORY  0x00000010u
#define FILE_ATTRIBUTE_NORMAL     0x00000080u
#define FILE_FLAG_OVERLAPPED      0x40000000u
#define FILE_FLAG_SEQUENTIAL_SCAN 0x08000000u
#define FILE_FLAG_RANDOM_ACCESS   0x10000000u

#define FILE_BEGIN    0u
#define FILE_CURRENT  1u
#define FILE_END      2u

#define INVALID_SET_FILE_POINTER 0xFFFFFFFFu
#define INVALID_FILE_SIZE        0xFFFFFFFFu
#define INVALID_FILE_ATTRIBUTES  0xFFFFFFFFu

// Heap
#define HEAP_NO_SERIALIZE       0x00000001u
#define HEAP_GENERATE_EXCEPTIONS 0x00000004u
#define HEAP_ZERO_MEMORY        0x00000008u

// Wait results
#define WAIT_OBJECT_0           0u
#define WAIT_ABANDONED          0x00000080u
#define WAIT_TIMEOUT            0x00000102u
#define WAIT_FAILED             0xFFFFFFFFu
#define INFINITE_WAIT           0xFFFFFFFFu

// Standard handles
#define STD_INPUT_HANDLE        ((DWORD)-10)
#define STD_OUTPUT_HANDLE       ((DWORD)-11)
#define STD_ERROR_HANDLE        ((DWORD)-12)

// Code pages
#define CP_ACP                  0u
#define CP_OEMCP                1u
#define CP_UTF8                 65001u

// Backup semantics
#define FILE_FLAG_BACKUP_SEMANTICS 0x02000000u

// File info
#define FILE_TYPE_UNKNOWN       0x0000u
#define FILE_TYPE_DISK          0x0001u
#define FILE_TYPE_CHAR          0x0002u
#define FILE_TYPE_PIPE          0x0003u

// ============================================================================
// API interna da camada de compatibilidade
// ============================================================================
extern "C" void Win32_Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// ADICIONADO AQUI (Estava faltando!)
extern "C" void Win32_ConfigureGuestMemory(void* host_base, std::uint32_t guest_lo, std::uint64_t guest_hi);

// Translates between guest 32-bit addresses and host pointers using the mapping
// installed by Win32_ConfigureGuestMemory. Addresses outside the guest range are
// returned unchanged (the Win32 arena is mapped inside the guest address space).
extern "C" void*    Win32_GuestToHost(std::uint32_t guestAddress);
extern "C" std::uint32_t Win32_HostToGuest(const void* hostPointer);

extern "C" uint32_t Win32_RegisterExport(const char* dll, const char* name, void* hostFn);
extern "C" uint32_t Win32_ResolveImport(const char* dll, const char* name);
extern "C" uint32_t Win32_ResolveImportOrdinal(const char* dll, std::uint16_t ordinal);
extern "C" uint32_t Win32_RegisterOrdinalExport(const char* dll, std::uint16_t ordinal, void* hostFn);

// Import de dados (variavel exportada por uma DLL, ex.: msvcr100!__argc).
// A IAT recebe o VA guest do blob, nao um thunk.
extern "C" uint32_t Win32_RegisterDataExport(const char* dll, const char* name,
                                             const void* bytes, uint32_t size);
extern "C" void* Win32_ResolveThunk(uint32_t guestAddr);
extern "C" bool  Win32_IsThunkAddress(uint32_t guestAddr);

struct Win32ExportRegistrar {
    Win32ExportRegistrar(const char* dll, const char* name, void* fn) { Win32_RegisterExport(dll, name, fn); }
};

#define WIN32_EXPORT(dll, fn) \
    static Win32ExportRegistrar win32_registrar_##fn(dll, #fn, reinterpret_cast<void*>(&fn))

static inline uint32_t Win32_ToGuest(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
static inline void*    Win32_ToHost(uint32_t g)     { return reinterpret_cast<void*>(static_cast<uintptr_t>(g)); }

// Protótipos kernel32
WIN32_API DWORD   WINAPI GetLastError(void);
WIN32_API void    WINAPI SetLastError(DWORD dwErrCode);
WIN32_API LPVOID  WINAPI VirtualAlloc(LPVOID lpAddress, SIZE_T dwSize, DWORD flAllocationType, DWORD flProtect);
WIN32_API BOOL    WINAPI VirtualFree(LPVOID lpAddress, SIZE_T dwSize, DWORD dwFreeType);
WIN32_API BOOL    WINAPI VirtualProtect(LPVOID lpAddress, SIZE_T dwSize, DWORD flNewProtect, LPDWORD lpflOldProtect);
WIN32_API DWORD     WINAPI GetTickCount(void);
WIN32_API ULONGLONG WINAPI GetTickCount64(void);
WIN32_API void      WINAPI Sleep(DWORD dwMilliseconds);
WIN32_API BOOL      WINAPI QueryPerformanceCounter(LARGE_INTEGER* lpPerformanceCount);
WIN32_API BOOL      WINAPI QueryPerformanceFrequency(LARGE_INTEGER* lpFrequency);
WIN32_API HMODULE WINAPI LoadLibraryA(LPCSTR lpLibFileName);
WIN32_API BOOL    WINAPI FreeLibrary(HMODULE hLibModule);
WIN32_API HMODULE WINAPI GetModuleHandleA(LPCSTR lpModuleName);
WIN32_API FARPROC WINAPI GetProcAddress(HMODULE hModule, LPCSTR lpProcName);

// ---- Extensões implementadas (lote 1: arquivos, sincronização, heap, strings, processo/thread) ----
WIN32_API HANDLE WINAPI CreateFileA(LPCSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile);
WIN32_API HANDLE WINAPI CreateFileW(LPCWSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile);
WIN32_API BOOL   WINAPI ReadFile(HANDLE hFile, LPVOID lpBuffer, DWORD nNumberOfBytesToRead, LPDWORD lpNumberOfBytesRead, LPOVERLAPPED lpOverlapped);
WIN32_API BOOL   WINAPI WriteFile(HANDLE hFile, LPCVOID lpBuffer, DWORD nNumberOfBytesToWrite, LPDWORD lpNumberOfBytesWritten, LPOVERLAPPED lpOverlapped);
WIN32_API BOOL   WINAPI CloseHandle(HANDLE hObject);
WIN32_API DWORD  WINAPI SetFilePointer(HANDLE hFile, LONG lDistanceToMove, PLONG lpDistanceToMoveHigh, DWORD dwMoveMethod);
WIN32_API BOOL   WINAPI SetFilePointerEx(HANDLE hFile, LARGE_INTEGER liDistanceToMove, PLARGE_INTEGER lpNewFilePointer, DWORD dwMoveMethod);
WIN32_API DWORD  WINAPI GetFileSize(HANDLE hFile, LPDWORD lpFileSizeHigh);
WIN32_API BOOL   WINAPI GetFileSizeEx(HANDLE hFile, PLARGE_INTEGER lpFileSize);
WIN32_API DWORD  WINAPI GetFileAttributesA(LPCSTR lpFileName);
WIN32_API DWORD  WINAPI GetFileAttributesW(LPCWSTR lpFileName);
WIN32_API BOOL   WINAPI CreateDirectoryA(LPCSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes);
WIN32_API BOOL   WINAPI CreateDirectoryW(LPCWSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes);
WIN32_API BOOL   WINAPI DeleteFileA(LPCSTR lpFileName);
WIN32_API BOOL   WINAPI DeleteFileW(LPCWSTR lpFileName);
WIN32_API BOOL   WINAPI RemoveDirectoryA(LPCSTR lpPathName);
WIN32_API BOOL   WINAPI RemoveDirectoryW(LPCWSTR lpPathName);
WIN32_API BOOL   WINAPI MoveFileA(LPCSTR lpExistingFileName, LPCSTR lpNewFileName);
WIN32_API BOOL   WINAPI MoveFileW(LPCWSTR lpExistingFileName, LPCWSTR lpNewFileName);
WIN32_API BOOL   WINAPI MoveFileExW(LPCWSTR lpExistingFileName, LPCWSTR lpNewFileName, DWORD dwFlags);
WIN32_API BOOL   WINAPI FlushFileBuffers(HANDLE hFile);
WIN32_API BOOL   WINAPI SetEndOfFile(HANDLE hFile);
WIN32_API HANDLE WINAPI GetStdHandle(DWORD nStdHandle);

// Sync
WIN32_API VOID   WINAPI InitializeCriticalSection(LPCRITICAL_SECTION lpCriticalSection);
WIN32_API BOOL   WINAPI InitializeCriticalSectionAndSpinCount(LPCRITICAL_SECTION lpCriticalSection, DWORD dwSpinCount);
WIN32_API VOID   WINAPI EnterCriticalSection(LPCRITICAL_SECTION lpCriticalSection);
WIN32_API VOID   WINAPI LeaveCriticalSection(LPCRITICAL_SECTION lpCriticalSection);
WIN32_API BOOL   WINAPI TryEnterCriticalSection(LPCRITICAL_SECTION lpCriticalSection);
WIN32_API VOID   WINAPI DeleteCriticalSection(LPCRITICAL_SECTION lpCriticalSection);
WIN32_API HANDLE WINAPI CreateEventA(LPSECURITY_ATTRIBUTES lpEventAttributes, BOOL bManualReset, BOOL bInitialState, LPCSTR lpName);
WIN32_API HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES lpEventAttributes, BOOL bManualReset, BOOL bInitialState, LPCWSTR lpName);
WIN32_API BOOL   WINAPI SetEvent(HANDLE hEvent);
WIN32_API BOOL   WINAPI ResetEvent(HANDLE hEvent);
WIN32_API HANDLE WINAPI CreateMutexA(LPSECURITY_ATTRIBUTES lpMutexAttributes, BOOL bInitialOwner, LPCSTR lpName);
WIN32_API HANDLE WINAPI CreateMutexW(LPSECURITY_ATTRIBUTES lpMutexAttributes, BOOL bInitialOwner, LPCWSTR lpName);
WIN32_API BOOL   WINAPI ReleaseMutex(HANDLE hMutex);
WIN32_API HANDLE WINAPI CreateSemaphoreA(LPSECURITY_ATTRIBUTES lpSemaphoreAttributes, LONG lInitialCount, LONG lMaximumCount, LPCSTR lpName);
WIN32_API HANDLE WINAPI CreateSemaphoreW(LPSECURITY_ATTRIBUTES lpSemaphoreAttributes, LONG lInitialCount, LONG lMaximumCount, LPCWSTR lpName);
WIN32_API BOOL   WINAPI ReleaseSemaphore(HANDLE hSemaphore, LONG lReleaseCount, LPLONG lpPreviousCount);
WIN32_API DWORD  WINAPI WaitForSingleObject(HANDLE hHandle, DWORD dwMilliseconds);
WIN32_API DWORD  WINAPI WaitForMultipleObjects(DWORD nCount, const HANDLE* lpHandles, BOOL bWaitAll, DWORD dwMilliseconds);
WIN32_API BOOL   WINAPI CreatePipe(PHANDLE hReadPipe, PHANDLE hWritePipe, LPSECURITY_ATTRIBUTES lpPipeAttributes, DWORD nSize);
WIN32_API BOOL   WINAPI DuplicateHandle(HANDLE hSourceProcessHandle, HANDLE hSourceHandle, HANDLE hTargetProcessHandle, PHANDLE lpTargetHandle, DWORD dwDesiredAccess, BOOL bInheritHandle, DWORD dwOptions);

// Heap
WIN32_API HANDLE WINAPI GetProcessHeap(void);
WIN32_API LPVOID WINAPI HeapAlloc(HANDLE hHeap, DWORD dwFlags, SIZE_T dwBytes);
WIN32_API BOOL   WINAPI HeapFree(HANDLE hHeap, DWORD dwFlags, LPVOID lpMem);
WIN32_API BOOL   WINAPI HeapSetInformation(HANDLE hHeap, DWORD HeapInformationClass, PVOID HeapInformation, SIZE_T HeapInformationLength);
WIN32_API HGLOBAL WINAPI GlobalAlloc(UINT uFlags, SIZE_T dwBytes);
WIN32_API HGLOBAL WINAPI GlobalFree(HGLOBAL hMem);
WIN32_API LPVOID  WINAPI GlobalLock(HGLOBAL hMem);
WIN32_API BOOL    WINAPI GlobalUnlock(HGLOBAL hMem);
WIN32_API VOID    WINAPI GlobalMemoryStatus(LPMEMORYSTATUS lpBuffer);

// Process/thread
WIN32_API HANDLE WINAPI GetCurrentProcess(void);
WIN32_API DWORD  WINAPI GetCurrentProcessId(void);
WIN32_API HANDLE WINAPI GetCurrentThread(void);
WIN32_API DWORD  WINAPI GetCurrentThreadId(void);
WIN32_API VOID   WINAPI GetStartupInfoW(LPSTARTUPINFOW lpStartupInfo);
WIN32_API VOID   WINAPI GetSystemInfo(LPSYSTEM_INFO lpSystemInfo);
WIN32_API VOID   WINAPI GetSystemTimeAsFileTime(LPFILETIME lpSystemTimeAsFileTime);
WIN32_API VOID   WINAPI GetLocalTime(LPSYSTEMTIME lpSystemTime);
WIN32_API BOOL   WINAPI SystemTimeToFileTime(const SYSTEMTIME* lpSystemTime, LPFILETIME lpFileTime);
WIN32_API DWORD  WINAPI TlsAlloc(void);
WIN32_API BOOL   WINAPI TlsFree(DWORD dwTlsIndex);
WIN32_API LPVOID WINAPI TlsGetValue(DWORD dwTlsIndex);
WIN32_API BOOL   WINAPI TlsSetValue(DWORD dwTlsIndex, LPVOID lpTlsValue);
WIN32_API LONG   WINAPI InterlockedCompareExchange(LPLONG Destination, LONG ExChange, LONG Comperand);
WIN32_API LONG   WINAPI InterlockedExchange(LPLONG Target, LONG Value);
WIN32_API LONG   WINAPI InterlockedExchangeAdd(LPLONG Addend, LONG Value);
WIN32_API LONG   WINAPI InterlockedIncrement(LPLONG Addend);
WIN32_API LONG   WINAPI InterlockedDecrement(LPLONG Addend);
WIN32_API BOOL   WINAPI IsDebuggerPresent(void);
WIN32_API VOID   WINAPI OutputDebugStringA(LPCSTR lpOutputString);
WIN32_API VOID   WINAPI OutputDebugStringW(LPCWSTR lpOutputString);
WIN32_API VOID   WINAPI RaiseException(DWORD dwExceptionCode, DWORD dwExceptionFlags, DWORD nNumberOfArguments, const ULONG_PTR* lpArguments);
WIN32_API PVOID  WINAPI EncodePointer(PVOID Ptr);
WIN32_API PVOID  WINAPI DecodePointer(PVOID Ptr);
WIN32_API DWORD  WINAPI GetModuleFileNameA(HMODULE hModule, LPSTR lpFilename, DWORD nSize);
WIN32_API DWORD  WINAPI GetModuleFileNameW(HMODULE hModule, LPWSTR lpFilename, DWORD nSize);
WIN32_API HMODULE WINAPI GetModuleHandleW(LPCWSTR lpModuleName);
WIN32_API HMODULE WINAPI LoadLibraryW(LPCWSTR lpLibFileName);
WIN32_API HMODULE WINAPI LoadLibraryExW(LPCWSTR lpLibFileName, HANDLE hFile, DWORD dwFlags);
WIN32_API DWORD  WINAPI GetTempPathW(DWORD nBufferLength, LPWSTR lpBuffer);
WIN32_API DWORD  WINAPI GetCurrentDirectoryW(DWORD nBufferLength, LPWSTR lpBuffer);
WIN32_API DWORD  WINAPI GetFullPathNameA(LPCSTR lpFileName, DWORD nBufferLength, LPSTR lpBuffer, LPSTR* lpFilePart);
WIN32_API DWORD  WINAPI GetLongPathNameA(LPCSTR lpszShortPath, LPSTR lpszLongPath, DWORD cchBuffer);
WIN32_API INT    WINAPI MultiByteToWideChar(UINT CodePage, DWORD dwFlags, LPCSTR lpMultiByteStr, INT cbMultiByte, LPWSTR lpWideCharStr, INT cchWideChar);
WIN32_API INT    WINAPI WideCharToMultiByte(UINT CodePage, DWORD dwFlags, LPCWSTR lpWideCharStr, INT cchWideChar, LPSTR lpMultiByteStr, INT cbMultiByte, LPCSTR lpDefaultChar, LPBOOL lpUsedDefaultChar);
WIN32_API DWORD  WINAPI lstrlenA(LPCSTR lpString);
WIN32_API LPWSTR WINAPI lstrcpyW(LPWSTR lpString1, LPCWSTR lpString2);
WIN32_API INT    WINAPI lstrcmpiA(LPCSTR lpString1, LPCSTR lpString2);
WIN32_API DWORD  WINAPI GetTimeZoneInformation(LPTIME_ZONE_INFORMATION lpTimeZoneInformation);
WIN32_API BOOL   WINAPI VerifyVersionInfoW(LPOSVERSIONINFOEXW lpVersionInformation, DWORD dwTypeMask, DWORDLONG dwlConditionMask);
WIN32_API DWORDLONG WINAPI VerSetConditionMask(DWORDLONG ConditionMask, DWORD TypeMask, BYTE Condition);
WIN32_API VOID   WINAPI GetSystemTime(LPSYSTEMTIME lpSystemTime);

// Arquivos / memória virtual
WIN32_API HANDLE WINAPI FindFirstFileA(LPCSTR lpFileName, LPWIN32_FIND_DATAA lpFindFileData);
WIN32_API HANDLE WINAPI FindFirstFileW(LPCWSTR lpFileName, LPWIN32_FIND_DATAW lpFindFileData);
WIN32_API BOOL   WINAPI FindNextFileA(HANDLE hFindFile, LPWIN32_FIND_DATAA lpFindFileData);
WIN32_API BOOL   WINAPI FindNextFileW(HANDLE hFindFile, LPWIN32_FIND_DATAW lpFindFileData);
WIN32_API BOOL   WINAPI FindClose(HANDLE hFindFile);
WIN32_API SIZE_T WINAPI VirtualQuery(LPCVOID lpAddress, PMEMORY_BASIC_INFORMATION lpBuffer, SIZE_T dwLength);
