// 把已绑定的 AST 翻译为 qs 中的四元式。约定 #5 表示常量，@4 表示栈偏移，t0 是临时量，L0 是标签。
#include "compiler.h"

// 先检查容量再追加指令。复制操作数字符串，避免引用调用者稍后会复用的局部缓冲区。
void emit(QOp op, const char *a, const char *b, const char *r)
{
    if (nq >= MAXQ)
        failat(1, 1, "IR limit exceeded");
    // & 是取地址：若目前有 5 条指令，q 指向 qs[5]，nq 随后变为 6。
    // 下面给 q->op、q->a 等字段赋值，就是直接填写数组中的第 6 条指令，不是填写副本。
    Quad *q = &qs[nq++];
    memset(q, 0, sizeof *q);
    q->op = op;
    if (a)
        strncpy(q->a, a, MAXNAME - 1);
    if (b)
        strncpy(q->b, b, MAXNAME - 1);
    if (r)
        strncpy(q->r, r, MAXNAME - 1);
}
// 先用 newlabel 预留目标编号供向前跳转，等生成到目标位置时再调用 label 写入标记。
void fresh(char *out, const char *p, int n) { sprintf(out, "%s%d", p, n); }
void label(int id)
{
    char x[MAXNAME];
    fresh(x, "L", id);
    emit(Q_LABEL, x, 0, 0);
}
int newlabel(void) { return labels++; }
void gencond(Node *n, int yes, int no);
void genstmt(Node *n);
int node_slot(Node *n);
void gen_assign(Node *n);

// 常量文本：#int、#float、#char 都用这一种写法；float 带小数点，char 写成 #ord。
static void numtext(char *out, int ct, long v, double fv)
{
    if (ct == CT_FLOAT)
    {
        char buf[80];
        fmtfimm(buf, fv);
        sprintf(out, "#%s", buf);
    }
    else
        sprintf(out, "#%ld", v);
}
// 操作数文本表示的类型：@n 查符号表，常量看小数点，临时量按调用方给的 ct。
static int optype(const char *s, int fallback)
{
    if (s[0] == '#')
        return (strchr(s, '.') || strchr(s, 'e') || strchr(s, 'E')) ? CT_FLOAT : CT_INT;
    if (s[0] == '@')
    {
        int off = atoi(s + 1);
        for (int i = 0; i < nsym; i++)
            if (syms[i].slot == off)
                return syms[i].ct;
    }
    return fallback;
}
// 变量槽文本：syms[].slot 保存从 rbp 向下的字节偏移。
static void slottext(char *out, int bind)
{
    sprintf(out, "@%d", syms[bind].slot);
}
// 表达式的计算步骤追加到 qs，out 只返回结果所在的操作数名称，而不是运行时的整数值。
void genexpr(Node *n, char *out)
{
    if (n->k == N_CONST)
    {
        numtext(out, n->ct, n->val, n->fv);
        return;
    }
    // 用绑定后的字节偏移区分同名变量；int/char 占 4 字节，float 占 8 字节。
    if (n->k == N_VAR)
    {
        slottext(out, n->bind);
        return;
    }
    // 先生成子表达式，再写入新临时量。一元加号不改变数值，因此只需复制。
    if (n->k == N_UN)
    {
        char a[MAXNAME];
        genexpr(n->a, a);
        fresh(out, "t", temps++);
        if (n->op == T_NOT)
        {
            if(n->a->ct == CT_FLOAT){emit(Q_FCMP,a,"#0.0",out);qs[nq-1].rel=T_EQ;qs[nq-1].f=1;}
            else emit(Q_NOT, a, 0, out);
        }
        else if (n->op == T_MINUS && n->ct == CT_FLOAT)
        {
            // 实型取负用减法 0 - a 实现，避免额外的双精度取负指令。
            emit(Q_SUB, "#0.0", a, out);
            qs[nq - 1].f = 1;
        }
        else if (n->op == T_MINUS)
        {
            emit(Q_NEG, a, 0, out);
        }
        else
            {emit(Q_MOV, a, 0, out); qs[nq-1].f=n->ct==CT_FLOAT;}
        return;
    }
    // 赋值等场景需要整数结果。两条短路路径分别向同一个临时量写 1 或 0，再在 end 汇合。
    if (n->k == N_BIN && (n->op == T_AND || n->op == T_OR))
    {
        int y = newlabel(), z = newlabel(), end = newlabel();
        fresh(out, "t", temps++);
        // 以 x=a&&b 为例：编译时并不知道 a、b，所以这里不是在 C 里求真假，
        // 而是生成运行时分支。下面两个 Q_MOV 写的是同一个 out；执行程序时只会走到其中一个。
        gencond(n, y, z);
        label(y);
        emit(Q_MOV, "#1", 0, out);
        char le[MAXNAME];
        fresh(le, "L", end);
        emit(Q_JMP, le, 0, 0);
        label(z);
        emit(Q_MOV, "#0", 0, out);
        label(end);
        return;
    }
    // 普通二元运算先生成左右子树，再按操作数选整数或实型路径；比较用 Q_CMP/Q_FCMP，rel 区分具体关系。
    if (n->k == N_BIN)
    {
        char a[MAXNAME], b[MAXNAME];
        genexpr(n->a, a);
        genexpr(n->b, b);
        fresh(out, "t", temps++);
        int fa = optype(a, n->a->ct == CT_FLOAT ? CT_FLOAT : CT_INT);
        int fb = optype(b, n->b->ct == CT_FLOAT ? CT_FLOAT : CT_INT);
        int isf = (fa == CT_FLOAT || fb == CT_FLOAT);
        // 混合运算需要先把整数侧提升为 float：Q_I2F 把 int 读成 double 写回临时量。
        if (isf && fa != CT_FLOAT)
        {
            char t[MAXNAME];
            fresh(t, "t", temps++);
            emit(Q_I2F, a, 0, t);
            qs[nq - 1].f = 1;
            strcpy(a, t);
        }
        if (isf && fb != CT_FLOAT)
        {
            char t[MAXNAME];
            fresh(t, "t", temps++);
            emit(Q_I2F, b, 0, t);
            qs[nq - 1].f = 1;
            strcpy(b, t);
        }
        QOp op = Q_ADD;
        switch (n->op)
        {
        case T_PLUS:
            op = Q_ADD;
            break;
        case T_MINUS:
            op = Q_SUB;
            break;
        case T_MUL:
            op = Q_MUL;
            break;
        case T_DIV:
            op = Q_DIV;
            break;
        default:
            op = isf ? Q_FCMP : Q_CMP;
        }
        Quad *q = &qs[nq];
        emit(op, a, b, out);
        q->rel = n->op;
        q->f = isf;
        return;
    }
    failat(n->line, 1, "internal: invalid expression node");
}
// 条件场景不必先求出完整逻辑值。yes 和 no 是调用者指定的真假出口，可递归传给子条件。
void gencond(Node *n, int yes, int no)
{
    char y[MAXNAME], z[MAXNAME];
    fresh(y, "L", yes);
    fresh(z, "L", no);
    // 左侧为假直接去 no，只有为真才进入 mid 执行右侧，避免执行已被短路的运算。
    if (n->k == N_BIN && n->op == T_AND)
    {
        int mid = newlabel();
        gencond(n->a, mid, no);
        label(mid);
        gencond(n->b, yes, no);
        return;
    }
    // 左侧为真直接去 yes，只有为假才需要检查右侧。
    if (n->k == N_BIN && n->op == T_OR)
    {
        int mid = newlabel();
        gencond(n->a, yes, mid);
        label(mid);
        gencond(n->b, yes, no);
        return;
    }
    // 交换真假出口即可表示逻辑非，不需要额外的取反指令。
    if (n->k == N_UN && n->op == T_NOT)
    {
        gencond(n->a, no, yes);
        return;
    }
    char a[MAXNAME];
    // 普通整数也可作条件：非零为真，零为假。
    genexpr(n, a);
    if (n->ct == CT_FLOAT)
    {
        // 实型条件：先与 0.0 比较得到 0/1，再按整数跳转。
        char v[MAXNAME];
        fresh(v, "t", temps++);
        emit(Q_FCMP, a, "#0.0", v);
        qs[nq - 1].rel = T_NE;
        qs[nq - 1].f = 1;
        emit(Q_JNZ, v, y, 0);
    }
    else
        emit(Q_JNZ, a, y, 0);
    emit(Q_JMP, z, 0, 0);
}
// 沿 next 顺序生成同层语句，遇到块再递归。声明已分配栈槽，没有初始化操作要生成。
void genstmt(Node *n)
{
    for (; n; n = n->next)
    {
        if (n->k == N_BLOCK)
        {
            genstmt(n->a);
            continue;
        }
        if (n->k == N_DECL)
            continue;
        if (n->k == N_ASSIGN)
        {
            gen_assign(n);
            continue;
        }
        // 真分支结束后必须跳过假分支。没有 else 时 c 为空，genstmt 不会追加指令。
        if (n->k == N_IF)
        {
            int yes = newlabel(), no = newlabel(), end = newlabel();
            gencond(n->a, yes, no);
            label(yes);
            genstmt(n->b);
            char e[MAXNAME];
            fresh(e, "L", end);
            emit(Q_JMP, e, 0, 0);
            label(no);
            genstmt(n->c);
            label(end);
            continue;
        }
        // 回跳目标是 test 而非 body，确保每轮进入循环体前都重新判断。
        if (n->k == N_WHILE)
        {
            int test = newlabel(), body = newlabel(), end = newlabel();
            label(test);
            gencond(n->a, body, end);
            label(body);
            genstmt(n->b);
            char t[MAXNAME];
            fresh(t, "L", test);
            emit(Q_JMP, t, 0, 0);
            label(end);
            continue;
        }
        // 初始化放在 test 之前，只执行一次。循环体 d 先于迭代 c 执行，再回到 test。
        if (n->k == N_FOR)
        {
            if (n->a)
                gen_assign(n->a);
            int test = newlabel(), body = newlabel(), step = newlabel(), end = newlabel();
            label(test);
            // 省略条件表示始终成立，直接跳到 body，不对空指针生成表达式。
            if (n->b)
                gencond(n->b, body, end);
            else
            {
                char bb[MAXNAME];
                fresh(bb, "L", body);
                emit(Q_JMP, bb, 0, 0);
            }
            label(body);
            genstmt(n->d);
            label(step);
            if (n->c)
                gen_assign(n->c);
            char tt[MAXNAME];
            fresh(tt, "L", test);
            emit(Q_JMP, tt, 0, 0);
            label(end);
            continue;
        }
        // 源语言只有 int main()。有实型返回值时先显式截断；裸 return 使用 #0。
        // 和 printf 不同，这里的目标类型由函数入口决定，不由表达式决定。
        if (n->k == N_RETURN)
        {
            char a[MAXNAME] = "#0";
            if (n->a)
                genexpr(n->a, a);
            if(n->a && n->a->ct==CT_FLOAT){char t[MAXNAME];fresh(t,"t",temps++);emit(Q_F2I,a,0,t);strcpy(a,t);}
            emit(Q_RET, a, 0, 0);
            continue;
        }
        if (n->k == N_PRINT)
        {
            char a[MAXNAME];
            genexpr(n->a, a);
            emit(Q_PRINT, a, 0, 0);
            qs[nq-1].f=n->a->ct==CT_FLOAT;
            continue;
        }
        // Q_SCAN 的 a 指定写入位置，不是读取该变量原来的值。
        if (n->k == N_SCAN)
        {
            char v[MAXNAME];
            slottext(v, n->bind);
            emit(Q_SCAN, v, 0, 0);
            qs[nq - 1].f = n->ct == CT_FLOAT;
            continue;
        }
    }
}
// 打印 IR 时把比较关系还原为源语言符号，后端则用 cc 转成机器条件码。
const char *relname(TK k)
{
    switch (k)
    {
    case T_EQ:
        return "==";
    case T_NE:
        return "!=";
    case T_LT:
        return "<";
    case T_LE:
        return "<=";
    case T_GT:
        return ">";
    case T_GE:
        return ">=";
    default:
        return "?";
    }
}
// 文本格式把跳转目标放在最后一栏；内部 Q_JMP 从 a 取目标，Q_JNZ 从 b 取目标。
void printir(FILE *f)
{
    for (int i = 0; i < nq; i++)
    {
        Quad *q = &qs[i];
        switch (q->op)
        {
        case Q_LABEL:
            fprintf(f, "%s:\n", q->a);
            break;
        case Q_MOV:
            fprintf(f, "(=, %s, -, %s)\n", q->a, q->r);
            break;
        case Q_ADD:
        case Q_SUB:
        case Q_MUL:
        case Q_DIV:
            fprintf(f, "(%s%s, %s, %s, %s)\n", q->op == Q_ADD ? "+" : q->op == Q_SUB ? "-"
                                                                : q->op == Q_MUL ? "*"
                                                                                 : "/",
                    q->f ? "f" : "", q->a, q->b, q->r);
            break;
        case Q_NEG:
            fprintf(f, "(neg, %s, -, %s)\n", q->a, q->r);
            break;
        case Q_NOT:
            fprintf(f, "(!, %s, -, %s)\n", q->a, q->r);
            break;
        case Q_CMP:
        case Q_FCMP:
            fprintf(f, "(cmp%s%s, %s, %s, %s)\n", q->op == Q_FCMP ? "f" : "", relname(q->rel), q->a, q->b, q->r);
            break;
        case Q_I2F:
            fprintf(f, "(itof, %s, -, %s)\n", q->a, q->r);
            break;
        case Q_F2I:
            fprintf(f, "(ftoi, %s, -, %s)\n", q->a, q->r);
            break;
        case Q_JMP:
            fprintf(f, "(jump, -, -, %s)\n", q->a);
            break;
        case Q_JNZ:
            fprintf(f, "(jtrue, %s, -, %s)\n", q->a, q->b);
            break;
        case Q_PRINT:
            fprintf(f, "(print, %s, -, -)\n", q->a);
            break;
        case Q_SCAN:
            fprintf(f, "(scan, %s, -, -)\n", q->a);
            break;
        case Q_RET:
            fprintf(f, "(return, %s, -, -)\n", q->a);
            break;
        }
    }
}
// 将 IR 操作数换成 rbp 以下的字节偏移：@n 已是偏移，tN 位于变量区之后的第 N 个临时槽。
// 变量不再按整数槽号索引，后端直接用 [rbp-offset] 访问。
int slotof(const char *s)
{
    if (s[0] == 't' && isdigit((unsigned char)s[1]))
        return slots + (atoi(s + 1) + 1) * 8;
    if(s[0] == '@') return atoi(s+1);
    return -1;
}
// 先计算右值再写目标，保证 i = i + 1 读取的是更新前的 i。
void gen_assign(Node *n)
{
    char v[MAXNAME], dst[MAXNAME];
    genexpr(n->a, v);
    slottext(dst, n->bind);
    emit(Q_MOV, v, 0, dst);
    qs[nq-1].f=n->a->ct==CT_FLOAT;
}
