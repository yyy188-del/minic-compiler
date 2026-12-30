/* 优化分两层：块内用传播与值 DAG 减少重复计算；跨块沿控制流图判断哪些结果还需要。
   例如 x=a*b+a*b：两次乘法能共享，是因为操作数的值未变；能否删掉写 x，
   则要看所有后继是否还读取 x。这两个问题分别由 rebuild_region 和 transfer 处理。 */
#include "compiler.h"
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
// 每个名字首次出现时先建立代表其入口值的叶子。名字是存储位置，value 是该位置当前持有的值；
// 写入只更新绑定，不改动旧节点，因而重写 a 不会改变此前用旧 a 算出的乘积。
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
    // 上一遍建立了值图和按原顺序排列的写事件，现在把绑定退回区域入口，再逐条还原。
    // 某个节点存在不代表它还可读取：只有 holder 找到当前仍保存它的名字，才能直接复制。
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
    // 只对连续的定义指令建一张 DAG。遇到输入、输出或跳转就结束区域，不把运算挪过这些指令。
    for(int i=begin;i<end;){
        if(!defines(&qs[i])){i++;continue;}
        int j=i+1; while(j<end && defines(&qs[j])) j++;
        rebuild_region(i,j); i=j;
    }
 }

/* CFG edges refer to original instruction ranges until the final compaction. */
typedef struct { int lo, hi, jump, fall; } Block;
static Block blocks[MAXQ];
static int target[MAXQ];
typedef unsigned long long Bits;
// 位集合不能混淆 t0 和 @4。临时量直接用编号；变量偏移按 4 字节压缩后放到另一区间。
// 这里的编号只用于分析，不是后端的实际栈地址。立即数和标签不占活跃位。
static int value_id(const char *s)
{
    if (*s == 't') return atoi(s+1);
    if (*s == '@') return temps + atoi(s+1)/4;
    return -1; /* immediate, label or absent operand */
}
static void read_value(Bits *live, const char *name)
{
    int v=value_id(name);
    if(v>=0) live[v/64] |= 1ULL << (v%64);
}
/* Backward demand transfer: a removable dead definition needs no inputs.
   In the solve phase nothing is modified; only the final replay marks deletion. */
static void transfer(Block b, Bits *live, int mark)
{
    for(int i=b.hi-1;i>=b.lo;i--){
        Quad *q=&qs[i];
        if(defines(q) || q->op==Q_SCAN){
            int v=value_id(q->op==Q_SCAN?q->a:q->r);
            if(v<0) failat(1,1,"internal CFG: invalid destination");
            // 把活跃集合当作一排开关：每个 64 位整数放 64 个开关。例如 v=70 属于 live[1] 的第 6 位（从 0 数）。
            // 1ULL << 6 只点亮那一位；live[1] & mask 非零就表示后续还需要这个值。下方 &= ~mask 只清这一位。
            Bits mask=1ULL<<(v%64);
            if(!(live[v/64]&mask) && q->op!=Q_SCAN && !(q->op==Q_DIV && !q->f)){
                if(mark) q->op=(QOp)-1;
                continue;
            }
            // 倒着经过一次写入时，后面需要的是新值，不是目的地的旧值。先清目标位，再加入源。
            // 这个次序能正确处理 x=x+1；scanf 只定义 x，不会把输入前的 x 重新标成活跃。
            live[v/64] &= ~mask;
            if(q->op!=Q_SCAN){read_value(live,q->a);read_value(live,q->b);}
        }else if(q->op==Q_PRINT || q->op==Q_JNZ || q->op==Q_RET) read_value(live,q->a);
    }
}
void optimize(void)
{
    if(!nq) return;
    int count=0, words=(temps+slots/4+1+63)/64;
    // 先切块并登记标签，后连边：向前跳转的目标此时可能还没扫描到。hi 指向块尾后一条。
    for(int i=0;i<nq;){
        int lo=i++;
        while(i<nq && qs[i].op!=Q_LABEL && qs[i-1].op!=Q_JMP && qs[i-1].op!=Q_JNZ && qs[i-1].op!=Q_RET) i++;
        blocks[count]=(Block){lo,i,-1,-1};
        if(qs[lo].op==Q_LABEL) target[atoi(qs[lo].a+1)]=count;
        optimize_block(lo,i);
        count++;
    }
    // jump 是显式目标，fall 是顺序后继。条件跳转两者都要保留；无条件跳转没有 fall，return 没有后继。
    for(int k=0;k<count;k++){
        Block *b=&blocks[k]; Quad *q=&qs[b->hi-1];
        if(q->op==Q_JMP || q->op==Q_JNZ) b->jump=target[atoi((q->op==Q_JMP?q->a:q->b)+1)];
        if(q->op!=Q_JMP && q->op!=Q_RET && k+1<count) b->fall=k+1;
    }
    Bits *in=calloc((size_t)count*words,sizeof *in), *live=malloc(words*sizeof *live);
    if(!in || !live) failat(1,1,"out of memory in CFG analysis");
    /* Union successor demands, including loop back edges, to a fixed point. */
    int stable=0;
    for(;;){
        int changed=0;
        for(int k=count-1;k>=0;k--){
            Block b=blocks[k];
            // in 是按块连续存放的表：块 k 的第 j 个字在 in[k*words+j]。后继为 -1 表示没有这条边，取空集 0。
            // 这里用按位或 |，不是逻辑或 ||：若两条路分别需要 x 和 y，合并后两个变量的位都必须保留。
            for(int j=0;j<words;j++) live[j]=(b.jump<0?0:in[b.jump*words+j]) | (b.fall<0?0:in[b.fall*words+j]);
            transfer(b,live,stable);
            // in+k*words 指向本块旧的入口集合；live 是刚逆推出来的新集合。memcmp 返回 0 才表示相同。
            // 不同就复制新集合并设置 changed，使下一轮能把这次变化传到前驱块。
            if(memcmp(in+k*words,live,words*sizeof *live)){
                memcpy(in+k*words,live,words*sizeof *live);changed=1;
            }
        }
        // 一轮没有变化只说明需求已稳定。再完整扫描一次（mark=1）才真正标记删除，
        // 避免循环回边的需求还没传回来时就丢掉必要定义。最后统一压缩，保证块下标在分析中不变。
        if(stable) break;
        stable=!changed;
    }
    free(in);free(live);
    int w=0;
    for(int i=0;i<nq;i++) if((int)qs[i].op!=-1) qs[w++]=qs[i];
    nq=w;
}
