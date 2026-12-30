// 递归下降解析：从 pos 读取 Token，返回 AST 子树。每层只消耗属于自己的语法成分。
#include "compiler.h"
// 节点来自固定数组，返回的指针可直接连接成树。清零使缺省分支和语句链尾指针为空。
Node *node(NK k, int l)
{
    if (nn >= MAXN)
        failat(l, 1, "AST node limit exceeded");
    Node *n = &nodes[nn++];
    memset(n, 0, sizeof *n);
    n->k = k;
    n->line = l;
    n->col = 1;
    return n;
}
Node *expr(void);
Node *stmt(void);
Node *block(void);
// 数字和变量形成叶子。先复制当前 Token，因为 accept 成功后游标已指向下一项。
// 阅读表达式分析时，从 expr → land → eq → rel → add → mul → primary 跟进。
// 例如 a+b*c：mul 先返回 b*c 子树；add 只负责把它接到加号右侧，不在此计算数值。
Node *primary(void)
{
    Token t = *cur();
    if (accept(T_NUM))
    {
        Node *n = node(N_CONST, t.line);
        n->col = t.col;
        n->ct = CT_INT;
        n->val = t.v;
        return n;
    }
    if (accept(T_FLOAT))
    {
        Node *n = node(N_CONST, t.line);
        n->col = t.col;
        n->ct = CT_FLOAT;
        n->fv = t.fv;
        return n;
    }
    if (accept(T_CHAR))
    {
        Node *n = node(N_CONST, t.line);
        n->col = t.col;
        n->ct = CT_CHAR;
        n->val = t.v;
        return n;
    }
    if (accept(T_ID))
    {
        Node *n = node(N_VAR, t.line);
        n->col=t.col;
        strcpy(n->name, t.s);
        return n;
    }
    // 括号内从最低优先级重新解析，分组关系已体现在子树中，无需另存括号节点。
    if (accept(T_LP))
    {
        Node *n = expr();
        expect(T_RP, ")");
        return n;
    }
    // 一元运算递归读取紧邻的操作数，因此 !-x 解析为 !(-x)，不会吞掉后面的乘除。
    if (accept(T_MINUS) || accept(T_NOT) || accept(T_PLUS))
    {
        TK op = ts[pos - 1].k;
        Node *n = node(N_UN, t.line);
        n->col = t.col;
        n->op = op;
        n->a = primary();
        return n;
    }
    failat(t.line, t.col, "expected expression");
    return 0;
}
// 同级运算每次把已形成的树作为新左子树，保证 a / b / c 按 (a / b) / c 结合。
Node *mul(void)
{
    Node *n = primary();
    // cur() 返回当前 Token 的地址；箭头 ->k 表示取它的种别。|| 表示两种情况满足一种即可。
    // 读 a*b+c 时，循环处理完 *b 就在 + 处停下，不消费 +；外层 add 会接着读它。
    while (cur()->k == T_MUL || cur()->k == T_DIV)
    {
        Token t = *cur();
        pos++;
        Node *r = node(N_BIN, t.line);
        r->col = t.col;
        r->op = t.k;
        r->a = n;
        r->b = primary();
        n = r;
    }
    return n;
}
// 加减两侧都先交给 mul，因此 a + b * c 的右子树是完整的 b * c。
Node *add(void)
{
    Node *n = mul();
    while (cur()->k == T_PLUS || cur()->k == T_MINUS)
    {
        Token t = *cur();
        pos++;
        Node *r = node(N_BIN, t.line);
        r->col = t.col;
        r->op = t.k;
        r->a = n;
        r->b = mul();
        n = r;
    }
    return n;
}
// 关系比较的两端先完成加减运算。
Node *rel(void)
{
    Node *n = add();
    while (cur()->k == T_LT || cur()->k == T_LE || cur()->k == T_GT || cur()->k == T_GE)
    {
        Token t = *cur();
        pos++;
        Node *r = node(N_BIN, t.line);
        r->col = t.col;
        r->op = t.k;
        r->a = n;
        r->b = add();
        n = r;
    }
    return n;
}
// 相等比较比关系比较优先级低，a == b < c 等价于 a == (b < c)。
Node *eq(void)
{
    Node *n = rel();
    while (cur()->k == T_EQ || cur()->k == T_NE)
    {
        Token t = *cur();
        pos++;
        Node *r = node(N_BIN, t.line);
        r->col = t.col;
        r->op = t.k;
        r->a = n;
        r->b = rel();
        n = r;
    }
    return n;
}
// 这里记录逻辑与的左右子树；是否执行右侧由 ir.c 的 gencond 用跳转控制。
Node *land(void)
{
    Node *n = eq();
    while (accept(T_AND))
    {
        Node *r = node(N_BIN, ts[pos - 1].line);
        r->col = ts[pos - 1].col;
        r->op = T_AND;
        r->a = n;
        r->b = eq();
        n = r;
    }
    return n;
}
// 表达式入口从逻辑或开始；每个操作数先交给 land，使 && 比逻辑或 结合得更紧。
Node *expr(void)
{
    Node *n = land();
    while (accept(T_OR))
    {
        Node *r = node(N_BIN, ts[pos - 1].line);
        r->col = ts[pos - 1].col;
        r->op = T_OR;
        r->a = n;
        r->b = land();
        n = r;
    }
    return n;
}
// 普通赋值由本函数消费分号；for 头部传入 0，分隔符统一由外层解析。
Node *assignment(int semicolon)
{
    Token t = *cur();
    expect(T_ID, "identifier");
    Node *n = node(N_ASSIGN, t.line);
    n->col = t.col;
    strcpy(n->name, t.s);
    expect(T_ASSIGN, "'='");
    n->a = expr();
    if (semicolon)
        expect(T_SEMI, "';'");
    return n;
}
// 遇到文件末尾也停止读语句，再由 expect 报告缺少的右花括号。
Node *block(void)
{
    Token t = *cur();
    expect(T_LB, "'{'");
    // tail 指向下一个待填的指针位置。一次声明可能返回整条链，必须走到链尾才能接下一句。
    Node *n = node(N_BLOCK, t.line), **tail = &n->a;
    while (cur()->k != T_RB && cur()->k != T_EOF)
    {
        Node *x = stmt();
        // 举例：读到块内第一句时，tail 是 n->a 的地址，*tail = x 就是 n->a = x。
        // 下面的 & 取地址：如果 x 是单个节点，循环后 tail 指向 x->next 这个指针字段；
        // 读到第二句时，同一句 *tail = x 写入的已是上一句的 next，而不是块的开头。
        *tail = x;
        while (*tail)
            tail = &(*tail)->next;
    }
    expect(T_RB, "'}'");
    return n;
}
// 根据语句首个 Token 选择解析规则。控制体只能接普通语句或块，不能直接接 int 声明。
Node *stmt(void)
{
    Token t = *cur();
    if (cur()->k == T_LB)
        return block();
    // 把 int a, b 拆成两个 N_DECL，用 next 连接，便于按声明顺序逐个登记符号。
    // float、char 与 int 走同一条路径，节点用 ct 记录变量类型。
    if (cur()->k == T_INT || cur()->k == T_FLOAT_KW || cur()->k == T_CHAR_KW)
    {
        TK type = cur()->k;
        int ct = type == T_INT ? CT_INT : type == T_FLOAT_KW ? CT_FLOAT : CT_CHAR;
        pos++;
        // int a=2, b=a+1 展开为声明 a、赋值 a、声明 b、赋值 b。
        // 复用普通赋值的类型检查和 IR；后一个初始化式能看到前面的声明。
        Node *n = NULL, **tail = &n;
        do {
            Token id = *cur();
            expect(T_ID, "identifier");
            Node *decl = node(N_DECL, id.line);
            decl->col = id.col;
            decl->ct = ct;
            strcpy(decl->name, id.s);
            *tail = decl;
            tail = &decl->next;
            if (accept(T_ASSIGN)) {
                Node *init = node(N_ASSIGN, id.line);
                init->col = id.col;
                strcpy(init->name, id.s);
                init->a = expr();
                *tail = init;
                tail = &init->next;
            }
        } while (accept(T_COMMA));
        expect(T_SEMI, "';'");
        return n;
    }
    // 先递归解析真分支，内部的 if 有机会先匹配 else，因此 else 归最近的未配对 if。
    if (accept(T_IF))
    {
        Node *n = node(N_IF, t.line);
        expect(T_LP, "'('");
        n->a = expr();
        expect(T_RP, "')'");
        if (cur()->k == T_INT || cur()->k == T_FLOAT_KW || cur()->k == T_CHAR_KW)
            failat(cur()->line, cur()->col, "declaration must be inside a block");
        n->b = stmt();
        if (accept(T_ELSE))
        {
            if (cur()->k == T_INT || cur()->k == T_FLOAT_KW || cur()->k == T_CHAR_KW)
                failat(cur()->line, cur()->col, "declaration must be inside a block");
            n->c = stmt();
        }
        return n;
    }
    // 条件存入 a，循环体存入 b；回到条件处的跳转留给 IR 阶段生成。
    if (accept(T_WHILE))
    {
        Node *n = node(N_WHILE, t.line);
        expect(T_LP, "'('");
        n->a = expr();
        expect(T_RP, "')'");
        if (cur()->k == T_INT || cur()->k == T_FLOAT_KW || cur()->k == T_CHAR_KW)
            failat(cur()->line, cur()->col, "declaration must be inside a block");
        n->b = stmt();
        return n;
    }
    // 用两个分号和右括号判断三项是否省略。a、c 只接赋值，b 接条件表达式，d 保存循环体。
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
        if (cur()->k == T_INT || cur()->k == T_FLOAT_KW || cur()->k == T_CHAR_KW)
            failat(cur()->line, cur()->col, "declaration must be inside a block");
        n->d = stmt();
        return n;
    }
    // 分号紧跟 return 时不构造表达式，genstmt 会使用默认返回值 0。
    if (accept(T_RETURN))
    {
        Node *n = node(N_RETURN, t.line);
        if (cur()->k != T_SEMI)
            n->a = expr();
        expect(T_SEMI, "';'");
        return n;
    }
    // 简化的 printf 只接一个表达式，格式串由汇编后端提供。
    if (accept(T_PRINT))
    {
        Node *n = node(N_PRINT, t.line);
        expect(T_LP, "'('");
        n->a = expr();
        expect(T_RP, "')'");
        expect(T_SEMI, "';'");
        return n;
    }
    // 输入必须写到变量中，因此只接受 & 加标识符，不接受一般算术表达式。
    if (accept(T_SCAN))
    {
        Node *n = node(N_SCAN, t.line);
        expect(T_LP, "'('");
        expect(T_AMP, "'&'");
        Token id = *cur();
        expect(T_ID, "identifier");
        n->line = id.line; n->col = id.col;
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
// 入口固定为无参数的 int main()，直接用函数体的 N_BLOCK 作为整棵树的根。
Node *program(void)
{
    expect(T_INT, "'int'");
    expect(T_MAIN, "'main'");
    expect(T_LP, "'('");
    expect(T_RP, "')'");
    return block();
}
