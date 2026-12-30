// 各阶段共用这套数据结构。阅读时可沿 Token → Node → Sym 绑定 → Quad 追踪一条语句。
#ifndef MINIC_H
#define MINIC_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
// 各表按固定容量分配；MAXNAME 包含字符串末尾的空字符，MAXTOK 还要容纳 T_EOF。
#define MAXTOK 4096
#define MAXN 4096
#define MAXSYM 512
#define MAXQ 8192
#define MAXNAME 128
typedef enum
{
    // 用独立的结束标记区分正常读完与缺少右括号等不完整输入。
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
    T_AMP,
    // 新增记号统一追加在末尾，既有种别码的数值不变。
    // float/char 既是类型关键字也是字面量类别：T_FLOAT 表示 1.5 这类实型常量，T_CHAR 表示 'a' 这类字符常量。
    T_FLOAT_KW,
    T_CHAR_KW,
    T_FLOAT,
    T_CHAR
} TK;
// 数据类型：int 与 char 占 4 字节，float 用 64 位双精度表示。
#define CT_INT 0
#define CT_FLOAT 1
#define CT_CHAR 2

typedef struct
{
    // k 供语法分析判断类别，s 保留原文，数字另存转换后的 v；行列指向单词起点。
    TK k;
    char s[MAXNAME];
    long v;    // 整型、字符常量的值
    double fv; // 实型常量的值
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
// NK 区分节点用途。解析时记录 name，语义分析再把 bind 填成 syms 的下标。
// Node 表示源码结构，而 Sym 表示一次声明：不同的 N_VAR 可以通过 bind 指向同一个 Sym。
// 注意不要用 name 判断两个变量是否相同，内外层块可以声明拼写相同的名字。
typedef struct Node Node;
struct Node
{
    NK k;
    int line, col, bind;
    char name[MAXNAME];
    TK op;
    int ct;  // 常量节点自身的类型；语义阶段推导出的类型写回 ct
    long val;
    double fv;
    // 二元运算用 a、b 表示左右子树；if 用 a、b、c 表示条件、真分支、假分支。
    // for 的 a、b、c、d 依次是初始化、条件、迭代、循环体。块从 a 开始沿 next 串联同层语句。
    Node *a, *b, *c, *d, *next;
};
typedef struct
{
    char name[MAXNAME];
    // depth 和 active 决定当前能否查到该声明；slot 是后端使用的存储编号，离开作用域后仍保留。
    int depth, slot, active;
    int ct;   // CT_INT / CT_FLOAT / CT_CHAR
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
    Q_RET,
    // 实型运算与类型转换：Q_FCMP 用 rel 表示比较关系，Q_I2F 把 int/char 提升为 float，Q_F2I 截断为 int。
    Q_FCMP,
    Q_I2F,
    Q_F2I
} QOp;
typedef struct
{
    // 算术指令读 a、b，写 r；Q_CMP 用 rel 区分比较方式。
    // Q_JMP 的目标在 a，Q_JNZ 的条件在 a、目标在 b，Q_SCAN 则向 a 写入。
    QOp op;
    char a[MAXNAME], b[MAXNAME], r[MAXNAME];
    TK rel;
    long imm;
    int isimm;
    int f; // 1 表示这条算术/比较指令按实型（double）处理
} Quad;
// 以下对象只在 core.c 中定义一次。nt 是 Token 总数，pos 是解析器下一次读取的位置。
extern Token ts[MAXTOK];
extern int nt, pos, line, col;
extern char *src;
extern const char *path;
extern Node nodes[MAXN];
extern int nn;
extern Sym syms[MAXSYM];
extern int nsym, depth, slots;
// qs 的前 nq 项是当前 IR；temps 和 labels 分别用于分配临时量和跳转标签。
extern Quad qs[MAXQ];
extern int nq, temps, labels;
// 阶段接口：program 返回块根节点，semantic 原地绑定，genstmt 和 optimize 依次写入、改写 qs。
int slotof(const char *s);
void emit(QOp op, const char *a, const char *b, const char *r);
int symsize(int ct);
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
const char *ctname(int ct);
// 实型立即数格式化为可区分于整数的文本：用 %g 并在需要时保留小数点。
void fmtfimm(char *out, double v);
char *readfile(const char *p);
#endif
