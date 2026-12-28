#ifndef MINIC_H
#define MINIC_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#define MAXTOK 4096
#define MAXN 4096
#define MAXSYM 512
#define MAXQ 8192
#define MAXNAME 128
typedef enum
{
    T_EOF,
    T_ID,
    T_NUM,
    T_INT,
    T_MAIN,
    T_IF,
    T_ELSE,
    T_WHILE,
    T_FOR,
    T_RETURN,
    T_PRINT,
    T_SCAN,
    T_LP,
    T_RP,
    T_LB,
    T_RB,
    T_SEMI,
    T_COMMA,
    T_PLUS,
    T_MINUS,
    T_MUL,
    T_DIV,
    T_ASSIGN,
    T_EQ,
    T_NE,
    T_LT,
    T_LE,
    T_GT,
    T_GE,
    T_AND,
    T_OR,
    T_NOT,
    T_AMP
} TK;
typedef struct
{
    TK k;
    char s[MAXNAME];
    long v;
    int line, col;
} Token;
typedef enum
{
    N_BLOCK,
    N_DECL,
    N_ASSIGN,
    N_IF,
    N_WHILE,
    N_FOR,
    N_RETURN,
    N_PRINT,
    N_SCAN,
    N_BIN,
    N_UN,
    N_VAR,
    N_CONST
} NK;
typedef struct Node Node;
struct Node
{
    NK k;
    int line, bind;
    char name[MAXNAME];
    TK op;
    long val;
    Node *a, *b, *c, *d, *next;
};
typedef struct
{
    char name[MAXNAME];
    int depth, slot, active;
} Sym;
typedef enum
{
    Q_LABEL,
    Q_MOV,
    Q_ADD,
    Q_SUB,
    Q_MUL,
    Q_DIV,
    Q_NEG,
    Q_NOT,
    Q_CMP,
    Q_JMP,
    Q_JNZ,
    Q_PRINT,
    Q_SCAN,
    Q_RET
} QOp;
typedef struct
{
    QOp op;
    char a[MAXNAME], b[MAXNAME], r[MAXNAME];
    TK rel;
    long imm;
    int isimm;
} Quad;
extern Token ts[MAXTOK];
extern int nt, pos, line, col;
extern char *src;
extern const char *path;
extern Node nodes[MAXN];
extern int nn;
extern Sym syms[MAXSYM];
extern int nsym, depth, slots;
extern Quad qs[MAXQ];
extern int nq, temps, labels;
int slotof(const char *s);
void failat(int l, int c, const char *fmt, ...);
void lex(void);
Token *cur(void);
int accept(TK k);
void expect(TK k, const char *what);
Node *program(void);
void semantic(Node *n);
void genstmt(Node *n);
void optimize(void);
void printir(FILE *f);
void asmout(const char *outpath);
char *readfile(const char *p);
#endif
