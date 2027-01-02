// 将 qs 翻译成 Windows x86-64 汇编。
// 整数按 32 位读写，地址和栈指针使用 64 位寄存器。
#include "compiler.h"
// 两类结果分别分配。保留 eax/ecx/edx 和 xmm0/xmm1 用于计算与传参。
// 非空项表示最新结果在寄存器，栈槽可能过期。value 指向只读的四元式字段。
typedef struct {
    const char *reg, *value;
} RegDesc;
typedef enum { INT_POOL, FP_POOL, POOL_COUNT } RegClass;
enum { NREG = 4 };
static RegDesc pools[POOL_COUNT][NREG] = {
    [INT_POOL] = {{"r8d", NULL}, {"r9d", NULL}, {"r10d", NULL}, {"r11d", NULL}},
    [FP_POOL] = {{"xmm2", NULL}, {"xmm3", NULL}, {"xmm4", NULL}, {"xmm5", NULL}}
};

static RegDesc *find_reg(RegClass cls, const char *s)
{
    RegDesc *pool = pools[cls];
    for (size_t j = 0; j < NREG; j++)
        if (pool[j].value && !strcmp(pool[j].value, s))
            return &pool[j];
    return NULL;
}

static void spill(FILE *f, RegClass cls, RegDesc *d)
{
    if (d->value)
        fprintf(f, "    %s [rbp-%d], %s\n", cls == FP_POOL ? "movsd QWORD PTR" : "mov DWORD PTR",
                slotof(d->value), d->reg);
    d->value = NULL;
}

static void flush_regs(FILE *f)
{
    for (int cls = 0; cls < POOL_COUNT; cls++)
        for (size_t j = 0; j < NREG; j++)
            spill(f, cls, &pools[cls][j]);
}

static void clear_regs(void)
{
    for (int cls = 0; cls < POOL_COUNT; cls++)
        for (size_t j = 0; j < NREG; j++)
            pools[cls][j].value = NULL;
}

// 下一次读的位置；nq 表示边界外用途未知，nq+1 表示旧值被覆盖或函数结束。
static int next_use(int i, const char *s)
{
    for (int k = i + 1; k < nq; k++)
    {
        const Quad *q = &qs[k];
        if (q->op == Q_SCAN)
            return !strcmp(q->a, s) ? nq + 1 : nq;
        if (!strcmp(q->a, s) || !strcmp(q->b, s))
            return k;
        if (!strcmp(q->r, s) || q->op == Q_RET)
            return nq + 1;
        if (q->op == Q_LABEL || q->op == Q_JMP || q->op == Q_JNZ || q->op == Q_PRINT)
            return nq;
    }
    return nq + 1;
}

// 读完源再分配目标。优先复用原位置或空闲寄存器，否则淘汰下次使用最远者。
static const char *alloc_reg(FILE *f, int i, RegClass cls)
{
    RegDesc *pool = pools[cls];
    const char *s = qs[i].r;
    RegDesc *d = find_reg(cls, s);
    if (d) return d->reg;
    int farthest = -1;
    for (size_t j = 0; j < NREG; j++)
    {
        if (!pool[j].value)
        {
            d = &pool[j];
            break;
        }
        int use = next_use(i, pool[j].value);
        if (use > farthest)
        {
            farthest = use;
            d = &pool[j];
        }
    }
    if (d->value && farthest != nq + 1)
        spill(f, cls, d);
    d->value = s;
    return d->reg;
}

// 两个源操作数都必须优先查池，避免读取尚未同步的栈槽。
static void operand(FILE *f, const char *op, const char *reg, const char *s)
{
    RegDesc *d = find_reg(INT_POOL, s);
    if (d)
        fprintf(f, "    %s %s, %s\n", op, reg, d->reg);
    else if (*s == '#')
        fprintf(f, "    %s %s, %s\n", op, reg, s + 1);
    else
        fprintf(f, "    %s %s, DWORD PTR [rbp-%d]\n", op, reg, slotof(s));
}

static void loadop(FILE *f, const char *s, const char *reg)
{
    operand(f, "mov", reg, s);
}

static void storeop(FILE *f, int i)
{
    fprintf(f, "    mov %s, eax\n", alloc_reg(f, i, INT_POOL));
}
// 读一个双精度操作数到 xmm 寄存器。立即数要先经 rax 转成位模式再 movq。
// 将浮点操作数装入浮点寄存器
static void loadf(FILE *f, const char *s, const char *xmm)
{
    RegDesc *cached = find_reg(FP_POOL, s);
    if (cached)
        fprintf(f, "    movsd %s, %s\n", xmm, cached->reg);
    else if (s[0] == '#')
    {
        double d = strtod(s + 1, NULL);
        unsigned long long bits;
        memcpy(&bits, &d, sizeof bits);
        fprintf(f, "    mov rax, %I64u\n    movq %s, rax\n", bits, xmm);
    }
    else
        fprintf(f, "    movsd %s, QWORD PTR [rbp-%d]\n", xmm, slotof(s));
}

// xmm0 中的双精度结果先留在池内，溢出或跨边界时再写回。
static void storef(FILE *f, int i)
{
    fprintf(f, "    movsd %s, xmm0\n", alloc_reg(f, i, FP_POOL));
}
// MiniC 的整数比较按有符号数处理，例如小于用 l，而不是无符号比较的 b。
// 将比较关系转换为条件码
static const char *cc(TK k)
{
    switch (k)
    {
    case T_EQ:
        return "e";
    case T_NE:
        return "ne";
    case T_LT:
        return "l";
    case T_LE:
        return "le";
    case T_GT:
        return "g";
    case T_GE:
        return "ge";
    default:
        return "ne";
    }
}
// 输出文件保存汇编文本；这里只做指令选择，不负责汇编和链接。
// 汇编代码生成总入口
void asmout(const char *outpath)
{
    FILE *f = fopen(outpath, "w");
    if (!f)
    {
        perror(outpath);
        exit(1);
    }
    // slots 已包含变量大小和对齐填充；每个临时量另留 8 字节，以容纳整数或 double。
    // 把两部分之和向上取整到 16 字节，使调用库函数前的栈对齐不被破坏。
    // 例如变量区用了 12 字节、另有 1 个临时量，就需要 20 字节。加 15 得 35，
    // 再用 & ~15 清掉低四位得到 32：至少够用，又是 16 的倍数。这是在算空间，不是在读变量。
    int frame = ((slots + temps * 8) + 15) & ~15;
    fprintf(f, ".intel_syntax noprefix\n.text\n.globl main\nmain:\n    push rbp\n    mov rbp, rsp\n    sub rsp, %d\n", frame ? frame : 16);
    clear_regs();
    for (int i = 0; i < nq; i++)
    {
        Quad *q = &qs[i];
        // 标签前同步顺序路径；跳转前同步分支路径。Win64 调用会破坏整个池。
        if (q->op == Q_LABEL || q->op == Q_JMP || q->op == Q_SCAN)
            flush_regs(f);
        switch (q->op)
        {
        case Q_LABEL:
            fprintf(f, "%s:\n", q->a);
            break;
        case Q_MOV:
            if (q->f)
            {
                loadf(f, q->a, "xmm0");
                storef(f, i);
                break;
            }
            loadop(f, q->a, "eax");
            storeop(f, i);
            break;
        case Q_ADD:
        case Q_SUB:
        case Q_MUL:
        case Q_DIV:
            if (q->f)
            {
                // 实型：addsd/subsd/mulsd/divsd 使用 xmm0，左操作数在 xmm0，右操作数在 xmm1。
                loadf(f, q->a, "xmm0");
                loadf(f, q->b, "xmm1");
                fprintf(f, "    %s xmm0, xmm1\n", q->op == Q_ADD ? "addsd" : q->op == Q_SUB ? "subsd"
                                                                       : q->op == Q_MUL ? "mulsd"
                                                                                        : "divsd");
                storef(f, i);
                break;
            }
            loadop(f, q->a, "eax");
            // idiv 不接立即数，先把除数放到 ecx。
            // cdq 将 eax 符号扩展到 edx:eax，除完后取 eax 中的商。
            if (q->op == Q_DIV)
            {
                loadop(f, q->b, "ecx");
                fprintf(f, "    cdq\n    idiv ecx\n");
            }
            else
                operand(f, q->op == Q_ADD ? "add" : q->op == Q_SUB ? "sub" : "imul",
                        "eax", q->b);
            storeop(f, i);
            break;
        case Q_NEG:
            loadop(f, q->a, "eax");
            fprintf(f, "    neg eax\n");
            storeop(f, i);
            break;
        // test 检查是否为零。sete 只写低 8 位，
        // movzx 再把 0 或 1 扩展到整个 eax。
        case Q_NOT:
            loadop(f, q->a, "eax");
            fprintf(f, "    test eax, eax\n    sete al\n    movzx eax, al\n");
            storeop(f, i);
            break;
        // cmp 设置标志位，set 加上 cc 选出的条件码
        // 把判断结果转成可保存的整数。
        case Q_CMP:
            loadop(f, q->a, "eax");
            operand(f, "cmp", "eax", q->b);
            fprintf(f, "    set%s al\n    movzx eax, al\n", cc(q->rel));
            storeop(f, i);
            break;
        // ucomisd 用 CF/ZF 表示大小关系，不能复用整数的有符号条件码。
        // 出现 NaN 时 PF=1（无序）；用 setnp 排除它，只有 != 用 setp 把无序并入真值。
        case Q_FCMP:
        {
            
            loadf(f, q->a, "xmm0");
            loadf(f, q->b, "xmm1");
            fprintf(f, "    ucomisd xmm0, xmm1\n");
            int iseq = q->rel == T_EQ, isne = q->rel == T_NE;
            if (iseq)
                fprintf(f, "    sete al\n    setnp dl\n    and al, dl\n    movzx eax, al\n");
            else if (isne)
                fprintf(f, "    setne al\n    setp dl\n    or al, dl\n    movzx eax, al\n");
            else
                fprintf(f, "    set%s al\n    setnp dl\n    and al, dl\n    movzx eax, al\n", q->rel == T_LT ? "b" : q->rel == T_LE ? "be" : q->rel == T_GT ? "a" : "ae");
            storeop(f, i);
            break;
        }
        // 整型提升为 double：cvtsi2sd 把 eax 的 32 位有符号整数转成双精度。
        case Q_I2F:
            loadop(f, q->a, "eax");
            fprintf(f, "    cvtsi2sd xmm0, eax\n");
            storef(f, i);
            break;
        // double 截断为 int：cvttsd2si 向零取整，超出范围时产生 0x80000000（C 的未定义行为）。
        case Q_F2I:
            loadf(f, q->a, "xmm0");
            fprintf(f, "    cvttsd2si eax, xmm0\n");
            storeop(f, i);
            break;
        case Q_JMP:
            fprintf(f, "    jmp %s\n", q->a);
            break;
        // 条件值在 a，目标标签在 b。非零时跳转，
        // 零则继续执行下一条指令。
        case Q_JNZ:
            loadop(f, q->a, "eax");
            flush_regs(f);
            fprintf(f, "    test eax, eax\n    jnz %s\n", q->b);
            break;
        // Windows x64 调用前额外预留 32 字节影子空间，
        // 返回后归还。rcx 传格式串地址，edx 传整数值。
        case Q_PRINT:
            fprintf(f, "    sub rsp, 32\n");
            if (q->f)
            {
                // Win64 可变参数：第二个实参是 double，同一位模式需要同时出现在 xmm1 和 rdx。
                loadf(f, q->a, "xmm1");
                flush_regs(f);
                fprintf(f, "    movq rdx, xmm1\n    lea rcx, [rip+.Lfmtf]\n    call printf\n    add rsp, 32\n");
            }
            else
            {
                loadop(f, q->a, "edx");
                flush_regs(f);
                fprintf(f, "    lea rcx, [rip+.Lfmt]\n    call printf\n    add rsp, 32\n");
            }
            break;
        case Q_SCAN:
            fprintf(f, "    sub rsp, 32\n    lea rcx, [rip+%s]\n    lea rdx, [rbp-%d]\n    call scanf\n    add rsp, 32\n",
                    q->f ? ".Lfmtinf" : ".Lfmtin", q->a[0] == '@' ? atoi(q->a + 1) : slotof(q->a));
            break;
        // 各处 return 都把结果放入 eax，再跳到同一个出口恢复栈帧，
        // 避免重复生成函数尾声。
        case Q_RET:
            loadop(f, q->a, "eax");
            // return 不再需要其他局部值，只清空描述符，无需写回。
            clear_regs();
            fprintf(f, "    jmp .Lexit\n");
            break;
        }
    }
    fprintf(f, ".Lexit:\n    mov rsp, rbp\n    pop rbp\n    ret\n.section .rdata,\"dr\"\n.Lfmt:\n    .asciz \"%%d\\n\"\n.Lfmtin:\n    .asciz \"%%d\"\n.Lfmtf:\n    .asciz \"%%g\\n\"\n.Lfmtinf:\n    .asciz \"%%lf\"\n");
    fclose(f);
}
