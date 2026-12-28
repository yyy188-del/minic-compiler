#include "compiler.h"
static void loadop(FILE *f, const char *s, const char *reg)
{
    if (s[0] == '#')
        fprintf(f, "    mov %s, %s\n", reg, s + 1);
    else if (s[0] == '@')
        fprintf(f, "    mov %s, DWORD PTR [rbp-%d]\n", reg, atoi(s + 1));
    else
        fprintf(f, "    mov %s, DWORD PTR [rbp-%d]\n", reg, (slotof(s) + 1) * 4);
}
static void storeop(FILE *f, const char *s, const char *reg)
{
    if (s[0] == '@')
        fprintf(f, "    mov DWORD PTR [rbp-%d], %s\n", atoi(s + 1), reg);
    else
        fprintf(f, "    mov DWORD PTR [rbp-%d], %s\n", (slotof(s) + 1) * 4, reg);
}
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
void asmout(const char *outpath)
{
    FILE *f = fopen(outpath, "w");
    if (!f)
    {
        perror(outpath);
        exit(1);
    }
    int frame = ((slots + temps) * 4 + 15) & ~15;
    fprintf(f, ".intel_syntax noprefix\n.text\n.globl main\nmain:\n    push rbp\n    mov rbp, rsp\n    sub rsp, %d\n", frame ? frame : 16);
    for (int i = 0; i < nq; i++)
    {
        Quad *q = &qs[i];
        switch (q->op)
        {
        case Q_LABEL:
            fprintf(f, "%s:\n", q->a);
            break;
        case Q_MOV:
            loadop(f, q->a, "eax");
            storeop(f, q->r, "eax");
            break;
        case Q_ADD:
        case Q_SUB:
        case Q_MUL:
        case Q_DIV:
            loadop(f, q->a, "eax");
            if (q->op == Q_DIV)
            {
                loadop(f, q->b, "ecx");
                fprintf(f, "    cdq\n    idiv ecx\n");
            }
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
                        (slotof(q->b) + 1) * 4);
            storeop(f, q->r, "eax");
            break;
        case Q_NEG:
            loadop(f, q->a, "eax");
            fprintf(f, "    neg eax\n");
            storeop(f, q->r, "eax");
            break;
        case Q_NOT:
            loadop(f, q->a, "eax");
            fprintf(f, "    test eax, eax\n    sete al\n    movzx eax, al\n");
            storeop(f, q->r, "eax");
            break;
        case Q_CMP:
            loadop(f, q->a, "eax");
            if (q->b[0] == '#')
                fprintf(f, "    cmp eax, %s\n", q->b + 1);
            else
                fprintf(f, "    cmp eax, DWORD PTR [rbp-%d]\n", (slotof(q->b) + 1) * 4);
            fprintf(f, "    set%s al\n    movzx eax, al\n", cc(q->rel));
            storeop(f, q->r, "eax");
            break;
        case Q_JMP:
            fprintf(f, "    jmp %s\n", q->a);
            break;
        case Q_JNZ:
            loadop(f, q->a, "eax");
            fprintf(f, "    test eax, eax\n    jnz %s\n", q->b);
            break;
        case Q_PRINT:
            fprintf(f, "    sub rsp, 32\n    mov edx, ");
            if (q->a[0] == '#')
                fprintf(f, "%s\n", q->a + 1);
            else
                fprintf(f, "DWORD PTR [rbp-%d]\n", (slotof(q->a) + 1) * 4);
            fprintf(f, "    lea rcx, [rip+.Lfmt]\n    call printf\n    add rsp, 32\n");
            break;
        case Q_SCAN:
            fprintf(f, "    sub rsp, 32\n    lea rcx, [rip+.Lfmtin]\n    lea rdx, [rbp-%d]\n    call scanf\n    add rsp, 32\n", (slotof(q->a) + 1) * 4);
            break;
        case Q_RET:
            loadop(f, q->a, "eax");
            fprintf(f, "    jmp .Lexit\n");
            break;
        }
    }
    fprintf(f, ".Lexit:\n    mov rsp, rbp\n    pop rbp\n    ret\n.section .rdata,\"dr\"\n.Lfmt:\n    .asciz \"%%d\\n\"\n.Lfmtin:\n    .asciz \"%%d\"\n");
    fclose(f);
}
