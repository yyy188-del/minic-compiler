#include "compiler.h"

int lookup(const char *s)
{
    for (int i = nsym - 1; i >= 0; i--)
        if (syms[i].active && !strcmp(syms[i].name, s))
            return i;
    return -1;
}
void bind_expr(Node *n)
{
    if (!n)
        return;
    if (n->k == N_VAR)
    {
        int i = lookup(n->name);
        if (i < 0)
            failat(n->line, 1, "use of undeclared variable '%s'", n->name);
        n->bind = i;
        return;
    }
    bind_expr(n->a);
    bind_expr(n->b);
    bind_expr(n->c);
}
void semantic(Node *n)
{
    if (!n)
        return;
    if (n->k == N_BLOCK)
    {
        depth++;
        for (Node *x = n->a; x; x = x->next)
            semantic(x);
        for (int i = 0; i < nsym; i++)
            if (syms[i].active && syms[i].depth == depth)
                syms[i].active = 0;
        depth--;
        return;
    }
    if (n->k == N_DECL)
    {
        int old = lookup(n->name);
        if (old >= 0 && syms[old].depth == depth)
            failat(n->line, 1, "redeclaration of '%s'", n->name);
        if (nsym >= MAXSYM)
            failat(n->line, 1, "symbol table full");
        strcpy(syms[nsym].name, n->name);
        syms[nsym].depth = depth;
        syms[nsym].slot = slots++;
        syms[nsym].active = 1;
        n->bind = nsym++;
        return;
    }
    if (n->k == N_ASSIGN)
    {
        n->bind = lookup(n->name);
        if (n->bind < 0)
            failat(n->line, 1, "assignment to undeclared variable '%s'", n->name);
        bind_expr(n->a);
        return;
    }
    if (n->k == N_SCAN)
    {
        n->bind = lookup(n->name);
        if (n->bind < 0)
            failat(n->line, 1, "scanf of undeclared variable '%s'", n->name);
        return;
    }
    if (n->k == N_IF || n->k == N_WHILE)
    {
        bind_expr(n->a);
        semantic(n->b);
        semantic(n->c);
        return;
    }
    if (n->k == N_FOR)
    {
        if (n->a)
        {
            int i = lookup(n->a->name);
            if (i < 0)
                failat(n->a->line, 1, "assignment to undeclared variable '%s'", n->a->name);
            n->a->bind = i;
            bind_expr(n->a->a);
        }
        bind_expr(n->b);
        semantic(n->d);
        if (n->c)
        {
            int i = lookup(n->c->name);
            if (i < 0)
                failat(n->c->line, 1, "assignment to undeclared variable '%s'", n->c->name);
            n->c->bind = i;
            bind_expr(n->c->a);
        }
        return;
    }
    if (n->k == N_RETURN || n->k == N_PRINT)
    {
        bind_expr(n->a);
        return;
    }
    bind_expr(n);
}
