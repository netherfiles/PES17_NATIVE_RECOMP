// ============================================================================
// win32_file_stubs.cpp - Tradução de ponteiros guest <-> host
//
// O runtime recompilado guarda endereços de 32 bits, enquanto a camada Win32
// recebe ponteiros do host. Estas funções aplicam o deslocamento configurado
// por BindWin32Memory() para que buffers e strings na memória do guest sejam
// acessíveis pelas funções Win32.
// ============================================================================
#include "win32_types.h"

#include <cstdint>

namespace {

std::uintptr_t g_hostBase = 0;    // host = g_hostBase + guest
std::uint32_t  g_guestLo = 0;
std::uint64_t  g_guestHi = 0;
bool           g_mapped = false;

bool InGuestRange(std::uint32_t address) {
    return g_mapped &&
        static_cast<std::uint64_t>(address) >= g_guestLo &&
        static_cast<std::uint64_t>(address) < g_guestHi;
}

extern "C" bool Win32_InGuestRange(std::uint32_t address) { return InGuestRange(address); }

} // namespace

extern "C" void Win32_ConfigureGuestMemory(
    void* host_base,
    std::uint32_t guest_lo,
    std::uint64_t guest_hi) {

    g_hostBase = reinterpret_cast<std::uintptr_t>(host_base);
    g_guestLo = guest_lo;
    g_guestHi = guest_hi;
    g_mapped = guest_hi > guest_lo;
    Win32_Log("Win32 guest memory: host base %p, guest 0x%x..0x%llx",
              host_base, guest_lo, static_cast<unsigned long long>(guest_hi));
}

// Contrato: g_hostBase e o ponteiro HOST do primeiro byte da janela guest
// (guest_lo). host = g_hostBase + (guest - guest_lo).
extern "C" void* Win32_GuestToHost(std::uint32_t guestAddress) {
    if (guestAddress == 0) return nullptr;
    if (!InGuestRange(guestAddress))
        return reinterpret_cast<void*>(static_cast<std::uintptr_t>(guestAddress));
    return reinterpret_cast<void*>(g_hostBase + (guestAddress - g_guestLo));
}

extern "C" std::uint32_t Win32_HostToGuest(const void* hostPointer) {
    const std::uintptr_t host = reinterpret_cast<std::uintptr_t>(hostPointer);
    if (!host) return 0;
    if (g_mapped && host >= g_hostBase && host - g_hostBase < (g_guestHi - g_guestLo))
        return static_cast<std::uint32_t>(g_guestLo + (host - g_hostBase));
    return static_cast<std::uint32_t>(host);
}
// ============================================================================
// Extensões: tradução de caminhos, arquivos, sincronização, heap, strings, processo
// ============================================================================
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <thread>
#include <unistd.h>
#include <pthread.h>
#include <vector>

namespace {
struct Mount { std::string winPrefix; std::string androidDir; };
std::mutex g_pathMutex;
std::string g_androidRoot;
std::vector<Mount> g_mounts;
const std::string kDefaultWinRoot = "C:\\Games\\PES2017";

std::string ToLower(std::string s) { for (char& c: s) c = (char)tolower((unsigned char)c); return s; }

std::string NormalizeWinPath(const std::string& in) {
    std::string s = in;
    if (s.rfind("\\\\?\\UNC\\", 0) == 0) s = "\\\\" + s.substr(8);
    else if (s.rfind("\\\\?\\", 0) == 0) s = s.substr(4);
    for (char& c : s) if (c == '/') c = '\\';
    std::vector<std::string> segs;
    std::string cur;
    for (char c : s) {
        if (c == '\\') { segs.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    if (!cur.empty() || (!s.empty() && s.back() == '\\')) segs.push_back(cur);
    bool hasDrive = (!segs.empty() && segs[0].size() >= 2 && segs[0][1] == ':');
    std::vector<std::string> out;
    if (hasDrive) out.push_back(segs[0]);
    for (size_t i = hasDrive ? 1 : 0; i < segs.size(); ++i) {
        const std::string& seg = segs[i];
        if (seg.empty() || seg == ".") continue;
        if (seg == "..") {
            if (out.size() > (hasDrive ? 1 : 0)) out.pop_back();
        } else out.push_back(seg);
    }
    std::string r;
    for (size_t i = 0; i < out.size(); ++i) {
        if (i) r += "\\";
        r += out[i];
    }
    if (s.size() > 1 && s.back() == '\\' && !r.empty() && r.back() != '\\') r += "\\";
    return r;
}

bool StartsWithCI(const std::string& s, const std::string& prefix) {
    if (s.size() < prefix.size()) return false;
    return ToLower(s.substr(0, prefix.size())) == ToLower(prefix);
}
}

extern "C" void Win32_SetAndroidRoot(const char* absDir) {
    std::lock_guard<std::mutex> lk(g_pathMutex);
    g_androidRoot = absDir ? absDir : "";
}

extern "C" void Win32_AddPathMount(const char* winPrefix, const char* androidDir) {
    std::lock_guard<std::mutex> lk(g_pathMutex);
    Mount m; m.winPrefix = winPrefix ? winPrefix : ""; m.androidDir = androidDir ? androidDir : "";
    if (!m.winPrefix.empty() && m.winPrefix.back() != '\\') m.winPrefix += "\\";
    g_mounts.push_back(m);
}

extern "C" bool Win32_TranslatePath(const char* winPath, char* out, size_t outSize) {
    if (!winPath || !out || outSize == 0) return false;
    std::lock_guard<std::mutex> lk(g_pathMutex);
    std::string norm = NormalizeWinPath(winPath);
    std::string result;
    bool hasDrive = (norm.size() >= 2 && norm[1] == ':');
    std::string drive;
    if (hasDrive) drive = std::string(1, (char)tolower((unsigned char)norm[0]));

    std::string rootPrefix = kDefaultWinRoot + "\\";
    if (StartsWithCI(norm, rootPrefix) || ToLower(norm) == ToLower(kDefaultWinRoot)) {
        std::string rel;
        if (ToLower(norm) == ToLower(kDefaultWinRoot)) rel = "";
        else rel = norm.substr(rootPrefix.size());
        std::string r = g_androidRoot;
        if (!rel.empty()) {
            std::string rr = rel;
            for (char& c : rr) if (c == '\\') c = '/';
            if (!r.empty() && r.back() != '/' && !rr.empty()) r += "/";
            r += rr;
        }
        result = r;
    } else if (hasDrive) {
        bool mounted = false;
        for (const auto& m : g_mounts) {
            std::string mp = m.winPrefix;
            // Accept the mount root without its trailing backslash (e.g. C:\\Games).
            if (!mp.empty() && mp.back() == '\\' && norm.size() + 1 == mp.size() &&
                StartsWithCI(norm, mp.substr(0, mp.size() - 1))) {
                result = m.androidDir;
                mounted = true;
                break;
            }
            if (StartsWithCI(norm, mp)) {
                std::string rel = norm.substr(mp.size());
                std::string r = m.androidDir;
                std::string rr = rel;
                for (char& c : rr) if (c == '\\') c = '/';
                if (!r.empty() && r.back() != '/' && !rr.empty()) r += "/";
                r += rr;
                result = r;
                mounted = true;
                break;
            }
        }
        if (!mounted) {
            std::string rest = norm;
            if (rest.size() >= 2 && rest[1] == ':') {
                rest = rest.substr(2);
                if (!rest.empty() && rest[0] == '\\') rest = rest.substr(1);
            }
            std::string rr = rest;
            for (char& c : rr) if (c == '\\') c = '/';
            std::string r = g_androidRoot;
            if (!r.empty() && r.back() != '/') r += "/";
            r += "_winfs/" + drive;
            if (!rr.empty()) { r += "/"; r += rr; }
            result = r;
        }
    } else {
        std::string rr = norm;
        for (char& c : rr) if (c == '\\') c = '/';
        std::string r = g_androidRoot;
        if (!rr.empty()) {
            if (!r.empty() && r.back() != '/') r += "/";
            r += rr;
        }
        result = r;
    }

    if (result.size() + 1 > outSize) return false;
    std::memcpy(out, result.c_str(), result.size() + 1);
    return true;
}

// Handle table for files
namespace {
struct FileObj { int fd = -1; std::string hostPath; DWORD access = 0; bool isDir = false; };
std::mutex g_fileMutex;
std::map<uint32_t, FileObj> g_files;
std::atomic<uint32_t> g_nextHandle{0x100};

uint32_t AllocHandle() {
    uint32_t h = g_nextHandle.fetch_add(4);
    while (g_files.count(h)) h = g_nextHandle.fetch_add(4);
    return h;
}
FileObj* GetFile(uint32_t h) {
    auto it = g_files.find(h);
    if (it == g_files.end()) return nullptr;
    return &it->second;
}
}

static int OpenMode(DWORD access, DWORD disp, DWORD /*flags*/) {
    int mode = 0;
    bool r = (access & GENERIC_READ) != 0;
    bool w = (access & GENERIC_WRITE) != 0;
    if (r && w) mode |= O_RDWR;
    else if (w) mode |= O_WRONLY;
    else mode |= O_RDONLY;
    if (disp == CREATE_NEW) mode |= O_CREAT | O_EXCL;
    else if (disp == CREATE_ALWAYS) mode |= O_CREAT | O_TRUNC;
    else if (disp == OPEN_ALWAYS) mode |= O_CREAT;
    else if (disp == TRUNCATE_EXISTING) mode |= O_TRUNC;
    return mode;
}

// ---- File APIs ----
extern "C" HANDLE WINAPI CreateFileA(LPCSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile) {
    (void)dwShareMode; (void)lpSecurityAttributes; (void)hTemplateFile;
    if (!lpFileName) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_HANDLE_VALUE; }
    char buf[8192];
    if (!Win32_TranslatePath(lpFileName, buf, sizeof(buf))) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_HANDLE_VALUE; }
    std::string hostPath = buf;

    struct stat st;
    bool exists = (stat(hostPath.c_str(), &st) == 0);

    if (dwCreationDisposition < 1 || dwCreationDisposition > 5) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_HANDLE_VALUE; }
    if (dwCreationDisposition == CREATE_NEW && exists) { SetLastError(ERROR_FILE_EXISTS); return INVALID_HANDLE_VALUE; }
    if ((dwCreationDisposition == OPEN_EXISTING || dwCreationDisposition == TRUNCATE_EXISTING) && !exists) {
        std::string parent = hostPath;
        size_t slash = parent.find_last_of("/\\");
        if (slash != std::string::npos) parent = parent.substr(0, slash);
        struct stat pst;
        if (stat(parent.c_str(), &pst) != 0) SetLastError(ERROR_PATH_NOT_FOUND);
        else SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    if (exists && S_ISDIR(st.st_mode)) {
        if (!(dwFlagsAndAttributes & FILE_FLAG_BACKUP_SEMANTICS)) {
            SetLastError(ERROR_ACCESS_DENIED); return INVALID_HANDLE_VALUE;
        }
    }
    if (dwCreationDisposition == TRUNCATE_EXISTING && exists) {
        if (!(dwDesiredAccess & GENERIC_WRITE)) { SetLastError(ERROR_ACCESS_DENIED); return INVALID_HANDLE_VALUE; }
    }

    int mode = OpenMode(dwDesiredAccess, dwCreationDisposition, dwFlagsAndAttributes);
    int fd = open(hostPath.c_str(), mode, 0644);
    if (fd < 0) {
        if (errno == EEXIST) SetLastError(ERROR_FILE_EXISTS);
        else if (errno == ENOENT) SetLastError(ERROR_FILE_NOT_FOUND);
        else if (errno == EACCES) SetLastError(ERROR_ACCESS_DENIED);
        else if (errno == ENOTDIR || errno == EISDIR) SetLastError(ERROR_PATH_NOT_FOUND);
        else SetLastError(ERROR_INVALID_DATA);
        return INVALID_HANDLE_VALUE;
    }

    if (exists && (dwCreationDisposition == CREATE_ALWAYS || dwCreationDisposition == OPEN_ALWAYS)) {
        SetLastError(ERROR_ALREADY_EXISTS);
    } else {
        SetLastError(ERROR_SUCCESS);
    }
    if (dwCreationDisposition == OPEN_ALWAYS && !exists) SetLastError(ERROR_SUCCESS);

    FileObj fo; fo.fd = fd; fo.hostPath = hostPath; fo.access = dwDesiredAccess;
    struct stat st2; if (stat(hostPath.c_str(), &st2)==0) fo.isDir = S_ISDIR(st2.st_mode);

    uint32_t h = AllocHandle();
    {
        std::lock_guard<std::mutex> lk(g_fileMutex);
        g_files[h] = fo;
    }
    return (HANDLE)(uintptr_t)h;
}

extern "C" HANDLE WINAPI CreateFileW(LPCWSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile) {
    if (!lpFileName) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_HANDLE_VALUE; }
    std::string narrow;
    for (const WCHAR* p = lpFileName; *p; ++p) {
        if (*p < 0x80) narrow.push_back((char)*p);
        else {
            uint32_t cp = *p;
            if (cp < 0x800) { narrow.push_back((char)(0xC0 | (cp>>6))); narrow.push_back((char)(0x80 | (cp&0x3F))); }
            else { narrow.push_back((char)(0xE0 | (cp>>12))); narrow.push_back((char)(0x80 | ((cp>>6)&0x3F))); narrow.push_back((char)(0x80 | (cp&0x3F))); }
        }
    }
    return CreateFileA(narrow.c_str(), dwDesiredAccess, dwShareMode, lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
}

extern "C" BOOL WINAPI ReadFile(HANDLE hFile, LPVOID lpBuffer, DWORD nNumberOfBytesToRead, LPDWORD lpNumberOfBytesRead, LPOVERLAPPED lpOverlapped) {
    if (lpNumberOfBytesRead) *lpNumberOfBytesRead = 0;
    uint32_t hi = (uint32_t)(uintptr_t)hFile;
    FileObj* f = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_fileMutex);
        f = GetFile(hi);
    }
    if (!f) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (!(f->access & GENERIC_READ)) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    if (nNumberOfBytesToRead == 0) { SetLastError(ERROR_SUCCESS); return TRUE; }
    void* hostBuf = lpBuffer;

    if (lpOverlapped) {
        unsigned long long off = ((unsigned long long)lpOverlapped->OffsetHigh << 32) | lpOverlapped->Offset;
        ssize_t n = pread(f->fd, hostBuf, nNumberOfBytesToRead, (off_t)off);
        if (n < 0) { SetLastError(ERROR_INVALID_DATA); return FALSE; }
        if (lpNumberOfBytesRead) *lpNumberOfBytesRead = (DWORD)n;
        lpOverlapped->InternalHigh = (DWORD)n;
        lpOverlapped->Internal = 0;
        SetLastError(ERROR_SUCCESS);
        return TRUE;
    }
    ssize_t n = read(f->fd, hostBuf, nNumberOfBytesToRead);
    if (n < 0) { SetLastError(ERROR_INVALID_DATA); return FALSE; }
    if (lpNumberOfBytesRead) *lpNumberOfBytesRead = (DWORD)n;
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

extern "C" BOOL WINAPI WriteFile(HANDLE hFile, LPCVOID lpBuffer, DWORD nNumberOfBytesToWrite, LPDWORD lpNumberOfBytesWritten, LPOVERLAPPED lpOverlapped) {
    if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = 0;
    uint32_t hi = (uint32_t)(uintptr_t)hFile;
    FileObj* f = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_fileMutex);
        f = GetFile(hi);
    }
    if (!f) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (!(f->access & GENERIC_WRITE)) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    if (nNumberOfBytesToWrite == 0) { if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = 0; return TRUE; }
    const void* hostBuf = lpBuffer;

    if (lpOverlapped) {
        unsigned long long off = ((unsigned long long)lpOverlapped->OffsetHigh << 32) | lpOverlapped->Offset;
        ssize_t n = pwrite(f->fd, hostBuf, nNumberOfBytesToWrite, (off_t)off);
        if (n < 0) { SetLastError(ERROR_INVALID_DATA); return FALSE; }
        if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = (DWORD)n;
        return TRUE;
    }
    ssize_t n = write(f->fd, hostBuf, nNumberOfBytesToWrite);
    if (n < 0) { SetLastError(ERROR_INVALID_DATA); return FALSE; }
    if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = (DWORD)n;
    return TRUE;
}

extern "C" DWORD WINAPI SetFilePointer(HANDLE hFile, LONG lDistanceToMove, PLONG lpDistanceToMoveHigh, DWORD dwMoveMethod) {
    uint32_t hi = (uint32_t)(uintptr_t)hFile;
    FileObj* f = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_fileMutex);
        f = GetFile(hi);
    }
    if (!f) { SetLastError(ERROR_INVALID_HANDLE); return INVALID_SET_FILE_POINTER; }
    off_t base = 0;
    if (dwMoveMethod == FILE_BEGIN) base = 0;
    else if (dwMoveMethod == FILE_CURRENT) { off_t c = lseek(f->fd, 0, SEEK_CUR); if (c < 0) c = 0; base = c; }
    else if (dwMoveMethod == FILE_END) { struct stat st; if (fstat(f->fd,&st)!=0) { SetLastError(ERROR_INVALID_DATA); return INVALID_SET_FILE_POINTER; } base = st.st_size; }
    else { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_SET_FILE_POINTER; }

    long long dist = lDistanceToMove;
    if (lpDistanceToMoveHigh) dist += ((long long)*lpDistanceToMoveHigh) << 32;
    long long newPos = base + dist;
    if (newPos < 0) { SetLastError(131); return INVALID_SET_FILE_POINTER; }
    off_t r = lseek(f->fd, (off_t)newPos, SEEK_SET);
    if (r < 0) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_SET_FILE_POINTER; }
    if (lpDistanceToMoveHigh) *lpDistanceToMoveHigh = (LONG)((unsigned long long)newPos >> 32);
    SetLastError(ERROR_SUCCESS);
    return (DWORD)(newPos & 0xFFFFFFFFu);
}

extern "C" BOOL WINAPI SetFilePointerEx(HANDLE hFile, LARGE_INTEGER liDistanceToMove, PLARGE_INTEGER lpNewFilePointer, DWORD dwMoveMethod) {
    LONG high = liDistanceToMove.HighPart;
    DWORD low = SetFilePointer(hFile, liDistanceToMove.LowPart, &high, dwMoveMethod);
    if (lpNewFilePointer) { lpNewFilePointer->LowPart = low; lpNewFilePointer->HighPart = high; }
    return TRUE;
}

extern "C" DWORD WINAPI GetFileSize(HANDLE hFile, LPDWORD lpFileSizeHigh) {
    uint32_t hi = (uint32_t)(uintptr_t)hFile;
    FileObj* f = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_fileMutex);
        f = GetFile(hi);
    }
    if (!f) { SetLastError(ERROR_INVALID_HANDLE); return INVALID_FILE_SIZE; }
    struct stat st;
    if (fstat(f->fd, &st) != 0) { SetLastError(ERROR_INVALID_DATA); return INVALID_FILE_SIZE; }
    if (lpFileSizeHigh) *lpFileSizeHigh = (DWORD)((unsigned long long)st.st_size >> 32);
    SetLastError(ERROR_SUCCESS);
    return (DWORD)(st.st_size & 0xFFFFFFFFu);
}

extern "C" BOOL WINAPI GetFileSizeEx(HANDLE hFile, PLARGE_INTEGER lpFileSize) {
    if (!lpFileSize) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    DWORD high = 0;
    DWORD low = GetFileSize(hFile, &high);
    lpFileSize->LowPart = low;
    lpFileSize->HighPart = (LONG)high;
    if (low == INVALID_FILE_SIZE && GetLastError() != ERROR_SUCCESS) return FALSE;
    return TRUE;
}

extern "C" DWORD WINAPI GetFileAttributesA(LPCSTR lpFileName) {
    if (!lpFileName) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_FILE_ATTRIBUTES; }
    char buf[8192];
    if (!Win32_TranslatePath(lpFileName, buf, sizeof(buf))) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_FILE_ATTRIBUTES; }
    struct stat st;
    if (stat(buf, &st) != 0) {
        if (errno == ENOENT) SetLastError(ERROR_FILE_NOT_FOUND);
        else if (errno == ENOTDIR) SetLastError(ERROR_PATH_NOT_FOUND);
        else SetLastError(ERROR_INVALID_DATA);
        return INVALID_FILE_ATTRIBUTES;
    }
    DWORD attr = 0;
    if (S_ISDIR(st.st_mode)) attr |= FILE_ATTRIBUTE_DIRECTORY;
    else attr |= FILE_ATTRIBUTE_NORMAL;
    if (!(st.st_mode & S_IWUSR)) attr |= FILE_ATTRIBUTE_READONLY;
    SetLastError(ERROR_SUCCESS);
    return attr;
}

extern "C" DWORD WINAPI GetFileAttributesW(LPCWSTR lpFileName) {
    if (!lpFileName) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_FILE_ATTRIBUTES; }
    std::string narrow;
    for (const WCHAR* p = lpFileName; *p; ++p) narrow.push_back((char)(*p < 0x80 ? *p : '?'));
    return GetFileAttributesA(narrow.c_str());
}

extern "C" BOOL WINAPI CreateDirectoryA(LPCSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes) {
    (void)lpSecurityAttributes;
    if (!lpPathName) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    char buf[8192];
    if (!Win32_TranslatePath(lpPathName, buf, sizeof(buf))) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (mkdir(buf, 0755) == 0) { SetLastError(ERROR_SUCCESS); return TRUE; }
    if (errno == EEXIST) { SetLastError(ERROR_ALREADY_EXISTS); return FALSE; }
    if (errno == ENOENT) { SetLastError(ERROR_PATH_NOT_FOUND); return FALSE; }
    SetLastError(ERROR_INVALID_DATA);
    return FALSE;
}

extern "C" BOOL WINAPI CreateDirectoryW(LPCWSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes) {
    if (!lpPathName) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    std::string narrow;
    for (const WCHAR* p = lpPathName; *p; ++p) narrow.push_back((char)(*p < 0x80 ? *p : '?'));
    return CreateDirectoryA(narrow.c_str(), lpSecurityAttributes);
}

extern "C" BOOL WINAPI DeleteFileA(LPCSTR lpFileName) {
    if (!lpFileName) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    char buf[8192];
    if (!Win32_TranslatePath(lpFileName, buf, sizeof(buf))) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (unlink(buf) == 0) { SetLastError(ERROR_SUCCESS); return TRUE; }
    if (errno == ENOENT) SetLastError(ERROR_FILE_NOT_FOUND);
    else if (errno == EISDIR) SetLastError(ERROR_ACCESS_DENIED);
    else SetLastError(ERROR_INVALID_DATA);
    return FALSE;
}

extern "C" BOOL WINAPI DeleteFileW(LPCWSTR lpFileName) {
    if (!lpFileName) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    std::string narrow;
    for (const WCHAR* p = lpFileName; *p; ++p) narrow.push_back((char)(*p < 0x80 ? *p : '?'));
    return DeleteFileA(narrow.c_str());
}

extern "C" BOOL WINAPI RemoveDirectoryA(LPCSTR lpPathName) {
    if (!lpPathName) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    char buf[8192];
    if (!Win32_TranslatePath(lpPathName, buf, sizeof(buf))) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (rmdir(buf) == 0) { SetLastError(ERROR_SUCCESS); return TRUE; }
    if (errno == ENOENT) SetLastError(ERROR_PATH_NOT_FOUND);
    else if (errno == ENOTEMPTY) SetLastError(ERROR_ACCESS_DENIED);
    else SetLastError(ERROR_INVALID_DATA);
    return FALSE;
}

extern "C" BOOL WINAPI RemoveDirectoryW(LPCWSTR lpPathName) {
    if (!lpPathName) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    std::string narrow;
    for (const WCHAR* p = lpPathName; *p; ++p) narrow.push_back((char)(*p < 0x80 ? *p : '?'));
    return RemoveDirectoryA(narrow.c_str());
}

extern "C" BOOL WINAPI MoveFileA(LPCSTR lpExistingFileName, LPCSTR lpNewFileName) {
    if (!lpExistingFileName || !lpNewFileName) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    char b1[8192], b2[8192];
    if (!Win32_TranslatePath(lpExistingFileName, b1, sizeof(b1)) || !Win32_TranslatePath(lpNewFileName, b2, sizeof(b2))) {
        SetLastError(ERROR_INVALID_PARAMETER); return FALSE;
    }
    if (rename(b1, b2) == 0) { SetLastError(ERROR_SUCCESS); return TRUE; }
    if (errno == ENOENT) SetLastError(ERROR_FILE_NOT_FOUND);
    else if (errno == EEXIST) SetLastError(ERROR_FILE_EXISTS);
    else SetLastError(ERROR_INVALID_DATA);
    return FALSE;
}

extern "C" BOOL WINAPI MoveFileW(LPCWSTR lpExistingFileName, LPCWSTR lpNewFileName) {
    std::string a, b;
    if (lpExistingFileName) for (const WCHAR* p = lpExistingFileName; *p; ++p) a.push_back((char)(*p < 0x80 ? *p : '?'));
    if (lpNewFileName) for (const WCHAR* p = lpNewFileName; *p; ++p) b.push_back((char)(*p < 0x80 ? *p : '?'));
    return MoveFileA(a.c_str(), b.c_str());
}

extern "C" BOOL WINAPI MoveFileExW(LPCWSTR lpExistingFileName, LPCWSTR lpNewFileName, DWORD dwFlags) {
    (void)dwFlags;
    return MoveFileW(lpExistingFileName, lpNewFileName);
}

extern "C" BOOL WINAPI FlushFileBuffers(HANDLE hFile) {
    uint32_t hi = (uint32_t)(uintptr_t)hFile;
    FileObj* f = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_fileMutex);
        f = GetFile(hi);
    }
    if (!f) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (fsync(f->fd) == 0) { SetLastError(ERROR_SUCCESS); return TRUE; }
    SetLastError(ERROR_INVALID_DATA);
    return FALSE;
}

extern "C" BOOL WINAPI SetEndOfFile(HANDLE hFile) {
    uint32_t hi = (uint32_t)(uintptr_t)hFile;
    FileObj* f = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_fileMutex);
        f = GetFile(hi);
    }
    if (!f) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    off_t pos = lseek(f->fd, 0, SEEK_CUR);
    if (pos < 0) { SetLastError(ERROR_INVALID_DATA); return FALSE; }
    if (ftruncate(f->fd, pos) == 0) { SetLastError(ERROR_SUCCESS); return TRUE; }
    SetLastError(ERROR_INVALID_DATA);
    return FALSE;
}

extern "C" HANDLE WINAPI GetStdHandle(DWORD nStdHandle) {
    return (HANDLE)(intptr_t)(int)nStdHandle;
}

// ---- Sync object storage ----
namespace {
struct EventObj { bool manual = false; bool signaled = false; std::mutex m; std::condition_variable cv; };
struct MutexObj { std::recursive_mutex m; bool owned = false; std::thread::id owner; };
struct SemObj { int count = 0; int maxc = 0; std::mutex m; std::condition_variable cv; };

std::mutex g_syncMutex;
std::map<uint32_t, EventObj*> g_events;
std::map<uint32_t, MutexObj*> g_mutexes;
std::map<uint32_t, SemObj*> g_sems;

uint32_t AllocSyncHandle() {
    uint32_t h = g_nextHandle.fetch_add(4);
    while (g_files.count(h) || g_events.count(h) || g_mutexes.count(h) || g_sems.count(h)) h = g_nextHandle.fetch_add(4);
    return h;
}
}

// Critical sections
namespace {
std::map<void*, std::recursive_mutex*> g_cs;
std::mutex g_csMutex;
}

extern "C" VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION lpCriticalSection) {
    if (!lpCriticalSection) return;
    std::lock_guard<std::mutex> lk(g_csMutex);
    if (g_cs.count(lpCriticalSection) == 0) g_cs[lpCriticalSection] = new std::recursive_mutex();
    lpCriticalSection->LockCount = 0;
    lpCriticalSection->RecursionCount = 0;
    lpCriticalSection->OwningThread = nullptr;
    lpCriticalSection->SpinCount = 0;
}

extern "C" BOOL WINAPI InitializeCriticalSectionAndSpinCount(LPCRITICAL_SECTION lpCriticalSection, DWORD dwSpinCount) {
    InitializeCriticalSection(lpCriticalSection);
    if (lpCriticalSection) lpCriticalSection->SpinCount = dwSpinCount;
    return TRUE;
}

extern "C" VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION lpCriticalSection) {
    if (!lpCriticalSection) return;
    std::recursive_mutex* m = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_csMutex);
        auto it = g_cs.find(lpCriticalSection);
        if (it == g_cs.end()) { g_cs[lpCriticalSection] = new std::recursive_mutex(); }
        m = g_cs[lpCriticalSection];
    }
    m->lock();
    lpCriticalSection->RecursionCount++;
    lpCriticalSection->OwningThread = (HANDLE)(uintptr_t)std::hash<std::thread::id>{}(std::this_thread::get_id());
}

extern "C" VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION lpCriticalSection) {
    if (!lpCriticalSection) return;
    std::recursive_mutex* m = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_csMutex);
        auto it = g_cs.find(lpCriticalSection);
        if (it == g_cs.end()) return;
        m = it->second;
    }
    if (lpCriticalSection->RecursionCount > 0) lpCriticalSection->RecursionCount--;
    m->unlock();
}

extern "C" BOOL WINAPI TryEnterCriticalSection(LPCRITICAL_SECTION lpCriticalSection) {
    if (!lpCriticalSection) return FALSE;
    std::recursive_mutex* m = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_csMutex);
        auto it = g_cs.find(lpCriticalSection);
        if (it == g_cs.end()) { g_cs[lpCriticalSection] = new std::recursive_mutex(); }
        m = g_cs[lpCriticalSection];
    }
    if (m->try_lock()) {
        lpCriticalSection->RecursionCount++;
        return TRUE;
    }
    return FALSE;
}

extern "C" VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION lpCriticalSection) {
    if (!lpCriticalSection) return;
    std::lock_guard<std::mutex> lk(g_csMutex);
    auto it = g_cs.find(lpCriticalSection);
    if (it != g_cs.end()) { delete it->second; g_cs.erase(it); }
}

extern "C" HANDLE WINAPI CreateEventA(LPSECURITY_ATTRIBUTES lpEventAttributes, BOOL bManualReset, BOOL bInitialState, LPCSTR lpName) {
    (void)lpEventAttributes; (void)lpName;
    EventObj* e = new EventObj();
    e->manual = (bManualReset != 0);
    e->signaled = (bInitialState != 0);
    uint32_t h = AllocSyncHandle();
    std::lock_guard<std::mutex> lk(g_syncMutex);
    g_events[h] = e;
    return (HANDLE)(uintptr_t)h;
}

extern "C" HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES lpEventAttributes, BOOL bManualReset, BOOL bInitialState, LPCWSTR lpName) {
    (void)lpName;
    return CreateEventA(lpEventAttributes, bManualReset, bInitialState, nullptr);
}

extern "C" BOOL WINAPI SetEvent(HANDLE hEvent) {
    uint32_t hi = (uint32_t)(uintptr_t)hEvent;
    EventObj* e = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_syncMutex);
        auto it = g_events.find(hi);
        if (it == g_events.end()) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
        e = it->second;
    }
    std::lock_guard<std::mutex> lk(e->m);
    e->signaled = true;
    if (e->manual) e->cv.notify_all();
    else e->cv.notify_one();
    return TRUE;
}

extern "C" BOOL WINAPI ResetEvent(HANDLE hEvent) {
    uint32_t hi = (uint32_t)(uintptr_t)hEvent;
    EventObj* e = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_syncMutex);
        auto it = g_events.find(hi);
        if (it == g_events.end()) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
        e = it->second;
    }
    std::lock_guard<std::mutex> lk(e->m);
    e->signaled = false;
    return TRUE;
}

extern "C" HANDLE WINAPI CreateMutexA(LPSECURITY_ATTRIBUTES lpMutexAttributes, BOOL bInitialOwner, LPCSTR lpName) {
    (void)lpMutexAttributes; (void)lpName;
    MutexObj* m = new MutexObj();
    if (bInitialOwner) { m->m.lock(); m->owned = true; m->owner = std::this_thread::get_id(); }
    uint32_t h = AllocSyncHandle();
    std::lock_guard<std::mutex> lk(g_syncMutex);
    g_mutexes[h] = m;
    return (HANDLE)(uintptr_t)h;
}

extern "C" HANDLE WINAPI CreateMutexW(LPSECURITY_ATTRIBUTES lpMutexAttributes, BOOL bInitialOwner, LPCWSTR lpName) {
    (void)lpName;
    return CreateMutexA(lpMutexAttributes, bInitialOwner, nullptr);
}

extern "C" BOOL WINAPI ReleaseMutex(HANDLE hMutex) {
    uint32_t hi = (uint32_t)(uintptr_t)hMutex;
    MutexObj* m = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_syncMutex);
        auto it = g_mutexes.find(hi);
        if (it == g_mutexes.end()) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
        m = it->second;
    }
    if (m->owner != std::this_thread::get_id()) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    m->owned = false;
    m->m.unlock();
    return TRUE;
}

extern "C" HANDLE WINAPI CreateSemaphoreA(LPSECURITY_ATTRIBUTES lpSemaphoreAttributes, LONG lInitialCount, LONG lMaximumCount, LPCSTR lpName) {
    (void)lpSemaphoreAttributes; (void)lpName;
    if (lInitialCount < 0 || lMaximumCount <= 0 || lInitialCount > lMaximumCount) {
        SetLastError(ERROR_INVALID_PARAMETER); return nullptr;
    }
    SemObj* s = new SemObj();
    s->count = (int)lInitialCount;
    s->maxc = (int)lMaximumCount;
    uint32_t h = AllocSyncHandle();
    std::lock_guard<std::mutex> lk(g_syncMutex);
    g_sems[h] = s;
    return (HANDLE)(uintptr_t)h;
}

extern "C" HANDLE WINAPI CreateSemaphoreW(LPSECURITY_ATTRIBUTES lpSemaphoreAttributes, LONG lInitialCount, LONG lMaximumCount, LPCWSTR lpName) {
    (void)lpName;
    return CreateSemaphoreA(lpSemaphoreAttributes, lInitialCount, lMaximumCount, nullptr);
}

extern "C" BOOL WINAPI ReleaseSemaphore(HANDLE hSemaphore, LONG lReleaseCount, LPLONG lpPreviousCount) {
    uint32_t hi = (uint32_t)(uintptr_t)hSemaphore;
    SemObj* s = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_syncMutex);
        auto it = g_sems.find(hi);
        if (it == g_sems.end()) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
        s = it->second;
    }
    std::lock_guard<std::mutex> lk(s->m);
    if (lpPreviousCount) *lpPreviousCount = s->count;
    if (s->count + (int)lReleaseCount > s->maxc) { SetLastError(ERROR_INVALID_DATA); return FALSE; }
    s->count += (int)lReleaseCount;
    s->cv.notify_all();
    return TRUE;
}

extern "C" DWORD WINAPI WaitForSingleObject(HANDLE hHandle, DWORD dwMilliseconds) {
    uint32_t hi = (uint32_t)(uintptr_t)hHandle;
    // event
    {
        std::lock_guard<std::mutex> lk(g_syncMutex);
        auto it = g_events.find(hi);
        if (it != g_events.end()) {
            EventObj* e = it->second;
            std::unique_lock<std::mutex> ulk(e->m);
            auto pred = [&](){ return e->signaled; };
            if (dwMilliseconds == INFINITE) {
                e->cv.wait(ulk, pred);
            } else {
                if (!e->cv.wait_for(ulk, std::chrono::milliseconds(dwMilliseconds), pred)) {
                    return WAIT_TIMEOUT;
                }
            }
            if (!e->manual) e->signaled = false;
            return WAIT_OBJECT_0;
        }
    }
    // mutex
    {
        std::lock_guard<std::mutex> lk(g_syncMutex);
        auto it = g_mutexes.find(hi);
        if (it != g_mutexes.end()) {
            MutexObj* m = it->second;
            if (dwMilliseconds == 0) {
                if (m->m.try_lock()) { m->owned = true; m->owner = std::this_thread::get_id(); return WAIT_OBJECT_0; }
                return WAIT_TIMEOUT;
            }
            auto start = std::chrono::steady_clock::now();
            while (true) {
                if (m->m.try_lock()) { m->owned = true; m->owner = std::this_thread::get_id(); return WAIT_OBJECT_0; }
                if (dwMilliseconds != INFINITE) {
                    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
                    if ((DWORD)elapsed >= dwMilliseconds) return WAIT_TIMEOUT;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
    }
    // semaphore
    {
        std::lock_guard<std::mutex> lk(g_syncMutex);
        auto it = g_sems.find(hi);
        if (it != g_sems.end()) {
            SemObj* s = it->second;
            std::unique_lock<std::mutex> ulk(s->m);
            auto pred = [&](){ return s->count > 0; };
            if (dwMilliseconds == INFINITE) s->cv.wait(ulk, pred);
            else if (!s->cv.wait_for(ulk, std::chrono::milliseconds(dwMilliseconds), pred)) return WAIT_TIMEOUT;
            if (s->count > 0) { s->count--; return WAIT_OBJECT_0; }
            return WAIT_TIMEOUT;
        }
    }
    SetLastError(ERROR_INVALID_HANDLE);
    return WAIT_FAILED;
}

extern "C" DWORD WINAPI WaitForMultipleObjects(DWORD nCount, const HANDLE* lpHandles, BOOL bWaitAll, DWORD dwMilliseconds) {
    if (nCount == 0 || !lpHandles) { SetLastError(ERROR_INVALID_PARAMETER); return WAIT_FAILED; }
    if (nCount == 1) return WaitForSingleObject(lpHandles[0], dwMilliseconds);
    auto start = std::chrono::steady_clock::now();
    for (;;) {
        bool allReady = true;
        DWORD readyIndex = (DWORD)-1;
        for (DWORD i = 0; i < nCount; ++i) {
            DWORD r = WaitForSingleObject(lpHandles[i], 0);
            if (r == WAIT_OBJECT_0) {
                if (readyIndex == (DWORD)-1) readyIndex = i;
            } else {
                allReady = false;
            }
        }
        if (bWaitAll && allReady) return WAIT_OBJECT_0;
        if (!bWaitAll && readyIndex != (DWORD)-1) return WAIT_OBJECT_0 + readyIndex;
        if (dwMilliseconds != INFINITE) {
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
            if ((DWORD)elapsed >= dwMilliseconds) return WAIT_TIMEOUT;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

extern "C" BOOL WINAPI CreatePipe(PHANDLE hReadPipe, PHANDLE hWritePipe, LPSECURITY_ATTRIBUTES lpPipeAttributes, DWORD nSize) {
    (void)lpPipeAttributes; (void)nSize;
    if (!hReadPipe || !hWritePipe) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    int fds[2];
    if (pipe(fds) != 0) { SetLastError(ERROR_INVALID_DATA); return FALSE; }
    FileObj fr, fw;
    fr.fd = fds[0]; fr.access = GENERIC_READ;
    fw.fd = fds[1]; fw.access = GENERIC_WRITE;
    uint32_t hr = AllocSyncHandle();
    uint32_t hw = AllocSyncHandle();
    {
        std::lock_guard<std::mutex> lk(g_fileMutex);
        g_files[hr] = fr;
        g_files[hw] = fw;
    }
    *hReadPipe = (HANDLE)(uintptr_t)hr;
    *hWritePipe = (HANDLE)(uintptr_t)hw;
    return TRUE;
}

extern "C" BOOL WINAPI DuplicateHandle(HANDLE hSourceProcessHandle, HANDLE hSourceHandle, HANDLE hTargetProcessHandle, PHANDLE lpTargetHandle, DWORD dwDesiredAccess, BOOL bInheritHandle, DWORD dwOptions) {
    (void)hSourceProcessHandle; (void)hTargetProcessHandle; (void)dwDesiredAccess; (void)bInheritHandle; (void)dwOptions;
    if (!lpTargetHandle) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    *lpTargetHandle = hSourceHandle;
    return TRUE;
}

// ---- Heap ----
static const HANDLE kProcessHeap = (HANDLE)0x00001000;

extern "C" HANDLE WINAPI GetProcessHeap(void) { return kProcessHeap; }

extern "C" LPVOID WINAPI HeapAlloc(HANDLE hHeap, DWORD dwFlags, SIZE_T dwBytes) {
    (void)hHeap;
    if (dwBytes == 0) dwBytes = 1;
    LPVOID p = VirtualAlloc(nullptr, dwBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!p) return nullptr;
    if (dwFlags & HEAP_ZERO_MEMORY) memset(p, 0, dwBytes);
    return p;
}

extern "C" BOOL WINAPI HeapFree(HANDLE hHeap, DWORD dwFlags, LPVOID lpMem) {
    (void)hHeap; (void)dwFlags;
    if (!lpMem) return TRUE;
    return VirtualFree(lpMem, 0, MEM_RELEASE);
}

extern "C" BOOL WINAPI HeapSetInformation(HANDLE hHeap, DWORD HeapInformationClass, PVOID HeapInformation, SIZE_T HeapInformationLength) {
    (void)hHeap; (void)HeapInformationClass; (void)HeapInformation; (void)HeapInformationLength;
    return TRUE;
}

extern "C" HGLOBAL WINAPI GlobalAlloc(UINT uFlags, SIZE_T dwBytes) {
    return (HGLOBAL)HeapAlloc(kProcessHeap, (uFlags & 0x0040) ? HEAP_ZERO_MEMORY : 0, dwBytes == 0 ? 1 : dwBytes);
}

extern "C" HGLOBAL WINAPI GlobalFree(HGLOBAL hMem) {
    HeapFree(kProcessHeap, 0, (LPVOID)hMem);
    return nullptr;
}

extern "C" LPVOID WINAPI GlobalLock(HGLOBAL hMem) { return (LPVOID)hMem; }
extern "C" BOOL WINAPI GlobalUnlock(HGLOBAL hMem) { (void)hMem; return TRUE; }

extern "C" VOID WINAPI GlobalMemoryStatus(LPMEMORYSTATUS lpBuffer) {
    if (!lpBuffer) return;
    lpBuffer->dwLength = sizeof(MEMORYSTATUS);
    lpBuffer->dwMemoryLoad = 50;
    lpBuffer->dwTotalPhys = 2ull*1024*1024*1024;
    lpBuffer->dwAvailPhys = 1ull*1024*1024*1024;
    lpBuffer->dwTotalPageFile = 4ull*1024*1024*1024;
    lpBuffer->dwAvailPageFile = 2ull*1024*1024*1024;
    lpBuffer->dwTotalVirtual = 0x6C000000u;
    lpBuffer->dwAvailVirtual = 0x6C000000u;
}

// ---- Process/thread ----
extern "C" HANDLE WINAPI GetCurrentProcess(void) { return (HANDLE)(intptr_t)-1; }
extern "C" DWORD WINAPI GetCurrentProcessId(void) { return (DWORD)getpid(); }
extern "C" HANDLE WINAPI GetCurrentThread(void) { return (HANDLE)(intptr_t)-2; }
extern "C" DWORD WINAPI GetCurrentThreadId(void) { return (DWORD)(uintptr_t)pthread_self(); }

extern "C" VOID WINAPI GetStartupInfoW(LPSTARTUPINFOW lpStartupInfo) {
    if (!lpStartupInfo) return;
    memset(lpStartupInfo, 0, sizeof(*lpStartupInfo));
    lpStartupInfo->cb = sizeof(*lpStartupInfo);
}

extern "C" VOID WINAPI GetSystemInfo(LPSYSTEM_INFO lpSystemInfo) {
    if (!lpSystemInfo) return;
    memset(lpSystemInfo, 0, sizeof(*lpSystemInfo));
    lpSystemInfo->dwPageSize = (DWORD)sysconf(_SC_PAGESIZE);
    lpSystemInfo->dwNumberOfProcessors = (DWORD)sysconf(_SC_NPROCESSORS_ONLN);
    lpSystemInfo->dwAllocationGranularity = 0x10000;
    lpSystemInfo->lpMinimumApplicationAddress = (GPTR)0x00010000;
    lpSystemInfo->lpMaximumApplicationAddress = (GPTR)0x7FFFFFFF;
    lpSystemInfo->wProcessorLevel = 6;
}

extern "C" VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME lpSystemTimeAsFileTime) {
    if (!lpSystemTimeAsFileTime) return;
    auto now = std::chrono::system_clock::now();
    auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count();
    unsigned long long ft = (unsigned long long)ns / 100ull + 116444736000000000ull;
    lpSystemTimeAsFileTime->dwLowDateTime = (DWORD)(ft & 0xFFFFFFFFu);
    lpSystemTimeAsFileTime->dwHighDateTime = (DWORD)(ft >> 32);
}

extern "C" VOID WINAPI GetLocalTime(LPSYSTEMTIME lpSystemTime) {
    if (!lpSystemTime) return;
    memset(lpSystemTime, 0, sizeof(*lpSystemTime));
    time_t t = time(nullptr);
    struct tm tmv; localtime_r(&t, &tmv);
    lpSystemTime->wYear = (WORD)(tmv.tm_year + 1900);
    lpSystemTime->wMonth = (WORD)(tmv.tm_mon + 1);
    lpSystemTime->wDay = (WORD)tmv.tm_mday;
    lpSystemTime->wDayOfWeek = (WORD)tmv.tm_wday;
    lpSystemTime->wHour = (WORD)tmv.tm_hour;
    lpSystemTime->wMinute = (WORD)tmv.tm_min;
    lpSystemTime->wSecond = (WORD)tmv.tm_sec;
    lpSystemTime->wMilliseconds = 0;
}

extern "C" VOID WINAPI GetSystemTime(LPSYSTEMTIME lpSystemTime) {
    if (!lpSystemTime) return;
    memset(lpSystemTime, 0, sizeof(*lpSystemTime));
    time_t t = time(nullptr);
    struct tm tmv; gmtime_r(&t, &tmv);
    lpSystemTime->wYear = (WORD)(tmv.tm_year + 1900);
    lpSystemTime->wMonth = (WORD)(tmv.tm_mon + 1);
    lpSystemTime->wDay = (WORD)tmv.tm_mday;
    lpSystemTime->wDayOfWeek = (WORD)tmv.tm_wday;
    lpSystemTime->wHour = (WORD)tmv.tm_hour;
    lpSystemTime->wMinute = (WORD)tmv.tm_min;
    lpSystemTime->wSecond = (WORD)tmv.tm_sec;
    lpSystemTime->wMilliseconds = 0;
}

extern "C" BOOL WINAPI SystemTimeToFileTime(const SYSTEMTIME* lpSystemTime, LPFILETIME lpFileTime) {
    if (!lpSystemTime || !lpFileTime) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    struct tm tmv; memset(&tmv, 0, sizeof(tmv));
    tmv.tm_year = lpSystemTime->wYear - 1900;
    tmv.tm_mon = lpSystemTime->wMonth - 1;
    tmv.tm_mday = lpSystemTime->wDay;
    tmv.tm_hour = lpSystemTime->wHour;
    tmv.tm_min = lpSystemTime->wMinute;
    tmv.tm_sec = lpSystemTime->wSecond;
    time_t t = mktime(&tmv);
    unsigned long long ft = (unsigned long long)t * 10000000ull + 116444736000000000ull;
    lpFileTime->dwLowDateTime = (DWORD)(ft & 0xFFFFFFFFu);
    lpFileTime->dwHighDateTime = (DWORD)(ft >> 32);
    return TRUE;
}

// TLS
namespace {
std::mutex g_tlsMutex;
std::vector<std::map<std::thread::id, void*>> g_tlsSlots;
}
extern "C" DWORD WINAPI TlsAlloc(void) {
    std::lock_guard<std::mutex> lk(g_tlsMutex);
    g_tlsSlots.push_back({});
    return (DWORD)(g_tlsSlots.size() - 1);
}
extern "C" BOOL WINAPI TlsFree(DWORD dwTlsIndex) {
    std::lock_guard<std::mutex> lk(g_tlsMutex);
    if (dwTlsIndex >= g_tlsSlots.size()) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    g_tlsSlots[dwTlsIndex].clear();
    return TRUE;
}
extern "C" LPVOID WINAPI TlsGetValue(DWORD dwTlsIndex) {
    std::lock_guard<std::mutex> lk(g_tlsMutex);
    if (dwTlsIndex >= g_tlsSlots.size()) { SetLastError(ERROR_INVALID_PARAMETER); return nullptr; }
    auto it = g_tlsSlots[dwTlsIndex].find(std::this_thread::get_id());
    if (it == g_tlsSlots[dwTlsIndex].end()) return nullptr;
    SetLastError(ERROR_SUCCESS);
    return it->second;
}
extern "C" BOOL WINAPI TlsSetValue(DWORD dwTlsIndex, LPVOID lpTlsValue) {
    std::lock_guard<std::mutex> lk(g_tlsMutex);
    if (dwTlsIndex >= g_tlsSlots.size()) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    g_tlsSlots[dwTlsIndex][std::this_thread::get_id()] = lpTlsValue;
    return TRUE;
}

// Interlocked
extern "C" LONG WINAPI InterlockedCompareExchange(LPLONG Destination, LONG ExChange, LONG Comperand) {
    if (!Destination) return 0;
    LONG expected = Comperand;
    __atomic_compare_exchange_n(Destination, &expected, ExChange, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}
extern "C" LONG WINAPI InterlockedExchange(LPLONG Target, LONG Value) {
    if (!Target) return 0;
    return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);
}
extern "C" LONG WINAPI InterlockedExchangeAdd(LPLONG Addend, LONG Value) {
    if (!Addend) return 0;
    return __atomic_fetch_add(Addend, Value, __ATOMIC_SEQ_CST);
}
extern "C" LONG WINAPI InterlockedIncrement(LPLONG Addend) {
    if (!Addend) return 0;
    return __atomic_add_fetch(Addend, 1, __ATOMIC_SEQ_CST);
}
extern "C" LONG WINAPI InterlockedDecrement(LPLONG Addend) {
    if (!Addend) return 0;
    return __atomic_sub_fetch(Addend, 1, __ATOMIC_SEQ_CST);
}

extern "C" BOOL WINAPI IsDebuggerPresent(void) { return FALSE; }
extern "C" VOID WINAPI OutputDebugStringA(LPCSTR lpOutputString) { (void)lpOutputString; }
extern "C" VOID WINAPI OutputDebugStringW(LPCWSTR lpOutputString) { (void)lpOutputString; }
extern "C" VOID WINAPI RaiseException(DWORD dwExceptionCode, DWORD dwExceptionFlags, DWORD nNumberOfArguments, const ULONG_PTR* lpArguments) {
    (void)dwExceptionCode; (void)dwExceptionFlags; (void)nNumberOfArguments; (void)lpArguments;
}
extern "C" PVOID WINAPI EncodePointer(PVOID Ptr) { return Ptr; }
extern "C" PVOID WINAPI DecodePointer(PVOID Ptr) { return Ptr; }

extern "C" DWORD WINAPI GetModuleFileNameA(HMODULE hModule, LPSTR lpFilename, DWORD nSize) {
    (void)hModule;
    const char* p = "C:\\Games\\PES2017\\pes2017.exe";
    if (lpFilename && nSize > 0) {
        size_t len = strlen(p);
        size_t copy = (len < nSize) ? len : (size_t)(nSize - 1);
        memcpy(lpFilename, p, copy);
        lpFilename[copy] = 0;
    }
    return (DWORD)strlen(p);
}
extern "C" DWORD WINAPI GetModuleFileNameW(HMODULE hModule, LPWSTR lpFilename, DWORD nSize) {
    (void)hModule;
    const char* p = "C:\\Games\\PES2017\\pes2017.exe";
    if (lpFilename && nSize > 0) {
        size_t len = strlen(p);
        size_t copy = (len < nSize) ? len : (size_t)(nSize - 1);
        for (size_t i = 0; i < copy; ++i) lpFilename[i] = (WCHAR)p[i];
        lpFilename[copy] = 0;
    }
    return (DWORD)strlen(p);
}

extern "C" HMODULE WINAPI GetModuleHandleW(LPCWSTR lpModuleName) {
    if (!lpModuleName) return (HMODULE)(uintptr_t)0x00400000u;
    // convert
    std::string narrow;
    for (const WCHAR* p = lpModuleName; *p; ++p) narrow.push_back((char)(*p < 0x80 ? *p : '?'));
    // delegate to A via GetModuleHandleA? not declared here; replicate registry lookup
    // Use LoadLibrary-style: registry moduleIdx
    // We'll just call GetModuleHandleA by name (declared in win32_types? yes prototype exists)
    return GetModuleHandleA(narrow.c_str());
}

extern "C" HMODULE WINAPI LoadLibraryW(LPCWSTR lpLibFileName) {
    if (!lpLibFileName) return nullptr;
    std::string narrow;
    for (const WCHAR* p = lpLibFileName; *p; ++p) narrow.push_back((char)(*p < 0x80 ? *p : '?'));
    return LoadLibraryA(narrow.c_str());
}

extern "C" HMODULE WINAPI LoadLibraryExW(LPCWSTR lpLibFileName, HANDLE hFile, DWORD dwFlags) {
    (void)hFile; (void)dwFlags;
    return LoadLibraryW(lpLibFileName);
}

extern "C" DWORD WINAPI GetTempPathW(DWORD nBufferLength, LPWSTR lpBuffer) {
    const char* p = "C:\\Windows\\Temp\\";
    DWORD len = (DWORD)strlen(p);
    if (lpBuffer && nBufferLength > 0) {
        size_t copy = (len < nBufferLength) ? len : (size_t)(nBufferLength - 1);
        for (size_t i = 0; i < copy; ++i) lpBuffer[i] = (WCHAR)p[i];
        lpBuffer[copy] = 0;
    }
    return len;
}

extern "C" DWORD WINAPI GetCurrentDirectoryW(DWORD nBufferLength, LPWSTR lpBuffer) {
    const char* p = "C:\\Games\\PES2017";
    DWORD len = (DWORD)strlen(p);
    if (lpBuffer && nBufferLength > 0) {
        size_t copy = (len < nBufferLength) ? len : (size_t)(nBufferLength - 1);
        for (size_t i = 0; i < copy; ++i) lpBuffer[i] = (WCHAR)p[i];
        lpBuffer[copy] = 0;
    }
    return len;
}

extern "C" DWORD WINAPI GetFullPathNameA(LPCSTR lpFileName, DWORD nBufferLength, LPSTR lpBuffer, LPSTR* lpFilePart) {
    if (!lpFileName) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    char buf[8192];
    if (!Win32_TranslatePath(lpFileName, buf, sizeof(buf))) {
        // fallback: just copy
        strncpy(buf, lpFileName, sizeof(buf)-1);
    }
    DWORD len = (DWORD)strlen(buf);
    if (lpBuffer && nBufferLength > 0) {
        size_t copy = (len < nBufferLength) ? len : (size_t)(nBufferLength - 1);
        memcpy(lpBuffer, buf, copy);
        lpBuffer[copy] = 0;
        if (lpFilePart) {
            char* slash = strrchr(lpBuffer, '\\');
            char* slash2 = strrchr(lpBuffer, '/');
            char* s = (slash > slash2) ? slash : slash2;
            *lpFilePart = s ? s + 1 : lpBuffer;
        }
    }
    return len + 1;
}

extern "C" DWORD WINAPI GetLongPathNameA(LPCSTR lpszShortPath, LPSTR lpszLongPath, DWORD cchBuffer) {
    if (!lpszShortPath) return 0;
    DWORD len = (DWORD)strlen(lpszShortPath);
    if (lpszLongPath && cchBuffer > 0) {
        size_t copy = (len < cchBuffer) ? len : (size_t)(cchBuffer - 1);
        memcpy(lpszLongPath, lpszShortPath, copy);
        lpszLongPath[copy] = 0;
    }
    return len;
}

extern "C" INT WINAPI MultiByteToWideChar(UINT CodePage, DWORD dwFlags, LPCSTR lpMultiByteStr, INT cbMultiByte, LPWSTR lpWideCharStr, INT cchWideChar) {
    (void)dwFlags;
    if (!lpMultiByteStr) return 0;
    if (cbMultiByte < 0) cbMultiByte = (INT)strlen(lpMultiByteStr);
    // count
    int needed = 0;
    if (CodePage == CP_UTF8) {
        // decode UTF-8
        int i = 0;
        while (i < cbMultiByte) {
            unsigned char c = (unsigned char)lpMultiByteStr[i];
            if (c < 0x80) { needed++; i++; }
            else if ((c & 0xE0) == 0xC0) { needed++; i += 2; }
            else if ((c & 0xF0) == 0xE0) { needed++; i += 3; }
            else { needed++; i++; }
        }
    } else {
        needed = cbMultiByte; // 1:1
    }
    if (cchWideChar == 0) return needed;
    if (!lpWideCharStr) return 0;
    if (CodePage == CP_UTF8) {
        int i = 0, j = 0;
        while (i < cbMultiByte && j < cchWideChar) {
            unsigned char c = (unsigned char)lpMultiByteStr[i];
            if (c < 0x80) { lpWideCharStr[j++] = (WCHAR)c; i++; }
            else if ((c & 0xE0) == 0xC0) {
                WCHAR w = ((c & 0x1F) << 6) | (lpMultiByteStr[i+1] & 0x3F);
                lpWideCharStr[j++] = w; i += 2;
            } else if ((c & 0xF0) == 0xE0) {
                WCHAR w = ((c & 0x0F) << 12) | ((lpMultiByteStr[i+1] & 0x3F) << 6) | (lpMultiByteStr[i+2] & 0x3F);
                lpWideCharStr[j++] = w; i += 3;
            } else { lpWideCharStr[j++] = (WCHAR)c; i++; }
        }
        return j;
    } else {
        int n = (cbMultiByte < cchWideChar) ? cbMultiByte : cchWideChar;
        for (int i = 0; i < n; ++i) lpWideCharStr[i] = (WCHAR)(unsigned char)lpMultiByteStr[i];
        return n;
    }
}

extern "C" INT WINAPI WideCharToMultiByte(UINT CodePage, DWORD dwFlags, LPCWSTR lpWideCharStr, INT cchWideChar, LPSTR lpMultiByteStr, INT cbMultiByte, LPCSTR lpDefaultChar, LPBOOL lpUsedDefaultChar) {
    (void)dwFlags; (void)lpDefaultChar;
    if (lpUsedDefaultChar) *lpUsedDefaultChar = FALSE;
    if (!lpWideCharStr) return 0;
    if (cchWideChar < 0) {
        int n = 0; while (lpWideCharStr[n]) n++; cchWideChar = n + 1;
    }
    int needed = 0;
    if (CodePage == CP_UTF8) {
        for (int i = 0; i < cchWideChar; ++i) {
            WCHAR w = lpWideCharStr[i];
            if (w < 0x80) needed += 1;
            else if (w < 0x800) needed += 2;
            else needed += 3;
        }
    } else {
        needed = cchWideChar;
    }
    if (cbMultiByte == 0) return needed;
    if (!lpMultiByteStr) return 0;
    if (CodePage == CP_UTF8) {
        int j = 0;
        for (int i = 0; i < cchWideChar && j < cbMultiByte; ++i) {
            WCHAR w = lpWideCharStr[i];
            if (w < 0x80) { lpMultiByteStr[j++] = (char)w; }
            else if (w < 0x800) {
                if (j + 2 > cbMultiByte) break;
                lpMultiByteStr[j++] = (char)(0xC0 | (w >> 6));
                lpMultiByteStr[j++] = (char)(0x80 | (w & 0x3F));
            } else {
                if (j + 3 > cbMultiByte) break;
                lpMultiByteStr[j++] = (char)(0xE0 | (w >> 12));
                lpMultiByteStr[j++] = (char)(0x80 | ((w >> 6) & 0x3F));
                lpMultiByteStr[j++] = (char)(0x80 | (w & 0x3F));
            }
        }
        return j;
    } else {
        int n = (cchWideChar < cbMultiByte) ? cchWideChar : cbMultiByte;
        for (int i = 0; i < n; ++i) lpMultiByteStr[i] = (char)lpWideCharStr[i];
        return n;
    }
}

extern "C" DWORD WINAPI lstrlenA(LPCSTR lpString) {
    if (!lpString) return 0;
    return (DWORD)strlen(lpString);
}

extern "C" LPWSTR WINAPI lstrcpyW(LPWSTR lpString1, LPCWSTR lpString2) {
    if (!lpString1 || !lpString2) return lpString1;
    size_t len = 0;
    while (lpString2[len]) { lpString1[len] = lpString2[len]; ++len; }
    lpString1[len] = 0;
    return lpString1;
}

extern "C" INT WINAPI lstrcmpiA(LPCSTR lpString1, LPCSTR lpString2) {
    if (!lpString1 || !lpString2) return 0;
    return strcasecmp(lpString1, lpString2);
}

extern "C" DWORD WINAPI GetTimeZoneInformation(LPTIME_ZONE_INFORMATION lpTimeZoneInformation) {
    if (lpTimeZoneInformation) memset(lpTimeZoneInformation, 0, sizeof(*lpTimeZoneInformation));
    return 0; // TIME_ZONE_ID_UNKNOWN
}

extern "C" DWORDLONG WINAPI VerSetConditionMask(DWORDLONG ConditionMask, DWORD TypeMask, BYTE Condition) {
    (void)TypeMask; (void)Condition;
    return ConditionMask;
}

extern "C" BOOL WINAPI VerifyVersionInfoW(LPOSVERSIONINFOEXW lpVersionInformation, DWORD dwTypeMask, DWORDLONG dwlConditionMask) {
    (void)dwTypeMask; (void)dwlConditionMask;
    if (lpVersionInformation) {
        lpVersionInformation->dwMajorVersion = 6;
        lpVersionInformation->dwMinorVersion = 1;
        lpVersionInformation->dwBuildNumber = 7601;
        lpVersionInformation->dwPlatformId = 2;
    }
    return TRUE;
}

// ---- Unified CloseHandle (files + sync) ----
extern "C" BOOL WINAPI CloseHandle(HANDLE hObject) {
    uint32_t hi = (uint32_t)(uintptr_t)hObject;
    {
        std::lock_guard<std::mutex> lk(g_fileMutex);
        auto it = g_files.find(hi);
        if (it != g_files.end()) {
            if (it->second.fd >= 0) close(it->second.fd);
            g_files.erase(it);
            return TRUE;
        }
    }
    {
        std::lock_guard<std::mutex> lk(g_syncMutex);
        auto it = g_events.find(hi);
        if (it != g_events.end()) { delete it->second; g_events.erase(it); return TRUE; }
        auto it2 = g_mutexes.find(hi);
        if (it2 != g_mutexes.end()) { delete it2->second; g_mutexes.erase(it2); return TRUE; }
        auto it3 = g_sems.find(hi);
        if (it3 != g_sems.end()) { delete it3->second; g_sems.erase(it3); return TRUE; }
    }
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

// ============================================================================
// FindFirstFile / FindNextFile / FindClose
// ============================================================================
namespace {
struct FindState {
    std::vector<WIN32_FIND_DATAA> entries;
    size_t index = 0;
};
std::mutex g_findMutex;
std::map<uint32_t, FindState> g_finds;
std::atomic<uint32_t> g_nextFindHandle{0x4000};

bool WildcardMatch(const char* pat, const char* name) {
    // Iterative wildcard match, case-insensitive, supports * and ?.
    const char* star = nullptr;
    const char* mark = nullptr;
    while (*name) {
        if (*pat == '?' || tolower((unsigned char)*pat) == tolower((unsigned char)*name)) {
            ++pat; ++name;
        } else if (*pat == '*') {
            star = pat++;
            mark = name;
        } else if (star) {
            pat = star + 1;
            name = ++mark;
        } else {
            return false;
        }
    }
    while (*pat == '*') ++pat;
    return *pat == 0;
}

FILETIME FileTimeFromUnix(time_t t) {
    const unsigned long long ticks = (static_cast<unsigned long long>(t) + 11644473600ULL) * 10000000ULL;
    FILETIME ft;
    ft.dwLowDateTime = static_cast<DWORD>(ticks & 0xFFFFFFFFu);
    ft.dwHighDateTime = static_cast<DWORD>(ticks >> 32);
    return ft;
}

void WideFromUtf8(const char* s, WCHAR* out, size_t outCount) {
    if (!out || outCount == 0) return;
    size_t j = 0;
    for (size_t i = 0; s[i] && j + 1 < outCount; ) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        uint32_t cp = c;
        if (c < 0x80) { cp = c; i += 1; }
        else if ((c & 0xE0) == 0xC0) { cp = ((c & 0x1Fu) << 6) | (s[i+1] & 0x3Fu); i += 2; }
        else if ((c & 0xF0) == 0xE0) { cp = ((c & 0x0Fu) << 12) | ((s[i+1] & 0x3Fu) << 6) | (s[i+2] & 0x3Fu); i += 3; }
        else { cp = c; i += 1; }
        if (cp > 0xFFFF) { out[j++] = (WCHAR)0xFFFD; }
        else out[j++] = (WCHAR)cp;
    }
    out[j] = 0;
}

bool BuildFindEntries(const char* guestPattern, std::vector<WIN32_FIND_DATAA>& out) {
    std::string pattern = guestPattern ? guestPattern : "";
    if (pattern.empty()) return false;
    size_t sep = pattern.find_last_of("\\/");
    std::string dirPart = (sep == std::string::npos) ? std::string(".") : pattern.substr(0, sep);
    std::string mask = (sep == std::string::npos) ? pattern : pattern.substr(sep + 1);
    if (dirPart.empty()) dirPart = kDefaultWinRoot;
    if (mask.empty()) mask = "*";

    char hostDir[8192];
    if (!Win32_TranslatePath(dirPart.c_str(), hostDir, sizeof(hostDir))) {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return false;
    }
    DIR* d = opendir(hostDir);
    if (!d) { SetLastError(ERROR_PATH_NOT_FOUND); return false; }

    struct dirent* ent;
    while ((ent = readdir(d)) != nullptr) {
        if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
        if (!WildcardMatch(mask.c_str(), ent->d_name)) continue;
        std::string full = std::string(hostDir) + "/" + ent->d_name;
        struct stat st;
        if (stat(full.c_str(), &st) != 0) continue;
        WIN32_FIND_DATAA fd;
        std::memset(&fd, 0, sizeof(fd));
        fd.dwFileAttributes = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
        fd.ftCreationTime = FileTimeFromUnix(st.st_ctime);
        fd.ftLastAccessTime = FileTimeFromUnix(st.st_atime);
        fd.ftLastWriteTime = FileTimeFromUnix(st.st_mtime);
        fd.nFileSizeHigh = static_cast<DWORD>((static_cast<unsigned long long>(st.st_size) >> 32) & 0xFFFFFFFFu);
        fd.nFileSizeLow = static_cast<DWORD>(static_cast<unsigned long long>(st.st_size) & 0xFFFFFFFFu);
        std::strncpy(fd.cFileName, ent->d_name, sizeof(fd.cFileName) - 1);
        out.push_back(fd);
    }
    closedir(d);
    std::sort(out.begin(), out.end(), [](const WIN32_FIND_DATAA& a, const WIN32_FIND_DATAA& b) {
        return std::strcmp(a.cFileName, b.cFileName) < 0;
    });
    return true;
}
} // namespace

extern "C" HANDLE WINAPI FindFirstFileA(LPCSTR lpFileName, LPWIN32_FIND_DATAA lpFindFileData) {
    if (!lpFileName || !lpFindFileData) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_HANDLE_VALUE; }
    std::vector<WIN32_FIND_DATAA> entries;
    if (!BuildFindEntries(lpFileName, entries)) return INVALID_HANDLE_VALUE;
    if (entries.empty()) { SetLastError(ERROR_FILE_NOT_FOUND); return INVALID_HANDLE_VALUE; }
    FindState state;
    state.entries = std::move(entries);
    state.index = 1;
    *lpFindFileData = state.entries[0];
    uint32_t h = g_nextFindHandle.fetch_add(4);
    {
        std::lock_guard<std::mutex> lk(g_findMutex);
        g_finds[h] = std::move(state);
    }
    SetLastError(ERROR_SUCCESS);
    return reinterpret_cast<HANDLE>(static_cast<uintptr_t>(h));
}

extern "C" BOOL WINAPI FindNextFileA(HANDLE hFindFile, LPWIN32_FIND_DATAA lpFindFileData) {
    if (!lpFindFileData) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    uint32_t h = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hFindFile));
    std::lock_guard<std::mutex> lk(g_findMutex);
    auto it = g_finds.find(h);
    if (it == g_finds.end()) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (it->second.index >= it->second.entries.size()) { SetLastError(18u /* ERROR_NO_MORE_FILES */); return FALSE; }
    *lpFindFileData = it->second.entries[it->second.index++];
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

extern "C" BOOL WINAPI FindClose(HANDLE hFindFile) {
    uint32_t h = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hFindFile));
    std::lock_guard<std::mutex> lk(g_findMutex);
    auto it = g_finds.find(h);
    if (it == g_finds.end()) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    g_finds.erase(it);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

extern "C" HANDLE WINAPI FindFirstFileW(LPCWSTR lpFileName, LPWIN32_FIND_DATAW lpFindFileData) {
    if (!lpFileName || !lpFindFileData) { SetLastError(ERROR_INVALID_PARAMETER); return INVALID_HANDLE_VALUE; }
    std::string narrow;
    for (const WCHAR* p = lpFileName; *p; ++p) {
        if (*p < 0x80) narrow.push_back(static_cast<char>(*p));
        else narrow.push_back('?');
    }
    WIN32_FIND_DATAA a;
    HANDLE h = FindFirstFileA(narrow.c_str(), &a);
    if (h == INVALID_HANDLE_VALUE) return h;
    std::memset(lpFindFileData, 0, sizeof(*lpFindFileData));
    lpFindFileData->dwFileAttributes = a.dwFileAttributes;
    lpFindFileData->ftCreationTime = a.ftCreationTime;
    lpFindFileData->ftLastAccessTime = a.ftLastAccessTime;
    lpFindFileData->ftLastWriteTime = a.ftLastWriteTime;
    lpFindFileData->nFileSizeHigh = a.nFileSizeHigh;
    lpFindFileData->nFileSizeLow = a.nFileSizeLow;
    WideFromUtf8(a.cFileName, lpFindFileData->cFileName, MAX_PATH);
    return h;
}

extern "C" BOOL WINAPI FindNextFileW(HANDLE hFindFile, LPWIN32_FIND_DATAW lpFindFileData) {
    if (!lpFindFileData) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    WIN32_FIND_DATAA a;
    if (!FindNextFileA(hFindFile, &a)) return FALSE;
    std::memset(lpFindFileData, 0, sizeof(*lpFindFileData));
    lpFindFileData->dwFileAttributes = a.dwFileAttributes;
    lpFindFileData->ftCreationTime = a.ftCreationTime;
    lpFindFileData->ftLastAccessTime = a.ftLastAccessTime;
    lpFindFileData->ftLastWriteTime = a.ftLastWriteTime;
    lpFindFileData->nFileSizeHigh = a.nFileSizeHigh;
    lpFindFileData->nFileSizeLow = a.nFileSizeLow;
    WideFromUtf8(a.cFileName, lpFindFileData->cFileName, MAX_PATH);
    return TRUE;
}

// ============================================================================
// VirtualQuery sobre a região de memória guest configurada
// ============================================================================
extern "C" SIZE_T WINAPI VirtualQuery(LPCVOID lpAddress, PMEMORY_BASIC_INFORMATION lpBuffer, SIZE_T dwLength) {
    if (!lpBuffer || dwLength < sizeof(MEMORY_BASIC_INFORMATION)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    const uint32_t guest = Win32_HostToGuest(lpAddress);
    if (!InGuestRange(guest)) {
        // Fora da faixa mapeada: reporta região livre, como o Windows faria.
        std::memset(lpBuffer, 0, sizeof(*lpBuffer));
        lpBuffer->BaseAddress = guest;
        lpBuffer->AllocationBase = 0;
        lpBuffer->AllocationProtect = 0;
        lpBuffer->RegionSize = 0;
        lpBuffer->State = MEM_FREE;
        lpBuffer->Protect = PAGE_NOACCESS;
        lpBuffer->Type = 0;
        SetLastError(ERROR_SUCCESS);
        return sizeof(MEMORY_BASIC_INFORMATION);
    }
    const uint32_t pageBase = guest & ~0xFFFu;
    const uint32_t base = (pageBase < g_guestLo) ? g_guestLo : pageBase;
    std::memset(lpBuffer, 0, sizeof(*lpBuffer));
    lpBuffer->BaseAddress = base;
    lpBuffer->AllocationBase = g_guestLo;
    lpBuffer->AllocationProtect = PAGE_READWRITE;
    lpBuffer->RegionSize = static_cast<uint32_t>(g_guestHi - base);
    lpBuffer->State = MEM_COMMIT;
    lpBuffer->Protect = PAGE_READWRITE;
    lpBuffer->Type = 0x20000u; // MEM_PRIVATE
    SetLastError(ERROR_SUCCESS);
    return sizeof(MEMORY_BASIC_INFORMATION);
}

// ============================================================================
// Registro dos exports deste arquivo
// ============================================================================
WIN32_EXPORT("kernel32.dll", CreateFileA);
WIN32_EXPORT("kernel32.dll", CreateFileW);
WIN32_EXPORT("kernel32.dll", ReadFile);
WIN32_EXPORT("kernel32.dll", WriteFile);
WIN32_EXPORT("kernel32.dll", CloseHandle);
WIN32_EXPORT("kernel32.dll", SetFilePointer);
WIN32_EXPORT("kernel32.dll", SetFilePointerEx);
WIN32_EXPORT("kernel32.dll", GetFileSize);
WIN32_EXPORT("kernel32.dll", GetFileSizeEx);
WIN32_EXPORT("kernel32.dll", GetFileAttributesA);
WIN32_EXPORT("kernel32.dll", GetFileAttributesW);
WIN32_EXPORT("kernel32.dll", CreateDirectoryA);
WIN32_EXPORT("kernel32.dll", CreateDirectoryW);
WIN32_EXPORT("kernel32.dll", DeleteFileA);
WIN32_EXPORT("kernel32.dll", DeleteFileW);
WIN32_EXPORT("kernel32.dll", RemoveDirectoryA);
WIN32_EXPORT("kernel32.dll", RemoveDirectoryW);
WIN32_EXPORT("kernel32.dll", MoveFileA);
WIN32_EXPORT("kernel32.dll", MoveFileW);
WIN32_EXPORT("kernel32.dll", MoveFileExW);
WIN32_EXPORT("kernel32.dll", FlushFileBuffers);
WIN32_EXPORT("kernel32.dll", SetEndOfFile);
WIN32_EXPORT("kernel32.dll", GetStdHandle);
WIN32_EXPORT("kernel32.dll", InitializeCriticalSection);
WIN32_EXPORT("kernel32.dll", InitializeCriticalSectionAndSpinCount);
WIN32_EXPORT("kernel32.dll", EnterCriticalSection);
WIN32_EXPORT("kernel32.dll", LeaveCriticalSection);
WIN32_EXPORT("kernel32.dll", TryEnterCriticalSection);
WIN32_EXPORT("kernel32.dll", DeleteCriticalSection);
WIN32_EXPORT("kernel32.dll", CreateEventA);
WIN32_EXPORT("kernel32.dll", CreateEventW);
WIN32_EXPORT("kernel32.dll", SetEvent);
WIN32_EXPORT("kernel32.dll", ResetEvent);
WIN32_EXPORT("kernel32.dll", CreateMutexA);
WIN32_EXPORT("kernel32.dll", CreateMutexW);
WIN32_EXPORT("kernel32.dll", ReleaseMutex);
WIN32_EXPORT("kernel32.dll", CreateSemaphoreA);
WIN32_EXPORT("kernel32.dll", CreateSemaphoreW);
WIN32_EXPORT("kernel32.dll", ReleaseSemaphore);
WIN32_EXPORT("kernel32.dll", WaitForSingleObject);
WIN32_EXPORT("kernel32.dll", WaitForMultipleObjects);
WIN32_EXPORT("kernel32.dll", CreatePipe);
WIN32_EXPORT("kernel32.dll", DuplicateHandle);
WIN32_EXPORT("kernel32.dll", GetProcessHeap);
WIN32_EXPORT("kernel32.dll", HeapAlloc);
WIN32_EXPORT("kernel32.dll", HeapFree);
WIN32_EXPORT("kernel32.dll", HeapSetInformation);
WIN32_EXPORT("kernel32.dll", GlobalAlloc);
WIN32_EXPORT("kernel32.dll", GlobalFree);
WIN32_EXPORT("kernel32.dll", GlobalLock);
WIN32_EXPORT("kernel32.dll", GlobalUnlock);
WIN32_EXPORT("kernel32.dll", GlobalMemoryStatus);
WIN32_EXPORT("kernel32.dll", GetCurrentProcess);
WIN32_EXPORT("kernel32.dll", GetCurrentProcessId);
WIN32_EXPORT("kernel32.dll", GetCurrentThread);
WIN32_EXPORT("kernel32.dll", GetCurrentThreadId);
WIN32_EXPORT("kernel32.dll", GetStartupInfoW);
WIN32_EXPORT("kernel32.dll", GetSystemInfo);
WIN32_EXPORT("kernel32.dll", GetSystemTimeAsFileTime);
WIN32_EXPORT("kernel32.dll", GetLocalTime);
WIN32_EXPORT("kernel32.dll", GetSystemTime);
WIN32_EXPORT("kernel32.dll", SystemTimeToFileTime);
WIN32_EXPORT("kernel32.dll", TlsAlloc);
WIN32_EXPORT("kernel32.dll", TlsFree);
WIN32_EXPORT("kernel32.dll", TlsGetValue);
WIN32_EXPORT("kernel32.dll", TlsSetValue);
WIN32_EXPORT("kernel32.dll", InterlockedCompareExchange);
WIN32_EXPORT("kernel32.dll", InterlockedExchange);
WIN32_EXPORT("kernel32.dll", InterlockedExchangeAdd);
WIN32_EXPORT("kernel32.dll", InterlockedIncrement);
WIN32_EXPORT("kernel32.dll", InterlockedDecrement);
WIN32_EXPORT("kernel32.dll", IsDebuggerPresent);
WIN32_EXPORT("kernel32.dll", OutputDebugStringA);
WIN32_EXPORT("kernel32.dll", OutputDebugStringW);
WIN32_EXPORT("kernel32.dll", RaiseException);
WIN32_EXPORT("kernel32.dll", EncodePointer);
WIN32_EXPORT("kernel32.dll", DecodePointer);
WIN32_EXPORT("kernel32.dll", GetModuleFileNameA);
WIN32_EXPORT("kernel32.dll", GetModuleFileNameW);
WIN32_EXPORT("kernel32.dll", GetModuleHandleW);
WIN32_EXPORT("kernel32.dll", LoadLibraryW);
WIN32_EXPORT("kernel32.dll", LoadLibraryExW);
WIN32_EXPORT("kernel32.dll", GetTempPathW);
WIN32_EXPORT("kernel32.dll", GetCurrentDirectoryW);
WIN32_EXPORT("kernel32.dll", GetFullPathNameA);
WIN32_EXPORT("kernel32.dll", GetLongPathNameA);
WIN32_EXPORT("kernel32.dll", MultiByteToWideChar);
WIN32_EXPORT("kernel32.dll", WideCharToMultiByte);
WIN32_EXPORT("kernel32.dll", lstrlenA);
WIN32_EXPORT("kernel32.dll", lstrcpyW);
WIN32_EXPORT("kernel32.dll", lstrcmpiA);
WIN32_EXPORT("kernel32.dll", GetTimeZoneInformation);
WIN32_EXPORT("kernel32.dll", VerSetConditionMask);
WIN32_EXPORT("kernel32.dll", VerifyVersionInfoW);
WIN32_EXPORT("kernel32.dll", FindFirstFileA);
WIN32_EXPORT("kernel32.dll", FindFirstFileW);
WIN32_EXPORT("kernel32.dll", FindNextFileA);
WIN32_EXPORT("kernel32.dll", FindNextFileW);
WIN32_EXPORT("kernel32.dll", FindClose);
WIN32_EXPORT("kernel32.dll", VirtualQuery);
