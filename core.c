// 编译器每次进程处理一个源文件。各阶段共享下方的表，计数器从零开始，源码行列从 1 开始。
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
int symsize(int ct) { return ct == CT_FLOAT ? 8 : 4; }
const char *ctname(int ct) { return ct == CT_FLOAT ? "float" : ct == CT_CHAR ? "char" : "int"; }
// IR 以文本保存立即数。即使值恰好等于整数，也要把 double 的 2 写成 2.0，
// 否则之后仅凭操作数文本区分类型时，会把它当作整数。
void fmtfimm(char *out, double v) {
    sprintf(out, "%.17g", v);
    if (!strpbrk(out, ".eE")) strcat(out, ".0");
}
// 各阶段提供出错位置和具体原因。诊断写入 stderr，避免混入正常输出；首个错误即终止编译。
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
// 以二进制方式读取，避免 Windows 文本模式转换换行，
// 导致实际字节数与文件长度不一致。
char *readfile(const char *p)
{
    FILE *f = fopen(p, "rb");
    if (!f)
    {
        perror(p);
        exit(1);
    }
    // 先量出文件长度，再回到开头读取。额外的一个字节用于让 lex 识别输入结束。
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *b = (char *)malloc((size_t)n + 1);
    if (!b)
    {
        perror("malloc");
        exit(1);
    }
    // 读不满时直接报错，不能把截断的源码当作完整程序交给词法分析器。
    if (fread(b, 1, (size_t)n, f) != (size_t)n)
    {
        perror("read");
        exit(1);
    }
    b[n] = 0;
    fclose(f);
    return b;
}
