#include "compiler.h"
static int tempname(const char *s) { return s[0] == 't' && isdigit((unsigned char)s[1]); }
static int defines(Quad *q) { return q->op == Q_MOV || q->op == Q_ADD || q->op == Q_SUB || q->op == Q_MUL || q->op == Q_DIV || q->op == Q_NEG || q->op == Q_NOT || q->op == Q_CMP; }
static void kill_facts(char names[][MAXNAME], char vals[][MAXNAME], int *count, const char *dst)
{
    for (int k = 0; k < *count;)
    {
        if (!strcmp(names[k], dst) || !strcmp(vals[k], dst))
        {
            for (int j = k; j < *count - 1; j++)
            {
                strcpy(names[j], names[j + 1]);
                strcpy(vals[j], vals[j + 1]);
            }
            (*count)--;
        }
        else
            k++;
    }
}
static int uses(Quad *q, const char *name)
{
    if ((q->op == Q_MOV || q->op == Q_NEG || q->op == Q_NOT || q->op == Q_JNZ || q->op == Q_PRINT || q->op == Q_RET) && !strcmp(q->a, name))
        return 1;
    if ((q->op == Q_ADD || q->op == Q_SUB || q->op == Q_MUL || q->op == Q_DIV || q->op == Q_CMP) && (!strcmp(q->a, name) || !strcmp(q->b, name)))
        return 1;
    return 0;
}
static long immval(const char *s) { return strtol(s + 1, 0, 10); }
static void setimm(char *s, long v) { sprintf(s, "#%ld", v); }
void optimize_block(int begin, int end)
{
    static char cname[MAXSYM + MAXQ][MAXNAME], cval[MAXSYM + MAXQ][MAXNAME];
    int nc = 0;
    /* Local copy/constant propagation. */
    for (int i = begin; i < end; i++)
    {
        Quad *q = &qs[i];
        /* scanf's operand is an address, never a value to propagate. */
        if (q->op == Q_SCAN)
        {
            kill_facts(cname, cval, &nc, q->a);
            continue;
        }
        if (q->a[0] && q->a[0] != '#')
            for (int k = nc - 1; k >= 0; k--)
                if (!strcmp(cname[k], q->a) && cval[k][0])
                {
                    strcpy(q->a, cval[k]);
                    break;
                }
        if (q->b[0] && q->b[0] != '#')
            for (int k = nc - 1; k >= 0; k--)
                if (!strcmp(cname[k], q->b) && cval[k][0])
                {
                    strcpy(q->b, cval[k]);
                    break;
                }
        if (q->op == Q_PRINT || q->op == Q_JMP || q->op == Q_JNZ || q->op == Q_LABEL || q->op == Q_RET)
            continue;
        if (!defines(q))
            continue;
        /* A definition kills all facts about the destination and aliases. */
        kill_facts(cname, cval, &nc, q->r);
        if (q->op == Q_ADD || q->op == Q_SUB || q->op == Q_MUL || q->op == Q_DIV)
        {
            if (q->a[0] == '#' && q->b[0] == '#')
            {
                long long a = immval(q->a), b = immval(q->b), v = 0;
                int ok = 1;
                if (q->op == Q_ADD)
                    v = a + b;
                else if (q->op == Q_SUB)
                    v = a - b;
                else if (q->op == Q_MUL)
                    v = a * b;
                else if (b)
                    v = a / b;
                else
                    ok = 0;
                if (ok && v >= -2147483648LL && v <= 2147483647LL)
                {
                    q->op = Q_MOV;
                    setimm(q->a, (long)v);
                    q->b[0] = 0;
                }
            }
            else if (q->op == Q_ADD && q->b[0] == '#' && immval(q->b) == 0)
            {
                q->op = Q_MOV;
                q->b[0] = 0;
            }
            else if (q->op == Q_ADD && q->a[0] == '#' && immval(q->a) == 0)
            {
                strcpy(q->a, q->b);
                q->op = Q_MOV;
                q->b[0] = 0;
            }
            else if (q->op == Q_SUB && q->b[0] == '#' && immval(q->b) == 0)
            {
                q->op = Q_MOV;
                q->b[0] = 0;
            }
            else if (q->op == Q_MUL && q->b[0] == '#' && immval(q->b) == 1)
            {
                q->op = Q_MOV;
                q->b[0] = 0;
            }
            else if (q->op == Q_MUL && q->a[0] == '#' && immval(q->a) == 1)
            {
                strcpy(q->a, q->b);
                q->op = Q_MOV;
                q->b[0] = 0;
            }
            else if (q->op == Q_MUL && ((q->a[0] == '#' && immval(q->a) == 0) || (q->b[0] == '#' && immval(q->b) == 0)))
            {
                q->op = Q_MOV;
                strcpy(q->a, "#0");
                q->b[0] = 0;
            }
        }
        if (q->op == Q_NEG && q->a[0] == '#')
        {
            setimm(q->a, -immval(q->a));
            q->op = Q_MOV;
        }
        if (q->op == Q_NOT && q->a[0] == '#')
        {
            setimm(q->a, !immval(q->a));
            q->op = Q_MOV;
        }
        if (q->op == Q_MOV && nc < MAXSYM + MAXQ)
        {
            strcpy(cname[nc], q->r);
            strcpy(cval[nc], q->a);
            nc++;
        }
    }
    /* Local basic-block DAG/value numbering.
       Nodes represent values; name-to-node mappings capture assignments.
       Repeated pure operations with identical child value numbers are shared. */
    {
        typedef struct
        {
            QOp op;
            TK rel;
            int a, b;
            char rep[MAXNAME];
        } DNode;
        typedef struct
        {
            char name[MAXNAME];
            int value;
        } DMap;
        static DNode dn[MAXQ * 3 + 4];
        static DMap map[MAXQ];
        int nd = 0, nm = 0;
        for (int i = begin; i < end; i++)
        {
            Quad *q = &qs[i];
            if (q->op == Q_LABEL || q->op == Q_JMP || q->op == Q_JNZ || q->op == Q_RET)
                continue;
            if (q->op == Q_SCAN)
            {
                int v = nd++;
                dn[v].op = (QOp)-1;
                dn[v].a = dn[v].b = -1;
                dn[v].rep[0] = 0;
                int m;
                for (m = 0; m < nm; m++)
                    if (!strcmp(map[m].name, q->a))
                        break;
                if (m == nm)
                {
                    strcpy(map[nm].name, q->a);
                    nm++;
                }
                map[m].value = v;
                continue;
            }
            if (!defines(q))
                continue;
            if (q->op == Q_MOV)
            {
                int v = -1;
                if (q->a[0] != '#')
                    for (int m = 0; m < nm; m++)
                        if (!strcmp(map[m].name, q->a))
                        {
                            v = map[m].value;
                            break;
                        }
                if (v < 0)
                {
                    v = nd++;
                    dn[v].op = (QOp)-1;
                    dn[v].a = dn[v].b = -1;
                    dn[v].rep[0] = 0;
                }
                int m;
                for (m = 0; m < nm; m++)
                    if (!strcmp(map[m].name, q->r))
                        break;
                if (m == nm)
                {
                    strcpy(map[nm].name, q->r);
                    nm++;
                }
                map[m].value = v;
                continue;
            }
            int a = -1, b = -1;
            if (q->a[0] != '#')
                for (int m = 0; m < nm; m++)
                    if (!strcmp(map[m].name, q->a))
                    {
                        a = map[m].value;
                        break;
                    }
            if (a < 0)
            {
                a = nd++;
                dn[a].op = (QOp)-1;
                dn[a].a = dn[a].b = -1;
                dn[a].rep[0] = 0;
            }
            if (q->b[0])
            {
                if (q->b[0] != '#')
                    for (int m = 0; m < nm; m++)
                        if (!strcmp(map[m].name, q->b))
                        {
                            b = map[m].value;
                            break;
                        }
                if (b < 0)
                {
                    b = nd++;
                    dn[b].op = (QOp)-1;
                    dn[b].a = dn[b].b = -1;
                    dn[b].rep[0] = 0;
                }
            }
            int found = -1;
            if (q->op == Q_ADD || q->op == Q_SUB || q->op == Q_MUL || q->op == Q_DIV || q->op == Q_CMP || q->op == Q_NEG || q->op == Q_NOT)
                for (int v = 0; v < nd; v++)
                    if (dn[v].op == q->op && dn[v].rel == q->rel && dn[v].a == a && dn[v].b == b)
                    {
                        found = v;
                        break;
                    }
            char live_rep[MAXNAME];
            live_rep[0] = 0;
            if (found >= 0)
                for (int m = 0; m < nm; m++)
                    if (map[m].value == found && strcmp(map[m].name, q->r))
                    {
                        strcpy(live_rep, map[m].name);
                        break;
                    }
            if (found >= 0 && live_rep[0])
            {
                q->op = Q_MOV;
                strcpy(q->a, live_rep);
                q->b[0] = 0;
            }
            else
            {
                found = nd++;
                dn[found].op = q->op;
                dn[found].rel = q->rel;
                dn[found].a = a;
                dn[found].b = b;
                strcpy(dn[found].rep, q->r);
            }
            int m;
            for (m = 0; m < nm; m++)
                if (!strcmp(map[m].name, q->r))
                    break;
            if (m == nm)
            {
                strcpy(map[nm].name, q->r);
                nm++;
            }
            map[m].value = found;
        }
    }
    /* Dead definitions: an unused temporary is dead. A source-variable write
       is removable only when overwritten before any read in this block;
       otherwise preserve it as potentially live at the block boundary. */
    for (int i = end - 1; i >= begin; i--)
        if (defines(&qs[i]))
        {
            int dead = 0;
            if (tempname(qs[i].r))
            {
                dead = 1;
                for (int j = i + 1; j < end; j++)
                    if (uses(&qs[j], qs[i].r))
                    {
                        dead = 0;
                        break;
                    }
            }
            else
            {
                for (int j = i + 1; j < end; j++)
                {
                    if (uses(&qs[j], qs[i].r))
                        break;
                    if (defines(&qs[j]) && !strcmp(qs[j].r, qs[i].r))
                    {
                        dead = 1;
                        break;
                    }
                    if (qs[j].op == Q_SCAN && !strcmp(qs[j].a, qs[i].r))
                    {
                        dead = 1;
                        break;
                    }
                }
            }
            if (dead)
                qs[i].op = (QOp)-1;
        }
}
void optimize(void)
{
    int start = 0;
    for (int i = 0; i <= nq; i++)
    {
        if (i == nq)
        {
            if (i > start)
                optimize_block(start, i);
            break;
        }
        if (qs[i].op == Q_LABEL)
        {
            if (i > start)
                optimize_block(start, i);
            start = i + 1;
            continue;
        }
        if (qs[i].op == Q_JMP || qs[i].op == Q_JNZ || qs[i].op == Q_RET)
        {
            optimize_block(start, i + 1);
            start = i + 1;
        }
    }
    int w = 0;
    for (int i = 0; i < nq; i++)
        if ((int)qs[i].op != -1)
            qs[w++] = qs[i];
    nq = w;
}
