#include "compiler.h"
int main(int argc, char **argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "usage: minic <source.mc> [--tokens|--ir|--ir-raw|--asm output.s|--asm-raw output.s]\n");
        return 2;
    }
    path = argv[1];
    src = readfile(path);
    lex();
    if (argc > 2 && !strcmp(argv[2], "--tokens"))
    {
        for (int i = 0; i < nt; i++)
            printf("%d:%d %-10d %s\n", ts[i].line, ts[i].col, ts[i].k, ts[i].s);
        return 0;
    }
    Node *root = program();
    expect(T_EOF, "end of file");
    semantic(root);
    genstmt(root);
    int raw = argc > 2 && (!strcmp(argv[2], "--ir-raw") || !strcmp(argv[2], "--asm-raw"));
    if (argc > 2 && (!strcmp(argv[2], "--ir") || !strcmp(argv[2], "--ir-raw")))
    {
        if (!raw)
            optimize();
        printir(stdout);
        return 0;
    }
    if (!raw)
        optimize();
    const char *out = "out.s";
    if (argc > 3 && (!strcmp(argv[2], "--asm") || !strcmp(argv[2], "--asm-raw")))
        out = argv[3];
    asmout(out);
    fprintf(stderr, "generated %s (assemble with MinGW-w64 GCC)\n", out);
    return 0;
}
