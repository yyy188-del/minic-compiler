#include "compiler.h"

void emit(QOp op, const char *a, const char *b, const char *r)
{
    if (nq >= MAXQ)
        failat(1, 1, "IR limit exceeded");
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
void genexpr(Node *n, char *out)
{
    if (n->k == N_CONST)
    {
        sprintf(out, "#%ld", n->val);
        return;
    }
    if (n->k == N_VAR)
    {
        sprintf(out, "@%d", (syms[n->bind].slot + 1) * 4);
        return;
    }
    if (n->k == N_UN)
    {
        char a[MAXNAME];
        genexpr(n->a, a);
        fresh(out, "t", temps++);
        if (n->op == T_MINUS)
            emit(Q_NEG, a, 0, out);
        else if (n->op == T_NOT)
        {
            emit(Q_NOT, a, 0, out);
        }
        else
            emit(Q_MOV, a, 0, out);
        return;
    }
    if (n->k == N_BIN && (n->op == T_AND || n->op == T_OR))
    {
        int y = newlabel(), z = newlabel(), end = newlabel();
        fresh(out, "t", temps++);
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
    if (n->k == N_BIN)
    {
        char a[MAXNAME], b[MAXNAME];
        genexpr(n->a, a);
        genexpr(n->b, b);
        fresh(out, "t", temps++);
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
            op = Q_CMP;
        }
        Quad *q = &qs[nq];
        emit(op, a, b, out);
        q->rel = n->op;
        return;
    }
    failat(n->line, 1, "internal: invalid expression node");
}
void gencond(Node *n, int yes, int no)
{
    char y[MAXNAME], z[MAXNAME];
    fresh(y, "L", yes);
    fresh(z, "L", no);
    if (n->k == N_BIN && n->op == T_AND)
    {
        int mid = newlabel();
        gencond(n->a, mid, no);
        label(mid);
        gencond(n->b, yes, no);
        return;
    }
    if (n->k == N_BIN && n->op == T_OR)
    {
        int mid = newlabel();
        gencond(n->a, yes, mid);
        label(mid);
        gencond(n->b, yes, no);
        return;
    }
    if (n->k == N_UN && n->op == T_NOT)
    {
        gencond(n->a, no, yes);
        return;
    }
    if (n->k == N_BIN && (n->op == T_EQ || n->op == T_NE || n->op == T_LT || n->op == T_LE || n->op == T_GT || n->op == T_GE))
    {
        char a[MAXNAME], b[MAXNAME], v[MAXNAME];
        genexpr(n->a, a);
        genexpr(n->b, b);
        fresh(v, "t", temps++);
        Quad *q = &qs[nq];
        emit(Q_CMP, a, b, v);
        q->rel = n->op;
        emit(Q_JNZ, v, y, 0);
        emit(Q_JMP, z, 0, 0);
        return;
    }
    char a[MAXNAME];
    genexpr(n, a);
    emit(Q_JNZ, a, y, 0);
    emit(Q_JMP, z, 0, 0);
}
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
        if (n->k == N_FOR)
        {
            if (n->a)
                gen_assign(n->a);
            int test = newlabel(), body = newlabel(), step = newlabel(), end = newlabel();
            label(test);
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
        if (n->k == N_RETURN)
        {
            char a[MAXNAME] = "#0";
            if (n->a)
                genexpr(n->a, a);
            emit(Q_RET, a, 0, 0);
            continue;
        }
        if (n->k == N_PRINT)
        {
            char a[MAXNAME];
            genexpr(n->a, a);
            emit(Q_PRINT, a, 0, 0);
            continue;
        }
        if (n->k == N_SCAN)
        {
            char v[MAXNAME];
            sprintf(v, "@%d", (node_slot(n) + 1) * 4);
            emit(Q_SCAN, v, 0, 0);
            continue;
        }
    }
}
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
            fprintf(f, "(%s, %s, %s, %s)\n", q->op == Q_ADD ? "+" : q->op == Q_SUB ? "-"
                                                                : q->op == Q_MUL   ? "*"
                                                                                   : "/",
                    q->a, q->b, q->r);
            break;
        case Q_NEG:
            fprintf(f, "(neg, %s, -, %s)\n", q->a, q->r);
            break;
        case Q_NOT:
            fprintf(f, "(!, %s, -, %s)\n", q->a, q->r);
            break;
        case Q_CMP:
            fprintf(f, "(cmp%s, %s, %s, %s)\n", relname(q->rel), q->a, q->b, q->r);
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
int slotof(const char *s)
{
    if (s[0] == '@')
        return atoi(s + 1) / 4 - 1;
    if (s[0] == 't' && isdigit((unsigned char)s[1]))
        return slots + atoi(s + 1);
    for (int i = nsym - 1; i >= 0; i--)
        if (!strcmp(syms[i].name, s))
            return syms[i].slot;
    return -1;
}
int node_slot(Node *n)
{
    if (n->bind < 0 || n->bind >= nsym)
        return -1;
    return syms[n->bind].slot;
}
void gen_assign(Node *n)
{
    char v[MAXNAME], dst[MAXNAME];
    genexpr(n->a, v);
    sprintf(dst, "@%d", (node_slot(n) + 1) * 4);
    emit(Q_MOV, v, 0, dst);
}
