// Testes de FindFirstFileA/W, FindNextFileA/W, FindClose e VirtualQuery
// sobre a memória guest configurada.
#include "win32_types.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

extern "C" void Win32_ConfigureGuestMemory(void* host_base, std::uint32_t guest_lo, std::uint64_t guest_hi);
extern "C" void Win32_AddPathMount(const char* winPrefix, const char* androidDir);

static void NarrowToWide(const char* s, WCHAR* out, size_t n) {
    size_t i = 0;
    for (; s[i] && i + 1 < n; ++i) out[i] = (WCHAR)(unsigned char)s[i];
    out[i] = 0;
}

static bool WideEq(const WCHAR* a, const char* b) {
    while (*b) { if (*a++ != (WCHAR)(unsigned char)*b++) return false; }
    return *a == 0;
}

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL: %s\n", msg); ++failures; } else { std::printf("PASS: %s\n", msg); } } while (0)

int main() {
    char tmpl[] = "/tmp/pes17_find_XXXXXX";
    char* dir = mkdtemp(tmpl);
    if (!dir) { std::printf("FAIL: mkdtemp\n"); return 1; }
    std::string root(dir);
    std::string f1 = root + "/alpha.bin";
    std::string f2 = root + "/beta.bin";
    std::string f3 = root + "/gamma.dat";
    for (const auto& p : {f1, f2, f3}) {
        FILE* f = std::fopen(p.c_str(), "wb");
        if (!f) { std::printf("FAIL: create %s\n", p.c_str()); return 1; }
        std::fputs("x", f);
        std::fclose(f);
    }
    if (mkdir((root + "/subdir").c_str(), 0755) != 0) { std::printf("FAIL: mkdir subdir\n"); return 1; }

    Win32_AddPathMount("C:\\Test", root.c_str());
    void* guest = std::malloc(0x100000);
    Win32_ConfigureGuestMemory(guest, 0x1000, 0x100000);

    WIN32_FIND_DATAA fd;
    std::memset(&fd, 0, sizeof(fd));
    HANDLE h = FindFirstFileA("C:\\Test\\*.bin", &fd);
    CHECK(h != INVALID_HANDLE_VALUE, "FindFirstFileA finds *.bin");
    if (h != INVALID_HANDLE_VALUE) {
        CHECK(std::strcmp(fd.cFileName, "alpha.bin") == 0, "FindFirstFileA first entry is alpha.bin");
        CHECK((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0, "file is not a directory");
        WIN32_FIND_DATAA fd2;
        CHECK(FindNextFileA(h, &fd2) == TRUE, "FindNextFileA finds second *.bin");
        CHECK(std::strcmp(fd2.cFileName, "beta.bin") == 0, "second entry is beta.bin");
        WIN32_FIND_DATAA fd3;
        CHECK(FindNextFileA(h, &fd3) == FALSE, "FindNextFileA stops after last entry");
        CHECK(GetLastError() == 18u, "FindNextFileA sets ERROR_NO_MORE_FILES");
        CHECK(FindClose(h) == TRUE, "FindClose releases the search handle");
        CHECK(FindClose(h) == FALSE, "FindClose rejects a closed handle");
    }

    WIN32_FIND_DATAW fw;
    std::memset(&fw, 0, sizeof(fw));
    WCHAR wpattern[64];
    NarrowToWide("C:\\Test\\*.dat", wpattern, 64);
    HANDLE hw = FindFirstFileW(wpattern, &fw);
    CHECK(hw != INVALID_HANDLE_VALUE, "FindFirstFileW finds *.dat");
    if (hw != INVALID_HANDLE_VALUE) {
        CHECK(WideEq(fw.cFileName, "gamma.dat"), "FindFirstFileW fills the wide name");
        FindClose(hw);
    }

    std::memset(&fd, 0, sizeof(fd));
    HANDLE hd = FindFirstFileA("C:\\Test\\*", &fd);
    bool sawDir = false;
    if (hd != INVALID_HANDLE_VALUE) {
        do {
            if (std::strcmp(fd.cFileName, "subdir") == 0 &&
                (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) sawDir = true;
        } while (FindNextFileA(hd, &fd));
        FindClose(hd);
    }
    CHECK(sawDir, "wildcard enumeration reports subdirectories");

    CHECK(FindFirstFileA("C:\\Test\\*.nope", &fd) == INVALID_HANDLE_VALUE, "missing pattern fails");
    CHECK(GetLastError() == 2u, "missing pattern sets ERROR_FILE_NOT_FOUND");

    MEMORY_BASIC_INFORMATION mbi;
    SIZE_T n = VirtualQuery(reinterpret_cast<void*>(0x2000), &mbi, sizeof(mbi));
    CHECK(n == sizeof(mbi), "VirtualQuery returns the struct size for mapped guest memory");
    CHECK(mbi.State == MEM_COMMIT, "mapped guest memory is MEM_COMMIT");
    CHECK(mbi.Protect == PAGE_READWRITE, "mapped guest memory is PAGE_READWRITE");
    CHECK(mbi.RegionSize > 0, "mapped guest region has non-zero size");

    n = VirtualQuery(reinterpret_cast<void*>(0x900000), &mbi, sizeof(mbi));
    CHECK(n == sizeof(mbi), "VirtualQuery reports an unmapped region");
    CHECK(mbi.State == MEM_FREE, "unmapped guest memory is MEM_FREE");

    CHECK(VirtualQuery(reinterpret_cast<void*>(0x2000), &mbi, 4) == 0, "VirtualQuery rejects a short buffer");

    // Cleanup
    unlink(f1.c_str()); unlink(f2.c_str()); unlink(f3.c_str());
    rmdir((root + "/subdir").c_str());
    rmdir(root.c_str());
    std::free(guest);

    std::printf("failures = %d\n", failures);
    return failures == 0 ? 0 : 1;
}
