// 局部优化分三步：传播并化简、按值编号复用表达式、清理死定义。所有判断都限制在当前基本块。
#include "compiler.h"
static int tempname(const char *s) { return s[0] == 't' && isdigit((unsigned char)s[1]); }
// 这里只统计把结果写入 r 的指令。Q_SCAN 写的是 a，需要单独处理。
static int defines(Quad *q) { return q->op == Q_MOV || q->op == Q_ADD || q->op == Q_SUB || q->op == Q_MUL || q->op == Q_DIV || q->op == Q_NEG || q->op == Q_NOT || q->op == Q_CMP || q->op == Q_FCMP || q->op == Q_I2F || q->op == Q_F2I; }
// 假设记录了 x = y，改写 x 或 y 都会使这条替换规则失效。删除后原位置移入新项，需再次检查。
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
// 只有读取操作数才算使用。跳转目标是标签，scanf 的地址是写入目标，都不是对旧值的读取。
static int uses(Quad *q, const char *name)
{
    if ((q->op == Q_MOV || q->op == Q_NEG || q->op == Q_NOT || q->op == Q_JNZ || q->op == Q_PRINT || q->op == Q_RET || q->op == Q_I2F || q->op == Q_F2I) && !strcmp(q->a, name))
        return 1;
    if ((q->op == Q_ADD || q->op == Q_SUB || q->op == Q_MUL || q->op == Q_DIV || q->op == Q_CMP || q->op == Q_FCMP) && (!strcmp(q->a, name) || !strcmp(q->b, name)))
        return 1;
    return 0;
}
static long immval(const char *s) { return strtol(s + 1, 0, 10); }
static void setimm(char *s, long v) { sprintf(s, "#%ld", v); }
// 处理左闭右开区间 [begin, end)。数组可复用，但每块从 nc = 0 开始，不能假定前驱路径的值一致。
/* A region ends at an observable instruction. Build the whole value DAG first,
   then replay its ordered destination bindings to reconstruct quadruples. */
typedef struct { int op, rel, fp, left, right; } ValueNode;
typedef struct { char name[MAXNAME]; int initial, value; } Binding;
typedef struct { int value, dst, copy, fp; } WriteEvent;
static ValueNode graph[4*MAXQ+1];
static Binding binding[3*MAXQ+1];
static WriteEvent event[MAXQ];
static int nv, nb;
static int symbol_id(const char *name)
{
    for(int i=0;i<nb;i++) if(!strcmp(binding[i].name,name)) return i;
    int id=nb++; strcpy(binding[id].name,name);
    binding[id].initial=binding[id].value=nv;
    graph[nv++]=(ValueNode){-1,0,0,-1,-1}; return id;
}
static int holder(int value)
{
    for(int i=0;i<nb;i++) if(binding[i].value==value) return i;
    return -1;
}
static void rebuild_region(int lo,int hi)
{
    nb=nv=0;
    for(int i=lo;i<hi;i++) {
        Quad *q=&qs[i]; int a=binding[symbol_id(q->a)].value;
        int b=q->b[0]?binding[symbol_id(q->b)].value:-1;
        int dst=symbol_id(q->r), v=a;
        if(q->op!=Q_MOV){
            for(v=0;v<nv;v++) if(graph[v].op==(int)q->op && graph[v].rel==(int)q->rel && graph[v].fp==q->f && graph[v].left==a && graph[v].right==b) break;
            if(v==nv) graph[nv++]=(ValueNode){q->op,q->rel,q->f,a,b};
        }
        binding[dst].value=v;
        event[i-lo]=(WriteEvent){v,dst,q->op==Q_MOV,q->f};
    }
    for(int k=0;k<nb;k++) binding[k].value=binding[k].initial;
    for(int i=lo;i<hi;i++) {
        WriteEvent e=event[i-lo]; ValueNode n=graph[e.value];
        int rep=holder(e.value); Quad out={0};
        strcpy(out.r,binding[e.dst].name);
        if(rep>=0){
            out.op=Q_MOV; strcpy(out.a,binding[rep].name);
            out.f=e.copy?e.fp:(n.op==Q_FCMP?0:n.op==Q_I2F?1:n.op==Q_F2I?0:n.fp);
        }else{
            int a=holder(n.left), b=n.right<0?-1:holder(n.right);
            if(a<0 || (n.right>=0 && b<0)){ failat(1,1,"internal DAG operand unavailable"); return; }
            out.op=(QOp)n.op; out.rel=(TK)n.rel; out.f=n.fp;
            strcpy(out.a,binding[a].name); if(b>=0) strcpy(out.b,binding[b].name);
        }
        qs[i]=out; binding[e.dst].value=e.value;
    }
}

void optimize_block(int begin, int end)
{
    static char cname[MAXSYM + MAXQ][MAXNAME], cval[MAXSYM + MAXQ][MAXNAME];
    int nc = 0;
    /* 第一遍：在块内传播已知常量和复制关系。 */
    for (int i = begin; i < end; i++)
    {
        Quad *q = &qs[i];
        /* 输入目标必须保留为地址；写入后撤销依赖旧值的记录。 */
        if (q->op == Q_SCAN)
        {
            kill_facts(cname, cval, &nc, q->a);
            continue;
        }
        // 从新到旧查找 a、b 的替代值；先处理读取，再让本条指令的写入使旧记录失效。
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
        /* 右侧已处理完，现在撤销目标及引用它的替换关系。 */
        kill_facts(cname, cval, &nc, q->r);
        if(q->f) continue;
        if (q->op == Q_ADD || q->op == Q_SUB || q->op == Q_MUL || q->op == Q_DIV)
        {
            if (q->a[0] == '#' && q->b[0] == '#')
            {
                // 用更宽的类型试算。除数为 0 或结果超出有符号 32 位时，不把这条二元运算折叠成常量。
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
            // 加减 0、乘 1 或乘 0 可改写为 Q_MOV。只用一个源操作数时要清空 b。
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
        // 把原有赋值和化简后的赋值都登记为 cname → cval，供后续指令替换。
        if (q->op == Q_MOV && nc < MAXSYM + MAXQ)
        {
            strcpy(cname[nc], q->r);
            strcpy(cval[nc], q->a);
            nc++;
        }
    }
    for(int i=begin;i<end;){
        if(!defines(&qs[i])){i++;continue;}
        int j=i+1; while(j<end && defines(&qs[j])) j++;
        rebuild_region(i,j); i=j;
    }
    /* 第三遍：逆序检查定义。临时量可能在后续基本块被读取（例如 && / || 的值在
       两个分支块里分别写入，再在汇合块使用），因此要扫描整段 IR 而不是只看本块。
       源变量可能在下一块使用，只有本块内先被覆盖、此前又没有读取时才删除旧定义。 */
    for (int i = end - 1; i >= begin; i--)
        if (defines(&qs[i]))
        {
            int dead = 0;
            if (tempname(qs[i].r))
            {
                dead = 1;
                for (int j = i + 1; j < nq; j++)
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
            // 先标记而不移动指令，保持当前块及后续块的下标稳定。
            /* Integer division may trap even when its result is dead. */
            if (dead && !(qs[i].op == Q_DIV && !qs[i].f))
                qs[i].op = (QOp)-1;
        }
}
// 标签可能是跳转入口，因此先结束前一块并保留标签。到达 nq 时还要处理没有跳转结尾的最后一块。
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
        // 跳转或返回结束当前块，但它们仍可能读取条件或返回值，故区间要包含第 i 条。
        if (qs[i].op == Q_JMP || qs[i].op == Q_JNZ || qs[i].op == Q_RET)
        {
            optimize_block(start, i + 1);
            start = i + 1;
        }
    }
    // 按原顺序把未标记的指令移到前面，w 就是压缩后有效的四元式数量。
    int w = 0;
    for (int i = 0; i < nq; i++)
        if ((int)qs[i].op != -1)
            qs[w++] = qs[i];
    nq = w;
}
