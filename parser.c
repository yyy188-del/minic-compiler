#include "compiler.h"
Node *node(NK k, int l)
{
    if (nn >= MAXN)
        failat(l, 1, "AST node limit exceeded");
    Node *n = &nodes[nn++];
    memset(n, 0, sizeof *n);
    n->k = k;
    n->line = l;
    return n;
}
Node *expr(void);
Node *stmt(void);
Node *block(void);
Node *primary(void)
{
    Token t = *cur();
    if (accept(T_NUM))
    {
        Node *n = node(N_CONST, t.line);
        n->val = t.v;
        return n;
    }
    if (accept(T_ID))
    {
        Node *n = node(N_VAR, t.line);
        strcpy(n->name, t.s);
        return n;
    }
    if (accept(T_LP))
    {
        Node *n = expr();
        expect(T_RP, ")");
        return n;
    }
    if (accept(T_MINUS) || accept(T_NOT) || accept(T_PLUS))
    {
        TK op = ts[pos - 1].k;
        Node *n = node(N_UN, t.line);
        n->op = op;
        n->a = primary();
        return n;
    }
    failat(t.line, t.col, "expected expression");
    return 0;
}
Node *mul(void)
{
    Node *n = primary();
    while (cur()->k == T_MUL || cur()->k == T_DIV)
    {
        Token t = *cur();
        pos++;
        Node *r = node(N_BIN, t.line);
        r->op = t.k;
        r->a = n;
        r->b = primary();
        n = r;
    }
    return n;
}
Node *add(void)
{
    Node *n = mul();
    while (cur()->k == T_PLUS || cur()->k == T_MINUS)
    {
        Token t = *cur();
        pos++;
        Node *r = node(N_BIN, t.line);
        r->op = t.k;
        r->a = n;
        r->b = mul();
        n = r;
    }
    return n;
}
Node *rel(void)
{
    Node *n = add();
    while (cur()->k == T_LT || cur()->k == T_LE || cur()->k == T_GT || cur()->k == T_GE)
    {
        Token t = *cur();
        pos++;
        Node *r = node(N_BIN, t.line);
        r->op = t.k;
        r->a = n;
        r->b = add();
        n = r;
    }
    return n;
}
Node *eq(void)
{
    Node *n = rel();
    while (cur()->k == T_EQ || cur()->k == T_NE)
    {
        Token t = *cur();
        pos++;
        Node *r = node(N_BIN, t.line);
        r->op = t.k;
        r->a = n;
        r->b = rel();
        n = r;
    }
    return n;
}
Node *land(void)
{
    Node *n = eq();
    while (accept(T_AND))
    {
        Node *r = node(N_BIN, ts[pos - 1].line);
        r->op = T_AND;
        r->a = n;
        r->b = eq();
        n = r;
    }
    return n;
}
Node *expr(void)
{
    Node *n = land();
    while (accept(T_OR))
    {
        Node *r = node(N_BIN, ts[pos - 1].line);
        r->op = T_OR;
        r->a = n;
        r->b = land();
        n = r;
    }
    return n;
}
Node *assignment(int semicolon)
{
    Token t = *cur();
    expect(T_ID, "identifier");
    Node *n = node(N_ASSIGN, t.line);
    strcpy(n->name, t.s);
    expect(T_ASSIGN, "'='");
    n->a = expr();
    if (semicolon)
        expect(T_SEMI, "';'");
    return n;
}
Node *block(void)
{
    Token t = *cur();
    expect(T_LB, "'{'");
    Node *n = node(N_BLOCK, t.line), **tail = &n->a;
    while (cur()->k != T_RB && cur()->k != T_EOF)
    {
        Node *x = stmt();
        *tail = x;
        while (*tail)
            tail = &(*tail)->next;
    }
    expect(T_RB, "'}'");
    return n;
}
Node *stmt(void)
{
    Token t = *cur();
    if (cur()->k == T_LB)
        return block();
    if (accept(T_INT))
    {
        Node *n = node(N_DECL, t.line);
        Token id = *cur();
        expect(T_ID, "identifier");
        strcpy(n->name, id.s);
        Node *last = n;
        while (accept(T_COMMA))
        {
            id = *cur();
            expect(T_ID, "identifier");
            Node *x = node(N_DECL, id.line);
            strcpy(x->name, id.s);
            last->next = x;
            last = x;
        }
        expect(T_SEMI, "';'");
        return n;
    }
    if (accept(T_IF))
    {
        Node *n = node(N_IF, t.line);
        expect(T_LP, "'('");
        n->a = expr();
        expect(T_RP, "')'");
        if (cur()->k == T_INT) failat(cur()->line, cur()->col, "declaration must be inside a block");
        n->b = stmt();
        if (accept(T_ELSE))
        {
            if (cur()->k == T_INT)
                failat(cur()->line, cur()->col, "declaration must be inside a block");
            n->c = stmt();
        }
        return n;
    }
    if (accept(T_WHILE))
    {
        Node *n = node(N_WHILE, t.line);
        expect(T_LP, "'('");
        n->a = expr();
        expect(T_RP, "')'");
        if (cur()->k == T_INT) failat(cur()->line, cur()->col, "declaration must be inside a block");
        n->b = stmt();
        return n;
    }
    if (accept(T_FOR))
    {
        Node *n = node(N_FOR, t.line);
        expect(T_LP, "'('");
        if (cur()->k != T_SEMI)
            n->a = assignment(0);
        expect(T_SEMI, "';'");
        if (cur()->k != T_SEMI)
            n->b = expr();
        expect(T_SEMI, "';'");
        if (cur()->k != T_RP)
            n->c = assignment(0);
        expect(T_RP, "')'");
        if (cur()->k == T_INT) failat(cur()->line, cur()->col, "declaration must be inside a block");
        n->d = stmt();
        return n;
    }
    if (accept(T_RETURN))
    {
        Node *n = node(N_RETURN, t.line);
        if (cur()->k != T_SEMI)
            n->a = expr();
        expect(T_SEMI, "';'");
        return n;
    }
    if (accept(T_PRINT))
    {
        Node *n = node(N_PRINT, t.line);
        expect(T_LP, "'('");
        n->a = expr();
        expect(T_RP, "')'");
        expect(T_SEMI, "';'");
        return n;
    }
    if (accept(T_SCAN))
    {
        Node *n = node(N_SCAN, t.line);
        expect(T_LP, "'('");
        expect(T_AMP, "'&'");
        Token id = *cur();
        expect(T_ID, "identifier");
        strcpy(n->name, id.s);
        expect(T_RP, "')'");
        expect(T_SEMI, "';'");
        return n;
    }
    if (cur()->k == T_ID)
        return assignment(1);
    failat(t.line, t.col, "unexpected token '%s' at statement", t.s);
    return 0;
}
Node *program(void)
{
    expect(T_INT, "'int'");
    expect(T_MAIN, "'main'");
    expect(T_LP, "'('");
    expect(T_RP, "')'");
    return block();
}
