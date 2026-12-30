// 语义分析按源码顺序登记声明，把 AST 中的变量名绑定到 syms 下标；这里不检查变量是否已初始化。
#include "compiler.h"

// 从后往前找仍有效的声明，内层同名变量优先；返回 -1 表示当前位置不可见。
int lookup(const char *s)
{
    for (int i = nsym - 1; i >= 0; i--)
        if (syms[i].active && !strcmp(syms[i].name, s))
            return i;
    return -1;
}
// 递归检查表达式中的变量读取。常量不需要查表，省略的条件等空节点直接跳过。
// 返回表达式的类型（CT_INT/CT_FLOAT/CT_CHAR），并把类型写回 n->ct。
// 规则：float 与 int/char 混合运算时提升为 float；比较结果为 int；逻辑结果为 int。
// 字符可以与整数混用，char 参与算术时按 int 处理（C 语言里的整型提升）。
int bind_expr(Node *n)
{
    if (!n)
        return CT_INT;
    if (n->k == N_VAR)
    {
        int i = lookup(n->name);
        if (i < 0)
            failat(n->line, n->col, "use of undeclared variable '%s'", n->name);
        n->bind = i;
        n->ct = syms[i].ct;
        return n->ct;
    }
    if (n->k == N_CONST)
        return n->ct;
    if (n->k == N_UN)
    {
        int t = bind_expr(n->a);
        if (n->op == T_NOT)
        {
            n->ct = CT_INT;
            return CT_INT;
        }
        // 一元正负：保持操作数类型；char 按 int 处理。
        n->ct = t == CT_FLOAT ? CT_FLOAT : CT_INT;
        return n->ct;
    }
    if (n->k == N_BIN)
    {
        int ta = bind_expr(n->a);
        int tb = bind_expr(n->b);
        if (n->op == T_AND || n->op == T_OR || n->op == T_EQ || n->op == T_NE || n->op == T_LT ||
            n->op == T_LE || n->op == T_GT || n->op == T_GE)
        {
            n->ct = CT_INT;
            return CT_INT;
        }
        // 算术运算：只要操作数有 float，结果就是 float。
        n->ct = (ta == CT_FLOAT || tb == CT_FLOAT) ? CT_FLOAT : CT_INT;
        return n->ct;
    }
    return CT_INT;
}

// 返回变量类型；未声明时直接报错。用于 scanf 目标。
static int var_type(Node *n, const char *what)
{
    int i = lookup(n->name);
    if (i < 0)
        failat(n->line, n->col, "%s undeclared variable '%s'", what, n->name);
    n->bind = i;
    n->ct = syms[i].ct;
    return n->ct;
}
// 这次遍历只建立语义信息，不执行程序：即便条件恒假，分支内的未声明名字也要报错。
// 离开本阶段后，IR 可凭 bind 找具体变量，凭表达式 ct 决定是否插入类型提升。
void semantic(Node *n)
{
    if (!n)
        return;
    // 进入块后只按 next 顺序处理，尚未遇到的声明不能提前生效。
    if (n->k == N_BLOCK)
    {
        depth++;
        for (Node *x = n->a; x; x = x->next)
            semantic(x);
        // 离开块只取消可见性，不删除记录。后续 IR 仍要通过 bind 找到原声明的 slot。
        for (int i = 0; i < nsym; i++)
            if (syms[i].active && syms[i].depth == depth)
                syms[i].active = 0;
        depth--;
        return;
    }
    // 同层重名才报错；遮蔽外层变量时分配独立栈槽，避免内层赋值改写外层值。
    if (n->k == N_DECL)
    {
        int old = lookup(n->name);
        if (old >= 0 && syms[old].depth == depth)
            failat(n->line, n->col, "redeclaration of '%s'", n->name);
        if (nsym >= MAXSYM)
            failat(n->line, n->col, "symbol table full");
        strcpy(syms[nsym].name, n->name);
        syms[nsym].depth = depth;
        // 栈槽按字节偏移分配：int/char 4 字节，float 8 字节且 8 字节对齐。
        {
            int sz = symsize(n->ct);
            int off = slots + sz;
            if (n->ct == CT_FLOAT && (off % 8) != 0)
                off = slots + 4 + sz;
            slots = off;
            syms[nsym].slot = off;
        }
        syms[nsym].active = 1;
        syms[nsym].ct = n->ct;
        // 例如 nsym 原为 2，本次声明写在 syms[2]。后置 ++ 先把 2 赋给 bind，再让 nsym 变成 3。
        // bind 是符号表下标，不是运行时的变量值；变量的实际存储位置记录在 syms[2].slot。
        n->bind = nsym++;
        return;
    }
    // 左值名字保存在赋值节点自身，右值是 a 子树，两边都必须能找到声明。
    // 赋值不做类型转换：左边与右边类型不同时直接报错。
    if (n->k == N_ASSIGN)
    {
        n->bind = lookup(n->name);
        if (n->bind < 0)
            failat(n->line, n->col, "assignment to undeclared variable '%s'", n->name);
        int tr = bind_expr(n->a);
        int tl = syms[n->bind].ct;
        if (tl != tr)
            failat(n->line, n->col, "type mismatch: cannot assign %s to %s variable '%s'", ctname(tr), ctname(tl), n->name);
        return;
    }
    // scanf 的目标是写入位置，也需要绑定，即使之前从未读取过它。
    if (n->k == N_SCAN)
    {
        var_type(n, "scanf of");
        return;
    }
    // 条件按表达式检查，分支按语句检查。即使运行时只走一条路径，两边也都要合法。
    if (n->k == N_IF || n->k == N_WHILE)
    {
        bind_expr(n->a);
        semantic(n->b);
        semantic(n->c);
        return;
    }
    // 按初始化、条件、循环体、迭代检查。退出循环体的块后，迭代赋值不能引用块内的局部声明。
    if (n->k == N_FOR)
    {
        if (n->a)
        {
            int i = lookup(n->a->name);
            if (i < 0)
                failat(n->a->line, n->a->col, "assignment to undeclared variable '%s'", n->a->name);
            n->a->bind = i;
            int tr = bind_expr(n->a->a);
            if (syms[i].ct != tr)
                failat(n->a->line, n->a->col, "type mismatch: cannot assign %s to %s variable '%s'", ctname(tr), ctname(syms[i].ct), n->a->name);
        }
        bind_expr(n->b);
        semantic(n->d);
        if (n->c)
        {
            int i = lookup(n->c->name);
            if (i < 0)
                failat(n->c->line, n->c->col, "assignment to undeclared variable '%s'", n->c->name);
            n->c->bind = i;
            int tr = bind_expr(n->c->a);
            if (syms[i].ct != tr)
                failat(n->c->line, n->c->col, "type mismatch: cannot assign %s to %s variable '%s'", ctname(tr), ctname(syms[i].ct), n->c->name);
        }
        return;
    }
    // 返回值和输出参数都只读取表达式，不引入新的声明。
    if (n->k == N_RETURN || n->k == N_PRINT)
    {
        bind_expr(n->a);
        return;
    }
    bind_expr(n);
}
