// 命令行入口：输出模式决定编译停在哪一阶段，raw 只决定是否跳过局部优化。
#include "compiler.h"

static void usage(const char *name)
{
    fprintf(stderr, "usage: %s <source.mc> [--tokens|--ir|--ir-raw|--asm output.s|--asm-raw output.s]\n", name);
}

int main(int argc, char **argv)
{
    // 先检查参数数量，再访问路径和模式。用法错误返回 2，区别于编译阶段的错误。
    if (argc < 3 || argc > 4)
    {
        usage(argv[0]);
        return 2;
    }
    const char *mode = argc >= 3 ? argv[2] : "--asm";
    int asm_mode = !strcmp(mode, "--asm") || !strcmp(mode, "--asm-raw");
    int ir_mode = !strcmp(mode, "--ir") || !strcmp(mode, "--ir-raw");
    if (strcmp(mode, "--tokens") && !asm_mode && !ir_mode)
    {
        fprintf(stderr, "unknown option: %s\n", mode);
        usage(argv[0]);
        return 2;
    }
    // 只有汇编模式写文件，必须多给一个输出路径；Token 和 IR 直接写到标准输出。
    if ((!asm_mode && argc == 4) || (asm_mode && argc == 3))
    {
        fprintf(stderr, "%s requires exactly one output path\n", mode);
        usage(argv[0]);
        return 2;
    }
    if (!asm_mode && !ir_mode && argc != 3)
    {
        fprintf(stderr, "--tokens takes no additional arguments\n");
        usage(argv[0]);
        return 2;
    }

    // 先保存路径供 failat 定位错误，再把源文件读到 src，由 lex 填充 ts。
    path = argv[1];
    src = readfile(path);
    lex();
    // 词法展示不要求语法正确，输出每个 Token 的位置、类别编号和原文后即可结束。
    if (!strcmp(mode, "--tokens"))
    {
        for (int i = 0; i < nt; i++)
            printf("%d:%d %-10d %s\n", ts[i].line, ts[i].col, ts[i].k, ts[i].s);
        return 0;
    }
    // program 只解析一个 main。检查 T_EOF 可拒绝右花括号后多出的内容，例如第二个函数。
    // root 不是源码字符串，而是指向语法树根节点的指针。下面三个阶段拿的是同一棵树：
    // program 建树，semantic 在节点上填绑定和类型，genstmt 读这些信息并另写四元式数组 qs。
    Node *root = program();
    expect(T_EOF, "end of file");
    // 先把变量引用绑定到具体声明，生成四元式时才知道同名变量各自使用哪个栈槽。
    semantic(root);
    genstmt(root);
    // 在 IR 末尾补函数的自然出口：最后一个基本块若没有 return，就返回 0。
    // 先前分支中已有的 return 仍直接结束函数，不会执行这个默认返回。
    if(!nq || qs[nq-1].op != Q_RET) emit(Q_RET,"#0",0,0);
    // 两种 raw 模式都保留原始 qs，便于用同一份源码对照优化前后的 IR 和汇编。
    int raw = !strcmp(mode, "--ir-raw") || !strcmp(mode, "--asm-raw");
    if (ir_mode)
    {
        if (!raw)
            optimize();
        printir(stdout);
        return 0;
    }
    if (!raw)
        optimize();
    // 这里只生成汇编文本，后续汇编和链接由外部工具链完成。
    asmout(argv[3]);
    fprintf(stderr, "generated %s (assemble with MinGW-w64 GCC)\n", argv[3]);
    return 0;
}
