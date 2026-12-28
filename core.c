#include "compiler.h"
Token ts[MAXTOK];
int nt, pos, line = 1, col = 1;
char *src;
const char *path;
Node nodes[MAXN];
int nn;
Sym syms[MAXSYM];
int nsym, depth, slots;
Quad qs[MAXQ];
int nq, temps, labels;
void failat(int l, int c, const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "%s:%d:%d: error: ", path ? path : "<input>", l, c);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(1);
}
char *readfile(const char *p)
{
    FILE *f = fopen(p, "rb");
    if (!f)
    {
        perror(p);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *b = (char *)malloc((size_t)n + 1);
    if (!b)
    {
        perror("malloc");
        exit(1);
    }
    if (fread(b, 1, (size_t)n, f) != (size_t)n)
    {
        perror("read");
        exit(1);
    }
    b[n] = 0;
    fclose(f);
    return b;
}
