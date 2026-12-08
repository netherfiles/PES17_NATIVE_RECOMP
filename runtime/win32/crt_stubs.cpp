// ============================================================================
// crt_stubs.cpp - Lote 2: msvcr100.dll + msvcp100.dll
// Implementacoes reais por encaminhamento para libc/bionic (ARM64), mais
// helpers C++ minimos. Registros via WIN32_CDECL_EXPORT (cdecl) para msvcr
// e Win32_RegisterExport manual para nomes mangled do msvcp/msvcr C++.
// ============================================================================

#include "win32_types.h"
#ifndef __stdcall
#define __stdcall
#endif
#include "win32_abi.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cctype>
#include <cwchar>
#include <ctime>
#include <cerrno>
#include <cstdint>
#include <csetjmp>
#include <cstdarg>
#include <csignal>
#include <new>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <locale.h>
#include <mutex>
#include <unordered_map>

extern "C" {

// ============================== memoria =====================================
void* c_memcmp_wrap(const void*a,const void*b,size_t n){return (void*)(intptr_t)std::memcmp(a,b,n);}
}

// We'll define all functions with plain names in global C++ (extern "C").
extern "C" {

void* cr_memcpy(void* d,const void* s,size_t n){return std::memcpy(d,s,n);}
void* cr_memmove(void* d,const void* s,size_t n){return std::memmove(d,s,n);}
void* cr_memset(void* d,int c,size_t n){return std::memset(d,c,n);}
int cr_memcmp(const void*a,const void*b,size_t n){return std::memcmp(a,b,n);}
void* cr_memchr(const void*s,int c,size_t n){return const_cast<void*>(std::memchr(s,c,n));}

void* cr_malloc(size_t n){return std::malloc(n);}
void* cr_calloc(size_t c,size_t s){return std::calloc(c,s);}
void* cr_realloc(void*p,size_t n){return std::realloc(p,n);}
void cr_free(void*p){std::free(p);}
void* cr_aligned_malloc(size_t sz,size_t al){void*p=nullptr;if(posix_memalign(&p,al?al:1,sz)!=0)return nullptr;return p;}
void cr_aligned_free(void*p){std::free(p);}
void* cr_aligned_realloc(void*p,size_t sz,size_t al){void*np=cr_aligned_malloc(sz,al);if(p)std::free(p);return np;}

size_t cr_strlen(const char*s){return std::strlen(s);}
size_t cr_wcslen(const wchar_t*s){return s?std::wcslen(s):0;}
char* cr_strcpy(char*d,const char*s){return std::strcpy(d,s);}
char* cr_strcat(char*d,const char*s){return std::strcat(d,s);}
int cr_strcmp(const char*a,const char*b){return std::strcmp(a,b);}
int cr_strncmp(const char*a,const char*b,size_t n){return std::strncmp(a,b,n);}
char* cr_strchr(const char*s,int c){return const_cast<char*>(std::strchr(s,c));}
char* cr_strrchr(const char*s,int c){return const_cast<char*>(std::strrchr(s,c));}
char* cr_strstr(const char*h,const char*n){return const_cast<char*>(std::strstr(h,n));}
char* cr_strpbrk(const char*s,const char*a){return const_cast<char*>(std::strpbrk(s,a));}
size_t cr_strspn(const char*s,const char*a){return std::strspn(s,a);}
size_t cr_strcspn(const char*s,const char*a){return std::strcspn(s,a);}
char* cr_strtok(char*s,const char*d){return std::strtok(s,d);}
int cr_strcoll(const char*a,const char*b){return std::strcoll(a,b);}
size_t cr_strxfrm(char*d,const char*s,size_t n){return std::strxfrm(d,s,n);}
int cr_stricmp(const char*a,const char*b){return strcasecmp(a,b);}
int cr_strnicmp(const char*a,const char*b,size_t n){return strncasecmp(a,b,n);}
int cr_tolower(int c){return std::tolower(c);}
int cr_toupper(int c){return std::toupper(c);}
int cr_isalnum(int c){return std::isalnum(c);}
int cr_isalpha(int c){return std::isalpha(c);}
int cr_iscntrl(int c){return std::iscntrl(c);}
int cr_isdigit(int c){return std::isdigit(c);}
int cr_islower(int c){return std::islower(c);}
int cr_ispunct(int c){return std::ispunct(c);}
int cr_isspace(int c){return std::isspace(c);}
int cr_isupper(int c){return std::isupper(c);}
int cr_isxdigit(int c){return std::isxdigit(c);}

int cr_strcpy_s(char*d,size_t n,const char*s){if(!d||!s||n==0)return 1;size_t l=std::strlen(s);if(l+1>n){d[0]=0;return 1;}std::memcpy(d,s,l+1);return 0;}
int cr_strcat_s(char*d,size_t n,const char*s){if(!d||!s)return 1;size_t l=std::strlen(d);size_t sl=std::strlen(s);if(l+sl+1>n)return 1;std::memcpy(d+l,s,sl+1);return 0;}
int cr_strncpy_s(char*d,size_t n,const char*s,size_t cnt){if(!d||!s)return 1;size_t l=std::strlen(s);size_t c=(cnt==(size_t)-1)?l:cnt;if(c>l)c=l;if(c+1>n){d[0]=0;return 1;}std::memcpy(d,s,c);d[c]=0;return 0;}
int cr_strncat_s(char*d,size_t n,const char*s,size_t cnt){if(!d||!s)return 1;size_t l=std::strlen(d);size_t sl=std::strlen(s);size_t c=(cnt==(size_t)-1)?sl:cnt;if(c>sl)c=sl;if(l+c+1>n)return 1;std::memcpy(d+l,s,c);d[l+c]=0;return 0;}
int cr_vsprintf(char*buf,size_t n,const char*fmt,va_list ap){return ::vsnprintf(buf,n,fmt,ap);}
int cr_vsnprintf(char*buf,size_t n,const char*fmt,va_list ap){return ::vsnprintf(buf,n,fmt,ap);}
int cr_sprintf(char*buf,const char*fmt,...){va_list ap;va_start(ap,fmt);int r=::vsnprintf(buf,1<<20,fmt,ap);va_end(ap);return r;}
int cr_sprintf_s(char*buf,size_t n,const char*fmt,...){va_list ap;va_start(ap,fmt);int r=::vsnprintf(buf,n,fmt,ap);va_end(ap);return r;}
int cr_snprintf(char*buf,size_t n,const char*fmt,...){va_list ap;va_start(ap,fmt);int r=::vsnprintf(buf,n,fmt,ap);va_end(ap);return r;}
int cr__snprintf(char*buf,size_t n,const char*fmt,...){va_list ap;va_start(ap,fmt);int r=::vsnprintf(buf,n,fmt,ap);va_end(ap);return r;}
int cr__vsnprintf(char*buf,size_t n,const char*fmt,va_list ap){return ::vsnprintf(buf,n,fmt,ap);}
int cr__vsnprintf_s(char*buf,size_t n,size_t cnt,const char*fmt,va_list ap){(void)cnt;return ::vsnprintf(buf,n,fmt,ap);}
int cr__vsnprintf_s_l(char*buf,size_t n,size_t cnt,const char*fmt,void*loc,va_list ap){(void)loc;(void)cnt;return ::vsnprintf(buf,n,fmt,ap);}
int cr__vscprintf_l(const char*fmt,void*loc,va_list ap){(void)loc;(void)fmt;(void)ap;return 0;}
int cr_swprintf_s(wchar_t*buf,size_t n,const wchar_t*fmt,...){(void)buf;(void)n;(void)fmt;return 0;}
int cr__vsnwprintf(wchar_t*buf,size_t n,const wchar_t*fmt,va_list ap){(void)buf;(void)n;(void)fmt;(void)ap;return 0;}

int cr_atoi(const char*s){return std::atoi(s);}
long cr_atol(const char*s){return std::atol(s);}
double cr_atof(const char*s){return std::atof(s);}
long cr_strtol(const char*s,char**e,int b){return std::strtol(s,e,b);}
unsigned long cr_strtoul(const char*s,char**e,int b){return std::strtoul(s,e,b);}
double cr_strtod(const char*s,char**e){return std::strtod(s,e);}
long long cr__strtoi64(const char*s,char**e,int b){return strtoll(s,e,b);}
unsigned long long cr__strtoui64(const char*s,char**e,int b){return strtoull(s,e,b);}
int cr__itoa_s(int v,char*buf,size_t n,int r){(void)n;(void)r;sprintf(buf,"%d",v);return 0;}
char* cr__itoa(int v,char*buf,int r){(void)r;sprintf(buf,"%d",v);return buf;}
char* cr__ltoa(long v,char*buf,int r){(void)r;sprintf(buf,"%ld",v);return buf;}

double cr_acos(double x){return std::acos(x);}
double cr_asin(double x){return std::asin(x);}
double cr_atan(double x){return std::atan(x);}
double cr_atan2(double y,double x){return std::atan2(y,x);}
double cr_cos(double x){return std::cos(x);}
double cr_cosh(double x){return std::cosh(x);}
double cr_sin(double x){return std::sin(x);}
double cr_sinh(double x){return std::sinh(x);}
double cr_tan(double x){return std::tan(x);}
double cr_tanh(double x){return std::tanh(x);}
double cr_exp(double x){return std::exp(x);}
double cr_log(double x){return std::log(x);}
double cr_log10(double x){return std::log10(x);}
double cr_pow(double b,double e){return std::pow(b,e);}
double cr_sqrt(double x){return std::sqrt(x);}
double cr_ceil(double x){return std::ceil(x);}
double cr_floor(double x){return std::floor(x);}
double cr_fabs(double x){return std::fabs(x);}
double cr_fmod(double a,double b){return std::fmod(a,b);}
double cr_frexp(double v,int*e){return std::frexp(v,e);}
double cr_ldexp(double v,int e){return std::ldexp(v,e);}
double cr_modf(double v,double*ip){return std::modf(v,ip);}
int cr__finite(double x){return std::isfinite(x);}
int cr__isnan(double x){return std::isnan(x);}
double cr__CIacos(double x){return std::acos(x);}
double cr__CIasin(double x){return std::asin(x);}
double cr__CIatan(double x){return std::atan(x);}
double cr__CIatan2(double y,double x){return std::atan2(y,x);}
double cr__CIcos(double x){return std::cos(x);}
double cr__CIcosh(double x){return std::cosh(x);}
double cr__CIexp(double x){return std::exp(x);}
double cr__CIfmod(double a,double b){return std::fmod(a,b);}
double cr__CIlog(double x){return std::log(x);}
double cr__CIlog10(double x){return std::log10(x);}
double cr__CIpow(double b,double e){return std::pow(b,e);}
double cr__CIsin(double x){return std::sin(x);}
double cr__CIsinh(double x){return std::sinh(x);}
double cr__CIsqrt(double x){return std::sqrt(x);}
double cr__CItan(double x){return std::tan(x);}
double cr__CItanh(double x){return std::tanh(x);}

// ---------------------------------------------------------------------------
// Tabela de FILE*: o guest tem ponteiros de 32 bits e o host (x86-64/ARM64)
// usa 48+ bits, entao devolver o FILE* cru truncava e quebrava todo o stdio.
// O guest recebe um handle pequeno (0xF0000000+) e a traducao acontece aqui.
// ---------------------------------------------------------------------------
namespace {
std::mutex g_fileMutex;
std::unordered_map<std::uint32_t, FILE*> g_files;
std::uint32_t g_nextFileHandle = 1;
constexpr std::uint32_t kFileHandleBase = 0xF0000000u;

std::uint32_t FileRawValue(FILE* f) {
    return static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(f));
}

std::uint32_t FileHandleOf(FILE* f) {
    if (!f) return 0;
    std::lock_guard<std::mutex> lk(g_fileMutex);
    const std::uint32_t handle = kFileHandleBase | g_nextFileHandle++;
    g_files[handle] = f;
    return handle;
}

FILE* FileFromHandle(std::uint32_t handle) {
    std::lock_guard<std::mutex> lk(g_fileMutex);
    auto it = g_files.find(handle);
    return it == g_files.end() ? nullptr : it->second;
}

void FileDropHandle(std::uint32_t handle) {
    std::lock_guard<std::mutex> lk(g_fileMutex);
    g_files.erase(handle);
}

// Aceita handle guest e tambem FILE* do host (ex.: stdin/stdout de __iob_func).
FILE* FileResolve(FILE* arg) {
    if (!arg) return nullptr;
    const std::uint32_t raw = FileRawValue(arg);
    if ((raw & 0xFF000000u) == kFileHandleBase) {
        if (FILE* f = FileFromHandle(raw)) return f;
        return nullptr;
    }
    if (reinterpret_cast<std::uintptr_t>(arg) > 0xFFFFFFFFull) return arg;
    return nullptr;
}
} // namespace

extern "C" std::uint32_t Cr_FileHandleForHost(FILE* f) { return FileHandleOf(f); }
extern "C" FILE* Cr_FileResolve(FILE* f) { return FileResolve(f); }

extern "C" FILE* cr_fopen(const char*p,const char*m){return reinterpret_cast<FILE*>(static_cast<std::uintptr_t>(FileHandleOf(std::fopen(p,m))));}
int cr_fclose(FILE*f){FILE* h=FileResolve(f);if(!h)return -1;const int r=std::fclose(h);FileDropHandle(FileRawValue(f));return r;}
size_t cr_fread(void*b,size_t s,size_t n,FILE*f){FILE*h=FileResolve(f);return h?std::fread(b,s,n,h):0;}
size_t cr_fwrite(const void*b,size_t s,size_t n,FILE*f){FILE*h=FileResolve(f);return h?std::fwrite(b,s,n,h):0;}
int cr_fseek(FILE*f,long o,int w){FILE*h=FileResolve(f);return h?std::fseek(h,o,w):-1;}
long cr_ftell(FILE*f){FILE*h=FileResolve(f);return h?std::ftell(h):-1;}
int cr_fflush(FILE*f){FILE*h=FileResolve(f);return h?std::fflush(h):-1;}
int cr_fgetc(FILE*f){FILE*h=FileResolve(f);return h?std::fgetc(h):EOF;}
int cr_getc(FILE*f){FILE*h=FileResolve(f);return h?std::getc(h):EOF;}
int cr_fputc(int c,FILE*f){FILE*h=FileResolve(f);return h?std::fputc(c,h):EOF;}
char* cr_fgets(char*b,int n,FILE*f){FILE*h=FileResolve(f);return h?std::fgets(b,n,h):nullptr;}
int cr_fputs(const char*s,FILE*f){FILE*h=FileResolve(f);return h?std::fputs(s,h):EOF;}
int cr_feof(FILE*f){FILE*h=FileResolve(f);return h?std::feof(h):1;}
int cr_ferror(FILE*f){FILE*h=FileResolve(f);return h?std::ferror(h):1;}
void cr_clearerr(FILE*f){FILE*h=FileResolve(f);if(h)std::clearerr(h);}
int cr_fgetpos(FILE*f,fpos_t*p){FILE*h=FileResolve(f);return h?std::fgetpos(h,p):-1;}
int cr_fsetpos(FILE*f,const fpos_t*p){FILE*h=FileResolve(f);return h?std::fsetpos(h,p):-1;}
int cr_ungetc(int c,FILE*f){FILE*h=FileResolve(f);return h?std::ungetc(c,h):EOF;}
int cr_fscanf(FILE*f,const char*fmt,...){FILE*h=FileResolve(f);if(!h)return EOF;va_list ap;va_start(ap,fmt);int r=vfscanf(h,fmt,ap);va_end(ap);return r;}
int cr_sscanf(const char*s,const char*fmt,...){va_list ap;va_start(ap,fmt);int r=vsscanf(s,fmt,ap);va_end(ap);return r;}
int cr_fprintf(FILE*f,const char*fmt,...){FILE*h=FileResolve(f);if(!h)return -1;va_list ap;va_start(ap,fmt);int r=vfprintf(h,fmt,ap);va_end(ap);return r;}
int cr_printf(const char*fmt,...){va_list ap;va_start(ap,fmt);int r=vprintf(fmt,ap);va_end(ap);return r;}
int cr_setvbuf(FILE*f,char*b,int m,size_t s){FILE*h=FileResolve(f);return h?std::setvbuf(h,b,m,s):-1;}
FILE* cr_freopen(const char*p,const char*m,FILE*f){FILE*h=FileResolve(f);return reinterpret_cast<FILE*>(static_cast<std::uintptr_t>(FileHandleOf(std::freopen(p,m,h))));}
int cr_remove(const char*p){return std::remove(p);}
int cr_rename(const char*a,const char*b){return std::rename(a,b);}
FILE* cr_tmpfile(void){return reinterpret_cast<FILE*>(static_cast<std::uintptr_t>(FileHandleOf(std::tmpfile())));}
char* cr_tmpnam(char*b){return std::tmpnam(b);}
FILE* cr__popen(const char*c,const char*m){return reinterpret_cast<FILE*>(static_cast<std::uintptr_t>(FileHandleOf(popen(c,m))));}
int cr__pclose(FILE*f){FILE*h=FileResolve(f);return h?pclose(h):-1;}
FILE* cr___iob_func(void){static FILE*a[3]={stdin,stdout,stderr};return a[0];}
int cr__lock_file(FILE*f){(void)f;return 0;}
void cr__unlock_file(FILE*f){(void)f;}
int cr__fseeki64(FILE*f,long long o,int w){FILE*h=FileResolve(f);return h?fseeko(h,(off_t)o,w):-1;}
int cr__wfopen_s(FILE**f,const wchar_t*p,const wchar_t*m){(void)p;(void)m;if(f)*f=nullptr;return 1;}
int cr_fopen_s(FILE**f,const char*p,const char*m){if(!f)return 1;FILE*h=std::fopen(p,m);*f=reinterpret_cast<FILE*>(static_cast<std::uintptr_t>(FileHandleOf(h)));return h?0:1;}
int cr_freopen_s(FILE**f,const char*p,const char*m,FILE*old){if(!f)return 1;FILE*h=std::freopen(p,m,FileResolve(old));*f=reinterpret_cast<FILE*>(static_cast<std::uintptr_t>(FileHandleOf(h)));return h?0:1;}

clock_t cr_clock(void){return std::clock();}
time_t cr_time(time_t*t){time_t now=std::time(nullptr);if(t)*t=now;return now;}
time_t cr__time64(time_t*t){return cr_time(t);}
struct tm* cr_gmtime(const time_t*t){return std::gmtime(t);}
struct tm* cr_localtime(const time_t*t){return std::localtime(t);}
struct tm* cr__gmtime64(const time_t*t){return std::gmtime(t);}
struct tm* cr__localtime64(const time_t*t){return std::localtime(t);}
int cr__gmtime64_s(struct tm*r,const time_t*t){struct tm*x=std::gmtime(t);if(!x)return 1;*r=*x;return 0;}
int cr__localtime64_s(struct tm*r,const time_t*t){struct tm*x=std::localtime(t);if(!x)return 1;*r=*x;return 0;}
time_t cr_mktime(struct tm*t){return std::mktime(t);}
time_t cr__mktime64(struct tm*t){return std::mktime(t);}
double cr_difftime(time_t a,time_t b){return std::difftime(a,b);}
double cr__difftime64(time_t a,time_t b){return std::difftime(a,b);}
size_t cr_strftime(char*b,size_t n,const char*f,const struct tm*t){return std::strftime(b,n,f,t);}
char* cr_ctime(const time_t*t){return std::ctime(t);}
char* cr_asctime(const struct tm*t){return std::asctime(t);}

char* cr_getenv(const char*n){return std::getenv(n);}
char* cr_setlocale(int c,const char*l){(void)c;if(!l)return (char*)"C";return (char*)"C";}
struct lconv* cr_localeconv(void){static struct lconv lc;return &lc;}
void* cr__create_locale(int c,const char*l){(void)c;(void)l;return (void*)1;}
void cr__free_locale(void*loc){(void)loc;}
int cr__configthreadlocale(int p){(void)p;return 0;}
unsigned int cr__controlfp_s(unsigned int*cur,unsigned int nw,unsigned int mask){(void)cur;(void)nw;(void)mask;return 0;}

int cr__purecall(void){return 0;}
void cr__amsg_exit(int c){(void)c;}
void cr__cexit(void){}
void cr__exit(int c){_exit(c);}
int cr__onexit(int (*fn)(void)){(void)fn;return 0;}
int cr_atexit(void (*fn)(void)){return std::atexit(fn);}
void cr_exit(int c){std::exit(c);}
void cr_abort(void){std::abort();}
int cr__set_app_type(int t){(void)t;return 0;}
int cr___setusermatherr(int (*f)(void*)){(void)f;return 0;}
void cr__invoke_watson(const wchar_t*e,const wchar_t*f,const wchar_t*c,unsigned int l,size_t r){(void)e;(void)f;(void)c;(void)l;(void)r;abort();}
int cr__XcptFilter(unsigned long e,void*ctx){(void)e;(void)ctx;return 0;}
void cr__lock(int n){(void)n;}
void cr__unlock(int n){(void)n;}
int cr__get_errno(int*e){if(e)*e=errno;return 0;}
void* cr__errno(void){return &errno;}
int cr__ismbblead(unsigned int c){(void)c;return 0;}
int cr___getmainargs(int*argc,char***argv,char***envp,int expand,void*si){
    (void)expand;(void)si;static int a=1;static char*v[]={(char*)"pes2017.exe"};static char**e=nullptr;
    if(argc)*argc=a;if(argv)*argv=v;if(envp)*envp=e;return 0;
}
extern int cr___argc; extern char** cr___argv;
int cr___argc=1; char* _argv0="pes2017.exe"; char** cr___argv=(char**)&_argv0;
char* cr__acmdln=(char*)"pes2017.exe";
char* cr__commode=(char*)"";
int cr__fmode=0;
void* cr__HUGE=nullptr;
void cr___set_app_type(int t){(void)t;}
typedef void (*_PVFV)(void);
void cr__initterm(_PVFV*s,_PVFV*e){if(!s||!e)return;for(_PVFV*p=s;p<e;p++)if(*p)(*p)();}
int cr__initterm_e(_PVFV*s,_PVFV*e){cr__initterm(s,e);return 0;}
int cr__setjmp3(void*buf,int ctx){(void)ctx;return setjmp(*reinterpret_cast<jmp_buf*>(buf));}
void cr_longjmp(jmp_buf b,int v){::longjmp(b,v);}
unsigned short cr__byteswap_ushort(unsigned short v){return (unsigned short)((v>>8)|(v<<8));}
unsigned long cr__byteswap_ulong(unsigned long v){return ((v&0xFF)<<24)|((v&0xFF00)<<8)|((v&0xFF0000)>>8)|((v&0xFF000000)>>24);}
unsigned long long cr__byteswap_uint64(unsigned long long v){return ((v&0xFFULL)<<56)|((v&0xFF00ULL)<<40)|((v&0xFF0000ULL)<<24)|((v&0xFF000000ULL)<<8)|((v&0xFF00000000ULL)>>8)|((v&0xFF0000000000ULL)>>24)|((v&0xFF000000000000ULL)>>40)|((v&0xFF00000000000000ULL)>>56);}
void cr_qsort(void*base,size_t n,size_t sz,int (*cmp)(const void*,const void*)){std::qsort(base,n,sz,cmp);}
int cr_rand(void){return std::rand();}
void cr_srand(unsigned s){std::srand(s);}
int cr_system(const char*c){return ::system(c);}
size_t cr_mbstowcs(wchar_t*d,const char*s,size_t n){return std::mbstowcs(d,s,n);}
int cr_mbstowcs_s(size_t*r,wchar_t*d,size_t dn,const char*s,size_t n){size_t c=std::mbstowcs(d,s,(n==(size_t)-1)?dn:n);if(r)*r=c+1;return 0;}
size_t cr_wcstombs(char*d,const wchar_t*s,size_t n){return std::wcstombs(d,s,n);}
int cr_wcstombs_s(size_t*r,char*d,size_t dn,const wchar_t*s,size_t n){size_t c=std::wcstombs(d,s,(n==(size_t)-1)?dn:n);if(r)*r=c+1;return 0;}
size_t cr_wcsncat_s(wchar_t*d,size_t n,const wchar_t*s,size_t cnt){(void)n;(void)cnt;wcscat(d,s);return wcslen(d);}
int cr_wcsncmp(const wchar_t*a,const wchar_t*b,size_t n){return wcsncmp(a,b,n);}
const wchar_t* cr_wcsstr(const wchar_t*h,const wchar_t*n){return wcsstr(h,n);}
int cr_wprintf(const wchar_t*fmt,...){(void)fmt;return 0;}
int cr__except_handler3(void*r,void*f){(void)r;(void)f;return 0;}
int cr__except_handler4_common(void*a,void*b,void*c,void*d){(void)a;(void)b;(void)c;(void)d;return 0;}

struct _beginthreadex_args{unsigned (__stdcall *fn)(void*);void*arg;unsigned*thrd;};
static void* _thrwrap(void*a){_beginthreadex_args*x=(_beginthreadex_args*)a;unsigned r=x->fn(x->arg);if(x->thrd)*x->thrd=(unsigned)pthread_self();free(x);return (void*)(uintptr_t)r;}
uintptr_t cr__beginthreadex(void*sec,unsigned stk,unsigned (__stdcall *fn)(void*),void*arg,unsigned flags,unsigned*thrd){
    (void)sec;(void)stk;(void)flags;_beginthreadex_args*x=(_beginthreadex_args*)malloc(sizeof(*x));x->fn=fn;x->arg=arg;x->thrd=thrd;
    pthread_t t;if(pthread_create(&t,nullptr,_thrwrap,x)!=0){free(x);return 0;}if(thrd)*thrd=(unsigned)t;return (uintptr_t)t;}
void cr__endthreadex(unsigned r){(void)r;pthread_exit((void*)(uintptr_t)r);}

// C++ exception helpers (msvcr)
void* cr_exc_ctor_default(void*p){if(p)*(const char**)p="";return p;}
void* cr_exc_ctor_msg(void*p,const char*const*m){if(p)*(const char**)p=m?*m:"";return p;}
void* cr_exc_ctor_copy(void*p,const void*o){if(p&&o)*(const char**)p=*(const char**)o;return p;}
void cr_exc_dtor(void*p){(void)p;}
const char* cr_exc_what(void*p){if(!p)return "";const char*s=*(const char**)p;return s?s:"";}
void* cr_badcast_ctor_copy(void*p,const void*o){if(p&&o)*(const char**)p=*(const char**)o;return p;}
void* cr_badcast_ctor_msg(void*p,const char*m){if(p)*(const char**)p=m;return p;}
void cr_badcast_dtor(void*p){(void)p;}
void cr_terminate(void){std::abort();}
void cr_typeinfo_dtor(void*p){(void)p;}
void cr_CxxThrowException(void*o,void*ti){(void)o;(void)ti;}
int cr_CxxFrameHandler3(void*a,void*b,void*c,void*d){(void)a;(void)b;(void)c;(void)d;return 0;}
void cr_CxxLongjmpUnwind(void*f){(void)f;}

} // extern C

// ============================== msvcp helpers ===============================
extern "C" {
void* cp_lockit_ctor(void*p,int n){(void)n;(void)p;return p;}
void cp_lockit_dtor(void*p){(void)p;}
void cp_container_dtor(void*p){(void)p;}
void cp_orphan0(void*p){(void)p;}
void cp_orphan12(void*p){(void)p;}
void cp_Xlength_error(const char*m){(void)m;}
void cp_Xout_of_range(const char*m){(void)m;}
void* cp_Fiopen(const char*p,int m,int prot){(void)prot;(void)m;return (void*)fopen(p,"r");}
void* cp_getgloballocale(void){return (void*)1;}
void cp_incref(void*p){(void)p;}
void* cp_decref(void*p){return p;}
void cp_ios_base_dtor(void*p){(void)p;}
short cp_num_max_g(void){return 0x7fff;}
int cp_num_max_h(void){return 0x7fffffff;}
unsigned int cp_num_max_i(void){return 0xffffffffu;}
unsigned long long cp_num_max_k(void){return 0xffffffffffffffffull;}
short cp_num_min_g(void){return 0;}
int cp_num_min_h(void){return 0x80000000;}
unsigned int cp_num_min_i(void){return 0;}
bool cp_uncaught(void){return false;}
void cp_init_streambuf(void*p){(void)p;}
char* cp_pninc(void*p){(void)p;return nullptr;}
bool cp_always_noconv(void*p){(void)p;return true;}
bool cp_ipfx(void*p,bool b){(void)p;(void)b;return true;}
void cp_osfx(void*p){(void)p;}
void cp_clear(void*p,int st,bool b){(void)p;(void)st;(void)b;}
void cp_setstate(void*p,int st,bool b){(void)p;(void)st;(void)b;}
void cp_imbue(void*p,void*loc){(void)p;(void)loc;}
int cp_pbackfail(void*p,int c){(void)p;(void)c;return -1;}
int cp_underflow(void*p){(void)p;return -1;}
int cp_uflow(void*p){(void)p;return -1;}
long long cp_xsgetn(void*p,char*s,long long n){(void)p;(void)s;return n;}
long long cp_xsputn(void*p,const char*s,long long n){(void)p;(void)s;return n;}
long long cp_showmanyc(void*p){(void)p;return 0;}
int cp_sync(void*p){(void)p;return 0;}
void* cp_setbuf(void*p,char*b,long long n){(void)b;(void)n;return p;}
void* cp_getloc_sb(void*p){(void)p;return nullptr;}
void* cp_getloc_ios(void*p){(void)p;return nullptr;}
char* cp_eback(void*p){(void)p;return nullptr;}
char* cp_egptr(void*p){(void)p;return nullptr;}
char* cp_epptr(void*p){(void)p;return nullptr;}
char* cp_pptr(void*p){(void)p;return nullptr;}
int cp_sbumpc(void*p){(void)p;return -1;}
int cp_sgetc(void*p){(void)p;return -1;}
int cp_snextc(void*p){(void)p;return -1;}
int cp_sputc(void*p,int c){(void)p;return c;}
long long cp_sputn(void*p,const char*s,long long n){(void)p;(void)s;return n;}
void* cp_flush(void*p){return p;}
void* cp_read(void*p,char*s,long long n){(void)s;(void)n;return p;}
void* cp_seekg(void*p,long long o,int w){(void)o;(void)w;return p;}
void* cp_streambuf_ctor(void*p){if(p)memset(p,0,64);return p;}
void cp_streambuf_dtor(void*p){(void)p;}
void* cp_ios_ctor(void*p){if(p)memset(p,0,64);return p;}
void cp_ios_dtor(void*p){(void)p;}
void* cp_istream_ctor(void*p,void*sb,bool b){(void)b;if(p)memset(p,0,128);if(p)*(void**)p=sb;return p;}
void cp_istream_dtor(void*p){(void)p;}
void* cp_ostream_ctor(void*p,void*sb,bool b){(void)b;if(p)memset(p,0,128);if(p)*(void**)p=sb;return p;}
void cp_ostream_dtor(void*p){(void)p;}
void* cp_iostream_ctor(void*p,void*sb){if(p)memset(p,0,128);if(p)*(void**)p=sb;return p;}
void cp_iostream_dtor(void*p){(void)p;}
void cp_istream_destructor(void*p){(void)p;}
void* cp_ostream_op_short(void*p,unsigned short v){(void)v;return p;}
void* cp_ostream_op_int(void*p,int v){(void)v;return p;}
void* cp_ostream_op_uint(void*p,unsigned v){(void)v;return p;}
void* cp_ostream_op_float(void*p,float v){(void)v;return p;}
void* cp_ostream_op_double(void*p,double v){(void)v;return p;}
void* cp_ostream_op_ptr(void*p,const void*v){(void)v;return p;}
void* cp_ostream_op_ull(void*p,unsigned long long v){(void)v;return p;}
void* cp_ostream_op_bool(void*p,bool v){(void)v;return p;}
void* cp_ostream_op_manip(void*p,void*f){if(f)((void(*)(void*))f)(p);return p;}
void* cp_ostream_op_iosmanip(void*p,void*f){(void)f;return p;}
void* cp_istream_op_ushort(void*p,unsigned short*v){if(v)*v=0;return p;}
void* cp_istream_op_int(void*p,int*v){if(v)*v=0;return p;}
void* cp_istream_op_uint(void*p,unsigned*v){if(v)*v=0;return p;}
void* cp_istream_op_double(void*p,double*v){if(v)*v=0;return p;}
void* cp_istream_op_ull(void*p,unsigned long long*v){if(v)*v=0;return p;}
void* cp_istream_op_iosmanip(void*p,void*f){(void)f;return p;}
void* cp_ios_op_voidptr(void*p){return (void*)1;}
void* cp_endl(void*p){return p;}
void* cp_setprecision(long long v){static long long x; x=v; return &x;}
void* cp_setw(long long v){static long long x; x=v; return &x;}
char cp_widen(void*p,char c){(void)p;return c;}
int cp_codecvt_in(void*st,const char*f,const char*fl,const char**fn,char*t,char*tl,char**tn){(void)st;size_t n=(size_t)(fl-f);if(n>(size_t)(tl-t))n=(size_t)(tl-t);memcpy(t,f,n);if(fn)*fn=f+n;if(tn)*tn=t+n;return 2;}
int cp_codecvt_out(void*st,const char*f,const char*fl,const char**fn,char*t,char*tl,char**tn){(void)st;size_t n=(size_t)(fl-f);if(n>(size_t)(tl-t))n=(size_t)(tl-t);memcpy(t,f,n);if(fn)*fn=f+n;if(tn)*tn=t+n;return 2;}
int cp_codecvt_unshift(void*st,char*t,char*tl,char**tn){(void)st;(void)t;(void)tl;if(tn)*tn=t;return 2;}
unsigned int cp_getcat_codecvt(void*a,void*b){(void)a;(void)b;return 0;}
unsigned int cp_getcat_ctype(void*a,void*b){(void)a;(void)b;return 0;}
void cp_lock_sb(void*p){(void)p;}
void cp_unlock_sb(void*p){(void)p;}
void cp_setg(void*p,char*a,char*b,char*c){(void)p;(void)a;(void)b;(void)c;}
void cp_setp(void*p,char*a,char*b){(void)p;(void)a;(void)b;}
void cp_vtable_dummy(void){}
}


// generic no-op for unresolved msvcp names (cdecl, caller pops args)
extern "C" void cp_generic(void) {}

// ============================== registros msvcr100 ===========================
#define CRT_EXPORT(realname, cident) \
    static Win32ExportRegistrar _cr_##cident("msvcr100.dll", realname, \
        reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cident, false>::Invoke)))

CRT_EXPORT("memcpy", cr_memcpy);
CRT_EXPORT("memmove", cr_memmove);
CRT_EXPORT("memset", cr_memset);
CRT_EXPORT("memcmp", cr_memcmp);
CRT_EXPORT("memchr", cr_memchr);
CRT_EXPORT("malloc", cr_malloc);
CRT_EXPORT("calloc", cr_calloc);
CRT_EXPORT("realloc", cr_realloc);
CRT_EXPORT("free", cr_free);
CRT_EXPORT("_aligned_malloc", cr_aligned_malloc);
CRT_EXPORT("_aligned_free", cr_aligned_free);
CRT_EXPORT("_aligned_realloc", cr_aligned_realloc);
CRT_EXPORT("strlen", cr_strlen);
CRT_EXPORT("wcslen", cr_wcslen);
CRT_EXPORT("strcpy", cr_strcpy);
CRT_EXPORT("strcat", cr_strcat);
CRT_EXPORT("strcmp", cr_strcmp);
CRT_EXPORT("strncmp", cr_strncmp);
CRT_EXPORT("strchr", cr_strchr);
CRT_EXPORT("strrchr", cr_strrchr);
CRT_EXPORT("strstr", cr_strstr);
CRT_EXPORT("strpbrk", cr_strpbrk);
CRT_EXPORT("strspn", cr_strspn);
CRT_EXPORT("strcspn", cr_strcspn);
CRT_EXPORT("strtok", cr_strtok);
CRT_EXPORT("strcoll", cr_strcoll);
CRT_EXPORT("strxfrm", cr_strxfrm);
CRT_EXPORT("_stricmp", cr_stricmp);
CRT_EXPORT("_strnicmp", cr_strnicmp);
CRT_EXPORT("tolower", cr_tolower);
CRT_EXPORT("toupper", cr_toupper);
CRT_EXPORT("isalnum", cr_isalnum);
CRT_EXPORT("isalpha", cr_isalpha);
CRT_EXPORT("iscntrl", cr_iscntrl);
CRT_EXPORT("isdigit", cr_isdigit);
CRT_EXPORT("islower", cr_islower);
CRT_EXPORT("ispunct", cr_ispunct);
CRT_EXPORT("isspace", cr_isspace);
CRT_EXPORT("isupper", cr_isupper);
CRT_EXPORT("isxdigit", cr_isxdigit);
CRT_EXPORT("strcpy_s", cr_strcpy_s);
CRT_EXPORT("strcat_s", cr_strcat_s);
CRT_EXPORT("strncpy_s", cr_strncpy_s);
CRT_EXPORT("strncat_s", cr_strncat_s);
// removed (variadic/va_list not thunkable): CRT_EXPORT("sprintf_s", cr_sprintf_s);
// removed (variadic/va_list not thunkable): CRT_EXPORT("vsnprintf", cr_vsnprintf);
// removed (variadic/va_list not thunkable): CRT_EXPORT("_vsnprintf", cr__vsnprintf);
// removed (variadic/va_list not thunkable): CRT_EXPORT("_snprintf", cr__snprintf);
// removed (variadic/va_list not thunkable): CRT_EXPORT("swprintf_s", cr_swprintf_s);
// removed (variadic/va_list not thunkable): CRT_EXPORT("_vsnwprintf", cr__vsnwprintf);
// removed (variadic/va_list not thunkable): CRT_EXPORT("_vscprintf_l", cr__vscprintf_l);
// removed (variadic/va_list not thunkable): CRT_EXPORT("_vsnprintf_s", cr__vsnprintf_s);
// removed (variadic/va_list not thunkable): CRT_EXPORT("_vsnprintf_s_l", cr__vsnprintf_s_l);
CRT_EXPORT("atoi", cr_atoi);
CRT_EXPORT("atol", cr_atol);
CRT_EXPORT("strtol", cr_strtol);
CRT_EXPORT("strtoul", cr_strtoul);
CRT_EXPORT("_strtoi64", cr__strtoi64);
CRT_EXPORT("_strtoui64", cr__strtoui64);
CRT_EXPORT("_itoa_s", cr__itoa_s);
CRT_EXPORT("_itoa", cr__itoa);
CRT_EXPORT("_ltoa", cr__ltoa);
CRT_EXPORT("_isnan", cr__isnan);
CRT_EXPORT("fopen", cr_fopen);
CRT_EXPORT("fclose", cr_fclose);
CRT_EXPORT("fread", cr_fread);
CRT_EXPORT("fwrite", cr_fwrite);
CRT_EXPORT("fseek", cr_fseek);
CRT_EXPORT("ftell", cr_ftell);
CRT_EXPORT("fflush", cr_fflush);
CRT_EXPORT("fgetc", cr_fgetc);
CRT_EXPORT("getc", cr_getc);
CRT_EXPORT("fputc", cr_fputc);
CRT_EXPORT("fgets", cr_fgets);
CRT_EXPORT("fputs", cr_fputs);
CRT_EXPORT("feof", cr_feof);
CRT_EXPORT("ferror", cr_ferror);
CRT_EXPORT("clearerr", cr_clearerr);
CRT_EXPORT("fgetpos", cr_fgetpos);
CRT_EXPORT("fsetpos", cr_fsetpos);
CRT_EXPORT("ungetc", cr_ungetc);
// removed (variadic/va_list not thunkable): CRT_EXPORT("fscanf", cr_fscanf);
// removed (variadic/va_list not thunkable): CRT_EXPORT("sscanf", cr_sscanf);
// removed (variadic/va_list not thunkable): CRT_EXPORT("fprintf", cr_fprintf);
// removed (variadic/va_list not thunkable): CRT_EXPORT("printf", cr_printf);
// removed (variadic/va_list not thunkable): CRT_EXPORT("sprintf", cr_sprintf);
CRT_EXPORT("setvbuf", cr_setvbuf);
CRT_EXPORT("freopen", cr_freopen);
CRT_EXPORT("remove", cr_remove);
CRT_EXPORT("rename", cr_rename);
CRT_EXPORT("tmpfile", cr_tmpfile);
CRT_EXPORT("tmpnam", cr_tmpnam);
CRT_EXPORT("_popen", cr__popen);
CRT_EXPORT("_pclose", cr__pclose);
CRT_EXPORT("__iob_func", cr___iob_func);
CRT_EXPORT("_lock_file", cr__lock_file);
CRT_EXPORT("_unlock_file", cr__unlock_file);
CRT_EXPORT("_fseeki64", cr__fseeki64);
CRT_EXPORT("_wfopen_s", cr__wfopen_s);
CRT_EXPORT("fopen_s", cr_fopen_s);
CRT_EXPORT("freopen_s", cr_freopen_s);
CRT_EXPORT("clock", cr_clock);
CRT_EXPORT("time", cr_time);
CRT_EXPORT("_time64", cr__time64);
CRT_EXPORT("gmtime", cr_gmtime);
CRT_EXPORT("localtime", cr_localtime);
CRT_EXPORT("_gmtime64", cr__gmtime64);
CRT_EXPORT("_localtime64", cr__localtime64);
CRT_EXPORT("_gmtime64_s", cr__gmtime64_s);
CRT_EXPORT("_localtime64_s", cr__localtime64_s);
CRT_EXPORT("mktime", cr_mktime);
CRT_EXPORT("_mktime64", cr__mktime64);
CRT_EXPORT("strftime", cr_strftime);
CRT_EXPORT("ctime", cr_ctime);
CRT_EXPORT("asctime", cr_asctime);
CRT_EXPORT("getenv", cr_getenv);
CRT_EXPORT("setlocale", cr_setlocale);
CRT_EXPORT("localeconv", cr_localeconv);
CRT_EXPORT("_create_locale", cr__create_locale);
CRT_EXPORT("_free_locale", cr__free_locale);
CRT_EXPORT("_configthreadlocale", cr__configthreadlocale);
CRT_EXPORT("_controlfp_s", cr__controlfp_s);
CRT_EXPORT("_purecall", cr__purecall);
CRT_EXPORT("_amsg_exit", cr__amsg_exit);
CRT_EXPORT("_cexit", cr__cexit);
CRT_EXPORT("_exit", cr__exit);
CRT_EXPORT("_onexit", cr__onexit);
CRT_EXPORT("atexit", cr_atexit);
CRT_EXPORT("exit", cr_exit);
CRT_EXPORT("abort", cr_abort);
CRT_EXPORT("_set_app_type", cr__set_app_type);
CRT_EXPORT("__setusermatherr", cr___setusermatherr);
CRT_EXPORT("_invoke_watson", cr__invoke_watson);
CRT_EXPORT("_XcptFilter", cr__XcptFilter);
CRT_EXPORT("_lock", cr__lock);
CRT_EXPORT("_unlock", cr__unlock);
CRT_EXPORT("_get_errno", cr__get_errno);
CRT_EXPORT("_errno", cr__errno);
CRT_EXPORT("_ismbblead", cr__ismbblead);
CRT_EXPORT("__getmainargs", cr___getmainargs);
CRT_EXPORT("_initterm", cr__initterm);
CRT_EXPORT("_initterm_e", cr__initterm_e);
CRT_EXPORT("_setjmp3", cr__setjmp3);
CRT_EXPORT("longjmp", cr_longjmp);
CRT_EXPORT("_byteswap_ushort", cr__byteswap_ushort);
CRT_EXPORT("_byteswap_ulong", cr__byteswap_ulong);
CRT_EXPORT("_byteswap_uint64", cr__byteswap_uint64);
CRT_EXPORT("qsort", cr_qsort);
CRT_EXPORT("rand", cr_rand);
CRT_EXPORT("srand", cr_srand);
CRT_EXPORT("system", cr_system);
CRT_EXPORT("mbstowcs", cr_mbstowcs);
CRT_EXPORT("mbstowcs_s", cr_mbstowcs_s);
CRT_EXPORT("wcstombs", cr_wcstombs);
CRT_EXPORT("wcstombs_s", cr_wcstombs_s);
CRT_EXPORT("wcsncat_s", cr_wcsncat_s);
CRT_EXPORT("wcsncmp", cr_wcsncmp);
CRT_EXPORT("wcsstr", cr_wcsstr);
CRT_EXPORT("_except_handler3", cr__except_handler3);
CRT_EXPORT("_except_handler4_common", cr__except_handler4_common);
CRT_EXPORT("_beginthreadex", cr__beginthreadex);
CRT_EXPORT("_endthreadex", cr__endthreadex);

// C++ exception helpers (msvcr) under mangled names
static void reg_msvcr_cpp() {
    Win32_RegisterExport("msvcr100.dll", "??0exception@std@@QAE@ABQBD@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_exc_ctor_msg, false>::Invoke)));
    Win32_RegisterExport("msvcr100.dll", "??0exception@std@@QAE@ABV01@@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_exc_ctor_copy, false>::Invoke)));
    Win32_RegisterExport("msvcr100.dll", "??0exception@std@@QAE@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_exc_ctor_default, false>::Invoke)));
    Win32_RegisterExport("msvcr100.dll", "??1exception@std@@UAE@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_exc_dtor, false>::Invoke)));
    Win32_RegisterExport("msvcr100.dll", "?what@exception@std@@UBEPBDXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_exc_what, false>::Invoke)));
    Win32_RegisterExport("msvcr100.dll", "??0bad_cast@std@@QAE@ABV01@@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_badcast_ctor_copy, false>::Invoke)));
    Win32_RegisterExport("msvcr100.dll", "??0bad_cast@std@@QAE@PBD@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_badcast_ctor_msg, false>::Invoke)));
    Win32_RegisterExport("msvcr100.dll", "??1bad_cast@std@@UAE@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_badcast_dtor, false>::Invoke)));
    Win32_RegisterExport("msvcr100.dll", "?terminate@@YAXXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_terminate, false>::Invoke)));
    Win32_RegisterExport("msvcr100.dll", "?_type_info_dtor_internal_method@type_info@@QAEXXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_typeinfo_dtor, false>::Invoke)));
    Win32_RegisterExport("msvcr100.dll", "_CxxThrowException", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_CxxThrowException, false>::Invoke)));
    Win32_RegisterExport("msvcr100.dll", "__CxxFrameHandler3", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_CxxFrameHandler3, false>::Invoke)));
    Win32_RegisterExport("msvcr100.dll", "__CxxLongjmpUnwind", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cr_CxxLongjmpUnwind, false>::Invoke)));
}
static struct _msvcr_cpp_reg { _msvcr_cpp_reg(){ reg_msvcr_cpp(); } } _msvcr_cpp_reg_inst;
static void reg_msvcp_cpp() {
    Win32_RegisterExport("msvcp100.dll", "??0?$basic_ios@DU?$char_traits@D@std@@@std@@IAE@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ios_ctor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??0?$basic_iostream@DU?$char_traits@D@std@@@std@@QAE@PAV?$basic_streambuf@DU?$char_traits@D@std@@@1@@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_iostream_ctor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??0?$basic_istream@DU?$char_traits@D@std@@@std@@QAE@PAV?$basic_streambuf@DU?$char_traits@D@std@@@1@_N@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_istream_ctor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??0?$basic_ostream@DU?$char_traits@D@std@@@std@@QAE@PAV?$basic_streambuf@DU?$char_traits@D@std@@@1@_N@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ostream_ctor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??0?$basic_streambuf@DU?$char_traits@D@std@@@std@@IAE@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_streambuf_ctor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??0_Lockit@std@@QAE@H@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_lockit_ctor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??1?$basic_ios@DU?$char_traits@D@std@@@std@@UAE@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ios_dtor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??1?$basic_iostream@DU?$char_traits@D@std@@@std@@UAE@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_iostream_dtor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??1?$basic_istream@DU?$char_traits@D@std@@@std@@UAE@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_istream_dtor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??1?$basic_ostream@DU?$char_traits@D@std@@@std@@UAE@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ostream_dtor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??1?$basic_streambuf@DU?$char_traits@D@std@@@std@@UAE@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_streambuf_dtor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??1_Container_base12@std@@QAE@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_container_dtor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??1_Lockit@std@@QAE@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_lockit_dtor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??5?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV01@AAG@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_istream_op_ushort, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??5?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV01@AAH@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_istream_op_int, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??5?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV01@AAI@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_istream_op_uint, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??5?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV01@AAN@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_istream_op_double, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??5?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV01@AA_K@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_istream_op_ull, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??5?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV01@P6AAAVios_base@1@AAV21@@Z@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_istream_op_iosmanip, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@G@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ostream_op_short, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@H@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ostream_op_int, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@I@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ostream_op_uint, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@M@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ostream_op_float, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@N@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ostream_op_double, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@P6AAAV01@AAV01@@Z@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ostream_op_manip, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@P6AAAVios_base@1@AAV21@@Z@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ostream_op_iosmanip, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@PBX@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ostream_op_ptr, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@_K@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ostream_op_ull, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@_N@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ostream_op_bool, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??Bios_base@std@@QBEPAXXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ios_op_voidptr, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??_7?$basic_ios@DU?$char_traits@D@std@@@std@@6B@", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_generic, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??_7?$basic_istream@DU?$char_traits@D@std@@@std@@6B@", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_generic, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??_7?$basic_ostream@DU?$char_traits@D@std@@@std@@6B@", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_generic, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??_7ios_base@std@@6B@", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_generic, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "??_D?$basic_istream@DU?$char_traits@D@std@@@std@@QAEXXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_istream_destructor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_BADOFF@std@@3_JB", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_generic, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Decref@facet@locale@std@@QAEPAV123@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_decref, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Fiopen@std@@YAPAU_iobuf@@PBDHH@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_Fiopen, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Getcat@?$codecvt@DDH@std@@SAIPAPBVfacet@locale@2@PBV42@@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_getcat_codecvt, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Getcat@?$ctype@D@std@@SAIPAPBVfacet@locale@2@PBV42@@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_getcat_ctype, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Getgloballocale@locale@std@@CAPAV_Locimp@12@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_getgloballocale, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Id_cnt@id@locale@std@@0HA", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_generic, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Incref@facet@locale@std@@QAEXXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_incref, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Init@?$basic_streambuf@DU?$char_traits@D@std@@@std@@IAEXXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_init_streambuf, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Ios_base_dtor@ios_base@std@@CAXPAV12@@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ios_base_dtor, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Ipfx@?$basic_istream@DU?$char_traits@D@std@@@std@@QAE_N_N@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_ipfx, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Lock@?$basic_streambuf@DU?$char_traits@D@std@@@std@@UAEXXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_lock_sb, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Orphan_all@_Container_base0@std@@QAEXXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_orphan0, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Orphan_all@_Container_base12@std@@QAEXXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_orphan12, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Osfx@?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEXXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_osfx, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Pninc@?$basic_streambuf@DU?$char_traits@D@std@@@std@@IAEPADXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_pninc, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Unlock@?$basic_streambuf@DU?$char_traits@D@std@@@std@@UAEXXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_unlock_sb, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Xlength_error@std@@YAXPBD@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_Xlength_error, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?_Xout_of_range@std@@YAXPBD@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_Xout_of_range, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?always_noconv@codecvt_base@std@@QBE_NXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_always_noconv, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?clear@?$basic_ios@DU?$char_traits@D@std@@@std@@QAEXH_N@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_clear, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?eback@?$basic_streambuf@DU?$char_traits@D@std@@@std@@IBEPADXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_eback, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?egptr@?$basic_streambuf@DU?$char_traits@D@std@@@std@@IBEPADXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_egptr, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?endl@std@@YAAAV?$basic_ostream@DU?$char_traits@D@std@@@1@AAV21@@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_endl, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?epptr@?$basic_streambuf@DU?$char_traits@D@std@@@std@@IBEPADXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_epptr, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?flush@?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV12@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_flush, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?getloc@?$basic_streambuf@DU?$char_traits@D@std@@@std@@QBE?AVlocale@2@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_getloc_sb, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?getloc@ios_base@std@@QBE?AVlocale@2@XZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_getloc_ios, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?id@?$codecvt@DDH@std@@2V0locale@2@A", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_generic, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?id@?$ctype@D@std@@2V0locale@2@A", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_generic, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?imbue@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAEXABVlocale@2@@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_imbue, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?in@?$codecvt@DDH@std@@QBEHAAHPBD1AAPBDPAD3AAPAD@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_codecvt_in, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?max@?$numeric_limits@G@std@@SAGXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_num_max_g, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?max@?$numeric_limits@H@std@@SAHXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_num_max_h, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?max@?$numeric_limits@I@std@@SAIXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_num_max_i, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?max@?$numeric_limits@_K@std@@SA_KXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_num_max_k, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?min@?$numeric_limits@G@std@@SAGXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_num_min_g, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?min@?$numeric_limits@H@std@@SAHXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_num_min_h, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?min@?$numeric_limits@I@std@@SAIXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_num_min_i, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?out@?$codecvt@DDH@std@@QBEHAAHPBD1AAPBDPAD3AAPAD@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_codecvt_out, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?pbackfail@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAEHH@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_pbackfail, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?pptr@?$basic_streambuf@DU?$char_traits@D@std@@@std@@IBEPADXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_pptr, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?read@?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV12@PAD_J@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_read, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?sbumpc@?$basic_streambuf@DU?$char_traits@D@std@@@std@@QAEHXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_sbumpc, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?seekg@?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV12@_JH@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_seekg, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?setbuf@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAEPAV12@PAD_J@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_setbuf, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?setg@?$basic_streambuf@DU?$char_traits@D@std@@@std@@IAEXPAD00@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_setg, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?setp@?$basic_streambuf@DU?$char_traits@D@std@@@std@@IAEXPAD0@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_setp, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?setprecision@std@@YA?AU?$_Smanip@_J@1@_J@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_setprecision, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?setstate@?$basic_ios@DU?$char_traits@D@std@@@std@@QAEXH_N@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_setstate, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?setw@std@@YA?AU?$_Smanip@_J@1@_J@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_setw, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?sgetc@?$basic_streambuf@DU?$char_traits@D@std@@@std@@QAEHXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_sgetc, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?showmanyc@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAE_JXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_showmanyc, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?snextc@?$basic_streambuf@DU?$char_traits@D@std@@@std@@QAEHXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_snextc, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?sputc@?$basic_streambuf@DU?$char_traits@D@std@@@std@@QAEHD@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_sputc, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?sputn@?$basic_streambuf@DU?$char_traits@D@std@@@std@@QAE_JPBD_J@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_sputn, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?sync@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAEHXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_sync, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?uflow@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAEHXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_uflow, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?uncaught_exception@std@@YA_NXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_uncaught, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?underflow@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAEHXZ", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_underflow, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?unshift@?$codecvt@DDH@std@@QBEHAAHPAD1AAPAD@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_codecvt_unshift, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?widen@?$basic_ios@DU?$char_traits@D@std@@@std@@QBEDD@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_widen, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?xsgetn@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAE_JPAD_J@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_xsgetn, false>::Invoke)));
    Win32_RegisterExport("msvcp100.dll", "?xsputn@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAE_JPBD_J@Z", reinterpret_cast<void*>(static_cast<GuestThunkFn>(&GuestThunk<&cp_xsputn, false>::Invoke)));
}
static struct _msvcp_cpp_reg { _msvcp_cpp_reg(){ reg_msvcp_cpp(); } } _msvcp_cpp_reg_inst;
