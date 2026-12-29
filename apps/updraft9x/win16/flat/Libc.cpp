#include "Block.h"
#include "Export.h"
#include "Exports.h"
#include "Files.h"
#include "Near.h"
#include "Object.h"
#include "Out.h"
#include "Piece.h"

// What the programs take from CRTDLL.DLL, which comes with Win32s and NT only.

#include <cctype>
#include <cerrno>
#include <clocale>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>

using namespace updraft::win16;

namespace
{

Piece* s_pieces = nullptr;
int s_errno = 0;

std::size_t sizeOf(const Block* b)
{
    return b->size & ~std::size_t(7);
}

Block* after(Block* b)
{
    return reinterpret_cast<Block*>(reinterpret_cast<char*>(b) + sizeOf(b));
}

Block* firstOf(Piece* p)
{
    return reinterpret_cast<Block*>(p + 1);
}

Piece* grow(std::size_t need)
{
    const std::size_t least = 512 * 1024;
    const std::size_t size = ((need + 64 > least ? need + 64 : least) + 4095) & ~std::size_t(4095);
    auto* p = static_cast<Piece*>(Near::memory(size));

    if (!p)
    {
        return nullptr;
    }

    Block* b = firstOf(p);

    p->size = size;
    p->next = s_pieces;
    p->free = b;
    b->before = nullptr;
    b->size = (size - sizeof(Piece) - sizeof(Block)) & ~std::size_t(7);

    Block* end = after(b);
    end->size = 1;
    end->before = b;

    s_pieces = p;
    return p;
}

void* take(Block* b, std::size_t need)
{
    const std::size_t rest = sizeOf(b) - need;
    if (rest >= 32)
    {
        b->size = need;

        Block* other = after(b);
        other->size = rest;
        other->before = b;

        after(other)->before = other;
    }

    b->size |= 1;
    return b + 1;
}

FILE s_files[32];

int flags(const char* how, bool* make)
{
    *make = *how != 'r';
    const bool both = std::strchr(how, '+') != nullptr;

    return both ? 2 : *how == 'r' ? 0 : 1;
}

int push(FILE* f)
{
    const int n = int(f->_ptr - f->_base);

    if (!(f->_flag & _IOWRT) || n <= 0)
    {
        return 0;
    }

    const int written = Files::write(f->_file, f->_base, unsigned(n));

    f->_ptr = f->_base;

    if (written != n)
    {
        f->_flag |= _IOERR;
        return EOF;
    }

    return 0;
}

int fill(FILE* f)
{
    f->_bufsiz = Files::read(f->_file, f->_base, BUFSIZ * 8);
    f->_ptr = f->_base;

    if (f->_bufsiz <= 0)
    {
        f->_flag |= f->_bufsiz < 0 ? _IOERR : _IOEOF;
        f->_bufsiz = 0;
        return 0;
    }

    return f->_bufsiz;
}

long left(const FILE* f)
{
    return f->_flag & _IOREAD ? long(f->_base + f->_bufsiz - f->_ptr) : 0;
}

FILE* setUp(int file, const char* how)
{
    for (FILE& f : s_files)
    {
        if (f._flag)
        {
            continue;
        }

        f._file = file;
        f._base = f._ptr = static_cast<char*>(malloc(BUFSIZ * 8));
        f._bufsiz = 0;
        f._cnt = 0;
        f._flag = std::strchr(how, '+') ? _IORW
                  : *how == 'r'         ? _IOREAD | 0x100
                                        : _IOWRT | 0x100; // 0x100: only that way
        return f._base ? &f : nullptr;
    }

    return nullptr;
}

bool isLeap(int y)
{
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

long daysTo(int year, int month) // from 1970; month from 0
{
    static const short before[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    const long y = year - 1;

    return (year - 1970) * 365L + (y / 4 - y / 100 + y / 400) - 477 + before[month] + (month > 1 && isLeap(year));
}

long zone() // seconds west of Greenwich, from TZ=EST5
{
    const char* z = getenv("TZ");

    if (!z)
    {
        return 0;
    }

    while (std::isalpha(static_cast<unsigned char>(*z)))
    {
        ++z;
    }

    return atoi(z) * 3600L;
}

}

extern "C"
{
    int __mb_cur_max_dll = 1;
    char* _acmdln_dll = nullptr;
    int _commode_dll = 0;
    int _fmode_dll = 0;

    void* malloc(size_t n)
    {
        const std::size_t need = (n + sizeof(Block) + 15) & ~std::size_t(7);

        for (Piece* p = s_pieces; p; p = p->next)
        {
            bool passed = false;
            for (Block* b = p->free; b->size != 1; b = after(b))
            {
                if (b->size & 1)
                {
                    continue;
                }

                if (!passed)
                {
                    p->free = b;
                    passed = true;
                }

                if (sizeOf(b) >= need)
                {
                    return take(b, need);
                }
            }
        }

        Piece* p = grow(need + sizeof(Piece) + 2 * sizeof(Block));

        return p ? take(p->free, need) : nullptr;
    }

    void free(void* at)
    {
        if (!at)
        {
            return;
        }

        Block* b = static_cast<Block*>(at) - 1;
        b->size &= ~std::size_t(1);

        Block* next = after(b);
        if (!(next->size & 1))
        {
            b->size += next->size;
            after(b)->before = b;
        }

        if (b->before && !(b->before->size & 1))
        {
            b->before->size += b->size;
            b = b->before;
            after(b)->before = b;
        }

        for (Piece* p = s_pieces; p; p = p->next)
        {
            if (reinterpret_cast<char*>(b) > reinterpret_cast<char*>(p) &&
                reinterpret_cast<char*>(b) < reinterpret_cast<char*>(p) + p->size)
            {
                const bool gone = p->free > b && p->free < after(b);
                if (b < p->free || gone)
                {
                    p->free = b;
                }

                return;
            }
        }
    }

    void* calloc(size_t n, size_t size)
    {
        if (size && n > ~size_t(0) / size)
        {
            return nullptr;
        }

        void* out = malloc(n * size);

        return out ? memset(out, 0, n * size) : nullptr;
    }

    void* realloc(void* at, size_t n)
    {
        if (!at)
        {
            return malloc(n);
        }

        const size_t had = sizeOf(static_cast<Block*>(at) - 1) - sizeof(Block);

        if (n && n <= had)
        {
            return at;
        }

        void* out = n ? malloc(n) : nullptr;

        if (out)
        {
            memcpy(out, at, had < n ? had : n);
        }

        if (out || !n)
        {
            free(at);
        }

        return out;
    }

    void* memcpy(void* to, const void* from, size_t n)
    {
        void* out = to;
        size_t four = n / 4;
        asm volatile("rep movsl" : "+D"(to), "+S"(from), "+c"(four)::"memory");

        n &= 3;

        asm volatile("rep movsb" : "+D"(to), "+S"(from), "+c"(n)::"memory");

        return out;
    }

    void* memmove(void* to, const void* from, size_t n)
    {
        auto* a = static_cast<char*>(to);
        auto* b = static_cast<const char*>(from);

        if (a <= b || a >= b + n)
        {
            return memcpy(to, from, n);
        }

        asm volatile("std\n rep movsb\n cld" : "+D"(a += n - 1), "+S"(b += n - 1), "+c"(n)::"memory");

        return to;
    }

    void* memset(void* to, int c, size_t n)
    {
        void* out = to;
        asm volatile("rep stosb" : "+D"(to), "+c"(n) : "a"(c) : "memory");

        return out;
    }

    int memcmp(const void* a, const void* b, size_t n)
    {
        auto* x = static_cast<const unsigned char*>(a);
        auto* y = static_cast<const unsigned char*>(b);
        for (; n; --n, ++x, ++y)
        {
            if (*x != *y)
            {
                return *x < *y ? -1 : 1;
            }
        }

        return 0;
    }

    void*(memchr)(const void* s, int c, size_t n)
    {
        auto* x = static_cast<const unsigned char*>(s);
        for (; n; --n, ++x)
        {
            if (*x == static_cast<unsigned char>(c))
            {
                return const_cast<unsigned char*>(x);
            }
        }

        return nullptr;
    }

    size_t strlen(const char* s)
    {
        const char* e = s;

        while (*e)
        {
            ++e;
        }

        return size_t(e - s);
    }

    size_t wcslen(const wchar_t* s)
    {
        const wchar_t* e = s;

        while (*e)
        {
            ++e;
        }

        return size_t(e - s);
    }

    char*(strchr)(const char* s, int c)
    {
        for (;; ++s)
        {
            if (*s == char(c))
            {
                return const_cast<char*>(s);
            }

            if (!*s)
            {
                return nullptr;
            }
        }
    }

    char*(strrchr)(const char* s, int c)
    {
        const char* out = nullptr;
        for (;; ++s)
        {
            if (*s == char(c))
            {
                out = s;
            }

            if (!*s)
            {
                return const_cast<char*>(out);
            }
        }
    }

    int strcmp(const char* a, const char* b)
    {
        while (*a && *a == *b)
        {
            ++a, ++b;
        }

        return int(static_cast<unsigned char>(*a)) - static_cast<unsigned char>(*b);
    }

    int strncmp(const char* a, const char* b, size_t n)
    {
        for (; n && *a && *a == *b; --n)
        {
            ++a, ++b;
        }

        return n ? int(static_cast<unsigned char>(*a)) - static_cast<unsigned char>(*b) : 0;
    }

    char* strcpy(char* a, const char* b)
    {
        char* out = a;

        while ((*a++ = *b++))
        {
        }

        return out;
    }

    char* strcat(char* a, const char* b)
    {
        strcpy(a + strlen(a), b);
        return a;
    }

    char*(strstr)(const char* a, const char* b)
    {
        const size_t n = strlen(b);
        for (;; ++a)
        {
            if (!strncmp(a, b, n))
            {
                return const_cast<char*>(a);
            }

            if (!*a)
            {
                return nullptr;
            }
        }
    }

    int strcoll(const char* a, const char* b)
    {
        return strcmp(a, b);
    }

    size_t strxfrm(char* to, const char* from, size_t n)
    {
        const size_t all = strlen(from);

        if (n)
        {
            const size_t some = all < n - 1 ? all : n - 1;

            memcpy(to, from, some);
            to[some] = 0;
        }

        return all;
    }

    int wcscoll(const wchar_t* a, const wchar_t* b)
    {
        while (*a && *a == *b)
        {
            ++a, ++b;
        }

        return int(*a) - int(*b);
    }

    size_t wcsxfrm(wchar_t* to, const wchar_t* from, size_t n)
    {
        size_t all = 0;

        for (; from[all]; ++all)
        {
            if (all < n)
            {
                to[all] = from[all];
            }
        }

        if (all < n)
        {
            to[all] = 0;
        }

        return all;
    }

    size_t wcsftime(wchar_t* to, size_t n, const wchar_t*, const struct tm*)
    {
        if (n)
        {
            *to = 0;
        }

        return 0;
    }

    int isdigit(int c)
    {
        return c >= '0' && c <= '9';
    }

    int isupper(int c)
    {
        return c >= 'A' && c <= 'Z';
    }

    int islower(int c)
    {
        return c >= 'a' && c <= 'z';
    }

    int isalpha(int c)
    {
        return isupper(c) || islower(c);
    }

    int isalnum(int c)
    {
        return isalpha(c) || isdigit(c);
    }

    int isspace(int c)
    {
        return c == ' ' || (c >= 9 && c <= 13);
    }

    int tolower(int c)
    {
        return isupper(c) ? c + 32 : c;
    }

    int toupper(int c)
    {
        return islower(c) ? c - 32 : c;
    }

    wint_t towlower(wint_t c)
    {
        return c < 128 ? wint_t(tolower(c)) : c;
    }

    wint_t towupper(wint_t c)
    {
        return c < 128 ? wint_t(toupper(c)) : c;
    }

    int iswctype(wint_t c, wctype_t kind)
    {
        const int k = c > 127 ? 0
                              : (isupper(c) ? 1 : 0) | (islower(c) ? 2 : 0) | (isdigit(c) ? 4 : 0) |
                                    (isspace(c) ? 8 : 0) | (isalpha(c) ? 0x100 : 0);

        return k & kind;
    }

    unsigned long strtoul(const char* s, char** end, int base)
    {
        const char* from = s;

        while (isspace(*s))
        {
            ++s;
        }

        const bool minus = *s == '-';

        if (*s == '-' || *s == '+')
        {
            ++s;
        }

        if ((base == 0 || base == 16) && *s == '0' && (s[1] | 32) == 'x')
        {
            s += 2;
            base = 16;
        }

        if (base == 0)
        {
            base = *s == '0' ? 8 : 10;
        }

        unsigned long out = 0;
        bool any = false;
        bool much = false;

        for (;; ++s)
        {
            const int d = isdigit(*s) ? *s - '0' : isalpha(*s) ? (*s | 32) - 'a' + 10 : 99;

            if (d >= base)
            {
                break;
            }

            any = true;
            much |= out > (~0ul - d) / base;
            out = out * base + d;
        }

        if (end)
        {
            *end = const_cast<char*>(any ? s : from);
        }

        if (much)
        {
            s_errno = ERANGE;
            return ~0ul;
        }

        return minus ? 0 - out : out;
    }

    long strtol(const char* s, char** end, int base)
    {
        const char* at = s;

        while (isspace(*at))
        {
            ++at;
        }

        const bool minus = *at == '-';
        const unsigned long n = strtoul(s, end, base);

        if (minus ? (0 - n) > 0x80000000ul && n != 0 : n > 0x7ffffffful)
        {
            s_errno = ERANGE;
            return minus ? long(0x80000000) : 0x7fffffff;
        }

        return long(n);
    }

    int atoi(const char* s)
    {
        return int(strtol(s, nullptr, 10));
    }

    int* _errno(void)
    {
        return &s_errno;
    }

    char* strerror(int)
    {
        static char text[] = "error";

        return text;
    }

    char* getenv(const char* name)
    {
        static char* all = nullptr;

        if (!all)
        {
            all = static_cast<char*>(Near::flat(K16("GETDOSENVIRONMENT")()));
        }

        const size_t n = strlen(name);
        for (char* e = all; *e; e += strlen(e) + 1)
        {
            size_t i = 0;

            while (i < n && toupper(e[i]) == toupper(name[i]))
            {
                ++i;
            }

            if (i == n && e[n] == '=')
            {
                return e + n + 1;
            }
        }

        return nullptr;
    }

    FILE* fopen(const char* path, const char* how)
    {
        bool make = false;
        const int access = flags(how, &make);
        int file = -1;

        if (*how == 'a')
        {
            file = Files::open(path, 2, false);
        }

        if (file < 0)
        {
            file = Files::open(path, access, make);
        }

        if (file < 0)
        {
            s_errno = GetLastError() == ERROR_ACCESS_DENIED ? EACCES : ENOENT;
            return nullptr;
        }

        if (*how == 'a')
        {
            Files::seek(file, 0, 2);
        }

        return setUp(file, how);
    }

    FILE* _fdopen(int file, const char* how)
    {
        return setUp(file, how);
    }

    int _fileno(FILE* f)
    {
        return f->_file;
    }

    int fflush(FILE* f)
    {
        int bad = 0;
        if (!f)
        {
            for (FILE& one : s_files)
            {
                if (one._flag)
                {
                    bad |= push(&one);
                }
            }

            return bad;
        }

        return push(f);
    }

    int fclose(FILE* f)
    {
        if (!f || !f->_flag)
        {
            return EOF;
        }

        const int bad = push(f) | (f->_flag & _IOERR ? EOF : 0);

        if (f->_file > 2)
        {
            Files::close(f->_file);
        }

        free(f->_base);
        f->_flag = 0;
        f->_base = f->_ptr = nullptr;
        return bad;
    }

    size_t fread(void* to, size_t size, size_t count, FILE* f)
    {
        const size_t all = size * count;
        size_t got = 0;

        if (f->_flag & 0x100 ? f->_flag & _IOWRT : 0)
        {
            f->_flag |= _IOERR;
            return 0;
        }

        if (f->_flag & _IOWRT)
        {
            push(f);
            f->_flag &= ~_IOWRT;
            f->_ptr = f->_base;
            f->_bufsiz = 0;
        }

        f->_flag |= _IOREAD;

        while (got < all)
        {
            if (!left(f) && all - got >= BUFSIZ * 8)
            {
                const int n = Files::read(f->_file, static_cast<char*>(to) + got, unsigned(all - got));

                if (n <= 0)
                {
                    f->_flag |= n < 0 ? _IOERR : _IOEOF;
                    break;
                }

                got += size_t(n);
                continue;
            }

            if (!left(f) && !fill(f))
            {
                break;
            }

            const size_t part = size_t(left(f)) < all - got ? size_t(left(f)) : all - got;

            memcpy(static_cast<char*>(to) + got, f->_ptr, part);
            f->_ptr += part;
            got += part;
        }

        return size ? got / size : 0;
    }

    size_t fwrite(const void* from, size_t size, size_t count, FILE* f)
    {
        const size_t all = size * count;
        size_t done = 0;

        if (!f->_base)
        {
            return f->_flag ? 0 : count; // no one sees the standard ones
        }

        if (f->_flag & _IOREAD)
        {
            if (f->_flag & 0x100)
            {
                f->_flag |= _IOERR;
                return 0;
            }

            Files::seek(f->_file, -left(f), 1);
            f->_flag &= ~_IOREAD;
            f->_ptr = f->_base;
        }

        f->_flag |= _IOWRT;

        while (done < all)
        {
            const size_t room = size_t(f->_base + BUFSIZ * 8 - f->_ptr);
            const size_t part = room < all - done ? room : all - done;

            memcpy(f->_ptr, static_cast<const char*>(from) + done, part);
            f->_ptr += part;
            done += part;

            if (f->_ptr == f->_base + BUFSIZ * 8 && push(f))
            {
                break;
            }
        }

        if (f->_cnt == -1)
        {
            push(f);
        }

        return f->_flag & _IOERR ? 0 : count;
    }

    int fseek(FILE* f, long to, int from)
    {
        if (push(f))
        {
            return -1;
        }

        if (from == SEEK_CUR)
        {
            to -= left(f);
        }

        f->_flag &= ~_IOEOF;

        if (!(f->_flag & 0x100))
        {
            f->_flag &= ~(_IOREAD | _IOWRT);
        }

        f->_flag |= f->_flag & 0x100 ? 0 : _IORW;
        f->_ptr = f->_base;
        f->_bufsiz = 0;
        return Files::seek(f->_file, to, from) < 0 ? -1 : 0;
    }

    int ferror(FILE* f)
    {
        return f->_flag & _IOERR;
    }

    int fputc(int c, FILE* f)
    {
        const char one = char(c);

        return fwrite(&one, 1, 1, f) == 1 ? c & 255 : EOF;
    }

    int fputs(const char* s, FILE* f)
    {
        return fwrite(s, 1, strlen(s), f) || !*s ? 0 : EOF;
    }

    int puts(const char* s)
    {
        return fputs(s, &s_files[1]) | fputc('\n', &s_files[1]) ? 0 : 0;
    }

    int setvbuf(FILE* f, char*, int how, size_t)
    {
        if (how == _IONBF)
        {
            f->_cnt = -1;
        }

        return 0;
    }

    int remove(const char* path)
    {
        return DeleteFileA(path) ? 0 : (s_errno = GetLastError() == ERROR_FILE_NOT_FOUND ? ENOENT : EACCES, -1);
    }

    int rename(const char* a, const char* b)
    {
        return MoveFileA(a, b) ? 0 : (s_errno = EACCES, -1);
    }

    int _read(int file, void* to, unsigned n)
    {
        return Files::read(file, to, n);
    }

    int _write(int file, const void* from, unsigned n)
    {
        return Files::write(file, from, n);
    }

    long _lseek(int file, long to, int from)
    {
        return Files::seek(file, to, from);
    }

    int _commit(int file)
    {
        return Files::commit(file) ? 0 : -1;
    }

    int _open_osfhandle(intptr_t handle, int)
    {
        const Object* o = Files::of(HANDLE(handle), Object::File);

        return o ? o->number : -1;
    }

    int _fstat(int file, struct _stat32* to)
    {
        memset(to, 0, sizeof *to);

        const long at = Files::seek(file, 0, 1);

        to->st_size = Files::seek(file, 0, 2);
        Files::seek(file, at, 0);
        to->st_mode = file > 2 ? _S_IFREG | _S_IREAD | _S_IWRITE : _S_IFCHR;
        return 0;
    }

    int crt_vfprintf(FILE* f, const char* how, va_list args)
    {
        Out out =
        {
            f,
            0
        };

        for (; *how; ++how)
        {
            if (*how != '%')
            {
                out.put(*how);
                continue;
            }

            bool leftSide = false;
            bool zero = false;
            bool plus = false;
            bool other = false;

            for (++how;; ++how)
            {
                if (*how == '-')
                {
                    leftSide = true;
                }
                else if (*how == '0')
                {
                    zero = true;
                }
                else if (*how == '+')
                {
                    plus = true;
                }
                else if (*how == '#')
                {
                    other = true;
                }
                else if (*how != ' ')
                {
                    break;
                }
            }

            int width = 0;
            int most = -1;

            if (*how == '*')
            {
                width = va_arg(args, int);
                ++how;
            }

            while (isdigit(*how))
            {
                width = width * 10 + *how++ - '0';
            }

            if (*how == '.')
            {
                most = 0;
                ++how;

                if (*how == '*')
                {
                    most = va_arg(args, int);
                    ++how;
                }

                while (isdigit(*how))
                {
                    most = most * 10 + *how++ - '0';
                }
            }

            bool big = false;

            for (;; ++how)
            {
                if (how[0] == 'I' && how[1] == '6' && how[2] == '4')
                {
                    big = true;
                    how += 2;
                }
                else if (how[0] == 'l' && how[1] == 'l')
                {
                    big = true;
                    ++how;
                }
                else if (*how != 'l' && *how != 'h' && *how != 'z')
                {
                    break;
                }
            }

            if (*how == '%')
            {
                out.put('%');
                continue;
            }

            if (*how == 'c')
            {
                const char c = char(va_arg(args, int));

                out.text(&c, 1, width, leftSide, ' ');
                continue;
            }

            if (*how == 's')
            {
                const char* s = va_arg(args, const char*);

                if (!s)
                {
                    s = "(null)";
                }

                int n = 0;

                while (s[n] && (most < 0 || n < most))
                {
                    ++n;
                }

                out.text(s, n, width, leftSide, ' ');
                continue;
            }

            char text[40];
            int at = sizeof text;
            const bool sign = *how == 'd' || *how == 'i';
            const unsigned base = (*how | 32) == 'x' || *how == 'p' ? 16 : *how == 'o' ? 8 : 10;
            const char* digits = *how == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            long long v = big ? va_arg(args, long long) : sign ? va_arg(args, int) : (long long)va_arg(args, unsigned);
            const bool minus = sign && v < 0;
            unsigned long long u = minus ? 0 - (unsigned long long)v : (unsigned long long)v;
            int count = 0;

            for (; u || count == 0 || count < most; ++count)
            {
                text[--at] = digits[u % base];
                u /= base;

                if (at < 4)
                {
                    break;
                }
            }

            const char lead = minus ? '-' : plus && sign ? '+' : 0;

            if (zero && !leftSide && most < 0)
            {
                while (count + (lead ? 1 : 0) < width && at > 2)
                {
                    text[--at] = '0';
                    ++count;
                }
            }

            if (other && base == 16)
            {
                text[--at] = *how;
                text[--at] = '0';
            }

            if (lead)
            {
                text[--at] = lead;
            }

            out.text(text + at, int(sizeof text) - at, width, leftSide, ' ');
        }

        return out.count;
    }

    int crt_fprintf(FILE* f, const char* how, ...)
    {
        va_list args;

        va_start(args, how);

        const int n = crt_vfprintf(f, how, args);

        va_end(args);
        return n;
    }

    struct lconv* localeconv(void)
    {
        static char point[] = ".";
        static char none[] = "";
        static struct lconv l;
        l.decimal_point = point;
        l.thousands_sep = l.grouping = l.int_curr_symbol = l.currency_symbol = l.mon_decimal_point =
            l.mon_thousands_sep = l.mon_grouping = l.positive_sign = l.negative_sign = none;

        return &l;
    }

    char* setlocale(int, const char* which)
    {
        static char c[] = "C";

        return !which || !*which || !strcmp(which, "C") ? c : nullptr;
    }

    time_t _time32_(time_t* to)
    {
        SYSTEMTIME now;

        GetSystemTime(&now);

        const time_t t = time_t(daysTo(now.wYear, now.wMonth - 1) + now.wDay - 1) * 86400 + now.wHour * 3600 +
                         now.wMinute * 60 + now.wSecond;

        if (to)
        {
            *to = t;
        }

        return t;
    }

    static struct tm* parts(long t)
    {
        static struct tm out;
        const unsigned long u = static_cast<unsigned long>(t);
        long days = long(u / 86400);
        const long rest = long(u % 86400);
        out.tm_hour = rest / 3600;
        out.tm_min = rest / 60 % 60;
        out.tm_sec = rest % 60;
        out.tm_wday = int((days + 4) % 7);
        int year = 1970;

        while (days >= (isLeap(year) ? 366 : 365))
        {
            days -= isLeap(year) ? 366 : 365;
            ++year;
        }

        out.tm_year = year - 1900;
        out.tm_yday = int(days);

        int month = 11;

        while (month > 0 && daysTo(year, month) - daysTo(year, 0) > days)
        {
            --month;
        }

        out.tm_mon = month;
        out.tm_mday = int(days - (daysTo(year, month) - daysTo(year, 0))) + 1;
        out.tm_isdst = 0;
        return &out;
    }

    struct tm* crt_localtime(const long* t)
    {
        return parts(*t - zone());
    }

    long crt_mktime(struct tm* t)
    {
        long month = t->tm_mon;
        long year = t->tm_year + 1900L + (month >= 0 ? month / 12 : -((11 - month) / 12));
        month = (month % 12 + 12) % 12;

        if (year < 1970 || year > 2105)
        {
            return -1;
        }

        const long out =
            (daysTo(int(year), int(month)) + t->tm_mday - 1) * 86400 + t->tm_hour * 3600L + t->tm_min * 60L + t->tm_sec;
        *t = *parts(out);

        return out + zone();
    }

    size_t crt_strftime(char* to, size_t n, const char* how, const struct tm* t)
    {
        static const char days[] = "SunMonTueWedThuFriSat";
        static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
        size_t at = 0;

        const auto put = [&](char c)
        {
            if (at < n)
            {
                to[at] = c;
            }

            ++at;
        };

        const auto two = [&](int v)
        {
            put(char('0' + v / 10 % 10));
            put(char('0' + v % 10));
        };

        for (; *how; ++how)
        {
            if (*how != '%')
            {
                put(*how);
                continue;
            }

            switch (*++how)
            {
            case 'Y':
                two((t->tm_year + 1900) / 100);
                two(t->tm_year % 100);
                break;
            case 'y':
                two(t->tm_year % 100);
                break;
            case 'm':
                two(t->tm_mon + 1);
                break;
            case 'd':
                two(t->tm_mday);
                break;
            case 'H':
                two(t->tm_hour);
                break;
            case 'M':
                two(t->tm_min);
                break;
            case 'S':
                two(t->tm_sec);
                break;
            case 'a':
                for (int i = 0; i < 3; ++i)
                {
                    put(days[t->tm_wday * 3 + i]);
                }

                break;
            case 'b':
                for (int i = 0; i < 3; ++i)
                {
                    put(months[t->tm_mon * 3 + i]);
                }

                break;
            case '%':
                put('%');
                break;
            default:
                break;
            }
        }

        put(0);
        return at <= n ? at - 1 : 0;
    }

    typedef void(__cdecl* Step)(void);
    static Step s_atEnd[64];
    static int s_ends = 0;

    int atexit(Step f)
    {
        if (s_ends == 64)
        {
            return -1;
        }

        s_atEnd[s_ends++] = f;
        return 0;
    }

    void _cexit(void)
    {
        while (s_ends)
        {
            s_atEnd[--s_ends]();
        }

        fflush(nullptr);
    }

    void leave(int code);

    void exit(int code)
    {
        _cexit();
        leave(code);

        for (;;)
        {
        }
    }

    void abort(void)
    {
        MessageBoxA(nullptr, "Updraft had to stop.", "Updraft", MB_OK | MB_ICONSTOP);
        leave(3);

        for (;;)
        {
        }
    }

    void _amsg_exit(int)
    {
        abort();
    }

    void _assert(const char*, const char*, unsigned)
    {
        abort();
    }

    void _initterm(Step* a, Step* b)
    {
        for (; a < b; ++a)
        {
            if (*a)
            {
                (*a)();
            }
        }
    }

    void (*signal(int, void (*)(int)))(int)
    {
        return nullptr;
    }

    int __GetMainArgs(int* count, char*** args, char*** environment, int)
    {
        static char* list[32];
        static char line[320];
        static char* none[1];

        strcpy(line, _acmdln_dll);

        int n = 0;

        for (char* s = line; *s && n < 31;)
        {
            while (*s == ' ')
            {
                ++s;
            }

            if (!*s)
            {
                break;
            }

            const bool quoted = *s == '"';

            if (quoted)
            {
                ++s;
            }

            list[n++] = s;

            while (*s && *s != (quoted ? '"' : ' '))
            {
                ++s;
            }

            if (*s)
            {
                *s++ = 0;
            }
        }

        *count = n;
        *args = list;
        *environment = none;

        return 0;
    }
}

namespace updraft::win16
{

#define CRT(NAME) { #NAME, reinterpret_cast<const void*>(&NAME) }
#define CRT_CHAR(NAME) { #NAME, reinterpret_cast<const void*>(static_cast<char* (*)(const char*, int)>(&NAME)) }
static const Export s_crt[] =
{
    CRT(__GetMainArgs),
    CRT(__mb_cur_max_dll),
    CRT(_acmdln_dll),
    CRT(_amsg_exit),
    CRT(_assert),
    CRT(_cexit),
    CRT(_commit),
    CRT(_commode_dll),
    CRT(_errno),
    CRT(_fdopen),
    CRT(_fileno),
    CRT(_fmode_dll),
    {
        "_fstat",
        reinterpret_cast<const void*>(static_cast<int (*)(int, struct _stat32*)>(&_fstat))
    },
    CRT(_initterm),
    {
        "_iob",
        s_files
    },
    CRT(_lseek),
    CRT(_open_osfhandle),
    CRT(_read),
    CRT(_write),
    CRT(abort),
    CRT(atexit),
    CRT(atoi),
    CRT(calloc),
    CRT(exit),
    CRT(fclose),
    CRT(ferror),
    CRT(fflush),
    CRT(fopen),
    {
        "fprintf",
        reinterpret_cast<const void*>(&crt_fprintf)
    },
    CRT(fputc),
    CRT(fputs),
    CRT(fread),
    CRT(free),
    CRT(fseek),
    CRT(fwrite),
    CRT(getenv),
    CRT(isalnum),
    CRT(isdigit),
    CRT(islower),
    CRT(isspace),
    CRT(isupper),
    CRT(iswctype),
    CRT(localeconv),
    {
        "localtime",
        reinterpret_cast<const void*>(&crt_localtime)
    },
    CRT(malloc),
    {
        "memchr",
        reinterpret_cast<const void*>(static_cast<void* (*)(const void*, int, size_t)>(&memchr))
    },
    CRT(memcmp),
    CRT(memcpy),
    CRT(memmove),
    CRT(memset),
    {
        "mktime",
        reinterpret_cast<const void*>(&crt_mktime)
    },
    CRT(puts),
    CRT(realloc),
    CRT(remove),
    CRT(rename),
    CRT(setlocale),
    CRT(setvbuf),
    CRT(signal),
    CRT_CHAR(strchr),
    CRT(strcmp),
    CRT(strcoll),
    CRT(strerror),
    {
        "strftime",
        reinterpret_cast<const void*>(&crt_strftime)
    },
    CRT(strlen),
    CRT(strncmp),
    {
        "strstr",
        reinterpret_cast<const void*>(static_cast<char* (*)(const char*, const char*)>(&strstr))
    },
    CRT(strtol),
    CRT(strtoul),
    CRT(strxfrm),
    {
        "time",
        reinterpret_cast<const void*>(&_time32_)
    },
    CRT(tolower),
    CRT(towlower),
    CRT(towupper),
    {
        "vfprintf",
        reinterpret_cast<const void*>(&crt_vfprintf)
    },
    CRT(wcscoll),
    CRT(wcsftime),
    CRT(wcslen),
    CRT(wcsxfrm)
};

const Exports kCrt =
{
    "CRTDLL",
    s_crt,
    sizeof s_crt / sizeof *s_crt
};

void standardFiles()
{
    for (int i = 0; i < 3; ++i)
    {
        s_files[i]._flag = i ? _IOWRT : _IOREAD;
        s_files[i]._file = i;
        s_files[i]._flag |= 0x100;
    }
}

} // namespace updraft::win16
