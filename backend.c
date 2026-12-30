// 将 qs 翻译成 Windows x86-64 汇编。
// 整数按 32 位读写，地址和栈指针使用 64 位寄存器。
#include "compiler.h"
// # 后面是立即数，@ 后面已是字节偏移；对临时量，slotof 直接给出相对 rbp 的字节偏移。
static void loadop(FILE *f, const char *s, const char *reg)
{
    if (s[0] == '#')
        fprintf(f, "    mov %s, %s\n", reg, s + 1);
    else if (s[0] == '@')
        fprintf(f, "    mov %s, DWORD PTR [rbp-%d]\n", reg, atoi(s + 1));
    else
        fprintf(f, "    mov %s, DWORD PTR [rbp-%d]\n", reg, slotof(s));
}
// 写回时沿用读取时的槽位规则，确保后续指令能在同一位置取回结果。
static void storeop(FILE *f, const char *s, const char *reg)
{
    if (s[0] == '@')
        fprintf(f, "    mov DWORD PTR [rbp-%d], %s\n", atoi(s + 1), reg);
    else
        fprintf(f, "    mov DWORD PTR [rbp-%d], %s\n", slotof(s), reg);
}
// 读一个双精度操作数到 xmm 寄存器。立即数要先经 rax 转成位模式再 movq。
static void loadf(FILE *f, const char *s, const char *xmm)
{
    if (s[0] == '#')
    {
        double d = strtod(s + 1, NULL);
        unsigned long long bits;
        memcpy(&bits, &d, sizeof bits);
        fprintf(f, "    mov rax, %I64u\n    movq %s, rax\n", bits, xmm);
    }
    else if (s[0] == '@')
        fprintf(f, "    movsd %s, QWORD PTR [rbp-%d]\n", xmm, atoi(s + 1));
    else
        fprintf(f, "    movsd %s, QWORD PTR [rbp-%d]\n", xmm, slotof(s));
}
// 把 xmm 写回目标：float 槽 8 字节。
static void storef(FILE *f, const char *s, const char *xmm)
{
    if (s[0] == '@')
        fprintf(f, "    movsd QWORD PTR [rbp-%d], %s\n", atoi(s + 1), xmm);
    else
        fprintf(f, "    movsd QWORD PTR [rbp-%d], %s\n", slotof(s), xmm);
}
// MiniC 的整数比较按有符号数处理，例如小于用 l，而不是无符号比较的 b。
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
    for (int i = 0; i < nq; i++)
    {
        Quad *q = &qs[i];
        switch (q->op)
        {
        case Q_LABEL:
            fprintf(f, "%s:\n", q->a);
            break;
        // 源和目标可能都在内存中，用 eax 中转，
        // 避免生成内存到内存的普通 mov。
        case Q_MOV:
            if(q->f){loadf(f,q->a,"xmm0");storef(f,q->r,"xmm0");break;}
            loadop(f, q->a, "eax");
            storeop(f, q->r, "eax");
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
                storef(f, q->r, "xmm0");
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
            // 右侧是常量时直接编码进指令；乘法用三操作数形式
            // 指定结果仍放在 eax。
            else if (q->b[0] == '#')
            {
                if (q->op == Q_MUL)
                    fprintf(f, "    imul eax, eax, %s\n", q->b + 1);
                else
                    fprintf(f, "    %s eax, %s\n", q->op == Q_ADD ? "add" : "sub", q->b + 1);
            }
            else
                fprintf(f, "    %s eax, DWORD PTR [rbp-%d]\n", q->op == Q_ADD ? "add" : q->op == Q_SUB ? "sub"
                                                                                                       : "imul",
                        slotof(q->b));
            storeop(f, q->r, "eax");
            break;
        case Q_NEG:
            loadop(f, q->a, "eax");
            fprintf(f, "    neg eax\n");
            storeop(f, q->r, "eax");
            break;
        // test 检查是否为零。sete 只写低 8 位，
        // movzx 再把 0 或 1 扩展到整个 eax。
        case Q_NOT:
            loadop(f, q->a, "eax");
            fprintf(f, "    test eax, eax\n    sete al\n    movzx eax, al\n");
            storeop(f, q->r, "eax");
            break;
        // cmp 设置标志位，set 加上 cc 选出的条件码
        // 把判断结果转成可保存的整数。
        case Q_CMP:
            loadop(f, q->a, "eax");
            if (q->b[0] == '#')
                fprintf(f, "    cmp eax, %s\n", q->b + 1);
            else
                fprintf(f, "    cmp eax, DWORD PTR [rbp-%d]\n", slotof(q->b));
            fprintf(f, "    set%s al\n    movzx eax, al\n", cc(q->rel));
            storeop(f, q->r, "eax");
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
            storeop(f, q->r, "eax");
            break;
        }
        // 整型提升为 double：cvtsi2sd 把 eax 的 32 位有符号整数转成双精度。
        case Q_I2F:
            loadop(f, q->a, "eax");
            fprintf(f, "    cvtsi2sd xmm0, eax\n");
            storef(f, q->r, "xmm0");
            break;
        // double 截断为 int：cvttsd2si 向零取整，超出范围时产生 0x80000000（C 的未定义行为）。
        case Q_F2I:
            loadf(f, q->a, "xmm0");
            fprintf(f, "    cvttsd2si eax, xmm0\n");
            storeop(f, q->r, "eax");
            break;
        case Q_JMP:
            fprintf(f, "    jmp %s\n", q->a);
            break;
        // 条件值在 a，目标标签在 b。非零时跳转，
        // 零则继续执行下一条指令。
        case Q_JNZ:
            loadop(f, q->a, "eax");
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
                fprintf(f, "    movq rdx, xmm1\n    lea rcx, [rip+.Lfmtf]\n    call printf\n    add rsp, 32\n");
            }
            else
            {
                fprintf(f, "    mov edx, ");
                if (q->a[0] == '#')
                    fprintf(f, "%s\n", q->a + 1);
                else
                    fprintf(f, "DWORD PTR [rbp-%d]\n", slotof(q->a));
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
            fprintf(f, "    jmp .Lexit\n");
            break;
        }
    }
    fprintf(f, ".Lexit:\n    mov rsp, rbp\n    pop rbp\n    ret\n.section .rdata,\"dr\"\n.Lfmt:\n    .asciz \"%%d\\n\"\n.Lfmtin:\n    .asciz \"%%d\"\n.Lfmtf:\n    .asciz \"%%g\\n\"\n.Lfmtinf:\n    .asciz \"%%lf\"\n");
    fclose(f);
}
