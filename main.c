#include "compiler.h"

static void usage(const char *name)
{
    fprintf(stderr, "usage: %s <source.mc> [--tokens|--ir|--ir-raw|--asm output.s|--asm-raw output.s]\n", name);
}

int main(int argc, char **argv)
{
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

    path = argv[1];
    src = readfile(path);
    lex();
    if (!strcmp(mode, "--tokens"))
    {
        for (int i = 0; i < nt; i++)
            printf("%d:%d %-10d %s\n", ts[i].line, ts[i].col, ts[i].k, ts[i].s);
        return 0;
    }
    Node *root = program();
    expect(T_EOF, "end of file");
    semantic(root);
    genstmt(root);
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
    asmout(argv[3]);
    fprintf(stderr, "generated %s (assemble with MinGW-w64 GCC)\n", argv[3]);
    return 0;
}
