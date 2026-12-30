// 词法分析：用 i 扫描 src，将单词依次写入 ts。解析阶段用 pos 读取 Token，不再逐字符扫描。
#include "compiler.h"
#include <errno.h>
#include <limits.h>
// 首字符只允许字母或下划线，后续还允许数字；转为 unsigned char 后再交给 ctype 判断。
static int isid0(int c) { return isalpha((unsigned char)c) || c == '_'; }
static int isid(int c) { return isalnum((unsigned char)c) || c == '_'; }
void lex(void)
{
    int i = 0;
    while (src[i])
    {
        // 保存起点再向前扫描，这样多字符单词和未闭合注释都能报告起始位置。
        int l = line, c = col;
        char ch = src[i];
        // 空白不生成 Token。换行单独处理，下一行的第一列重新从 1 开始。
        if (ch == ' ' || ch == '\t' || ch == '\r')
        {
            i++;
            col++;
            continue;
        }
        if (ch == '\n')
        {
            i++;
            line++;
            col = 1;
            continue;
        }
        // 先区分注释和除法。行注释留下换行符，让外层循环统一更新行号。
        if (ch == '/' && src[i + 1] == '/')
        {
            while (src[i] && src[i] != '\n')
            {
                i++;
                col++;
            }
            continue;
        }
        // 块注释可能跨行，扫描时同步更新位置；只有读到结束标记才算闭合。
        if (ch == '/' && src[i + 1] == '*')
        {
            i += 2;
            col += 2;
            int closed = 0;
            while (src[i])
            {
                if (src[i] == '*' && src[i + 1] == '/')
                {
                    i += 2;
                    col += 2;
                    closed = 1;
                    break;
                }
                if (src[i] == '\n')
                {
                    i++;
                    line++;
                    col = 1;
                }
                else
                {
                    i++;
                    col++;
                }
            }
            if (!closed)
                failat(l, c, "unterminated block comment");
            continue;
        }
        Token t;
        memset(&t, 0, sizeof t);
        t.line = l;
        t.col = c;
        // 先取完整标识符，再按整个名字匹配关键字，避免把 intValue 拆成 int 和 Value。
        if (isid0(ch))
        {
            int b = i;
            while (isid(src[i]))
            {
                i++;
                col++;
            }
            int n = i - b;
            // 长度达到数组容量时已没有空间存放结尾的空字符。
            if (n >= MAXNAME)
                failat(l, c, "identifier too long");
            memcpy(t.s, src + b, n);
            t.s[n] = 0;
            t.k = T_ID;
#define KW(word, kind)      \
    if (!strcmp(t.s, word)) \
    t.k = kind
            KW("int", T_INT);
            else KW("float", T_FLOAT_KW);
            else KW("char", T_CHAR_KW);
            else KW("main", T_MAIN);
            else KW("if", T_IF);
            else KW("else", T_ELSE);
            else KW("while", T_WHILE);
            else KW("for", T_FOR);
            else KW("return", T_RETURN);
            else KW("printf", T_PRINT);
            else KW("scanf", T_SCAN);
#undef KW
        }
        // 数字开头：先扫描整数部分，若紧跟小数点且小数点后有数字则为实型常量。
        // 负号是独立的 T_MINUS，由解析器判断是一元取负还是减法。
        else if (isdigit((unsigned char)ch))
        {
            int b = i;
            while (isdigit((unsigned char)src[i]))
            {
                i++;
                col++;
            }
            int isfloat = src[i] == '.' && isdigit((unsigned char)src[i + 1]);
            if (isfloat)
            {
                i++;
                col++;
                while (isdigit((unsigned char)src[i]))
                {
                    i++;
                    col++;
                }
            }
            int n = i - b;
            // 位数限制和数值范围分别检查：前导零也计入 30 位的文本长度上限。
            if (n > 30)
                failat(l, c, "numeric literal too long");
            memcpy(t.s, src + b, n);
            t.s[n] = 0;
            if (isfloat)
            {
                errno = 0;
                char *end = NULL;
                double d = strtod(t.s, &end);
                if (errno == ERANGE || !end || *end || !(d >= 0) || d > 1.7976931348623157e308)
                    failat(l, c, "floating literal is outside double range");
                t.k = T_FLOAT;
                t.fv = d;
                t.v = 0;
            }
            else
            {
                t.k = T_NUM;
                // 清除旧错误后再转换。即使 long 能装下该值，也要拒绝大于目标 int 上限的字面量。
                errno = 0;
                char *end = NULL;
                long value = strtol(t.s, &end, 10);
                if (errno == ERANGE || !end || *end || value > INT_MAX)
                    failat(l, c, "integer literal is outside signed 32-bit range");
                t.v = value;
            }
        }
        // 字符常量：'a'，支持 \n \t \r \\ \' \0 转义；只允许单个 ASCII 字符。
        else if (ch == '\'')
        {
            i++;
            col++;
            int cv;
            if (src[i] == '\\')
            {
                char e = src[i + 1];
                if (e == 'n')
                    cv = '\n';
                else if (e == 't')
                    cv = '\t';
                else if (e == 'r')
                    cv = '\r';
                else if (e == '\\')
                    cv = '\\';
                else if (e == '\'')
                    cv = '\'';
                else if (e == '0')
                    cv = 0;
                else
                {
                    failat(l, c, "unknown escape sequence '\\%c'", e);
                    return;
                }
                i += 2;
                col += 2;
            }
            else if (src[i] == 0 || src[i] == '\n')
            {
                failat(l, c, "unterminated character constant");
                return;
            }
            else if (src[i] == '\'')
            {
                failat(l, c, "empty character constant");
                return;
            }
            else
            {
                cv = (unsigned char)src[i];
                i++;
                col++;
                if (cv >= 128)
                    failat(l, c, "character constant must be ASCII");
            }
            if (src[i] != '\'')
            {
                failat(l, c, "unterminated character constant (expected closing quote)");
                return;
            }
            i++;
            col++;
            t.k = T_CHAR;
            t.v = cv;
            // 同一常量保留两种表示：语义和 IR 使用解码后的数值 cv，
            // Token 面板使用源码切片（包括引号与反斜杠），否则换行转义会拆散输出行。
            size_t len = (size_t)(col - c);
            memcpy(t.s, src + i - len, len);
            t.s[len] = 0;
        }
        else
        {
            i++;
            col++;
            t.s[0] = ch;
            t.s[1] = 0;
            // 首字符已经消耗，src[i] 是向前查看的下一字符。只有双字符运算符匹配时才继续前进。
            switch (ch)
            {
            case '(':
                t.k = T_LP;
                break;
            case ')':
                t.k = T_RP;
                break;
            case '{':
                t.k = T_LB;
                break;
            case '}':
                t.k = T_RB;
                break;
            case ';':
                t.k = T_SEMI;
                break;
            case ',':
                t.k = T_COMMA;
                break;
            case '+':
                t.k = T_PLUS;
                break;
            case '-':
                t.k = T_MINUS;
                break;
            case '*':
                t.k = T_MUL;
                break;
            case '/':
                t.k = T_DIV;
                break;
            // 单个 & 用于 scanf 取地址，两个 & 才是逻辑与；本语言不支持单个竖线。
            case '&':
                if (src[i] == '&')
                {
                    i++;
                    col++;
                    t.k = T_AND;
                    strcpy(t.s, "&&");
                }
                else
                    t.k = T_AMP;
                break;
            case '|':
                if (src[i] == '|')
                {
                    i++;
                    col++;
                    t.k = T_OR;
                    strcpy(t.s, "||");
                }
                else
                    failat(l, c, "unexpected '|', expected '||'");
                break;
            case '!':
                if (src[i] == '=')
                {
                    i++;
                    col++;
                    t.k = T_NE;
                    strcpy(t.s, "!=");
                }
                else
                    t.k = T_NOT;
                break;
            case '=':
                if (src[i] == '=')
                {
                    i++;
                    col++;
                    t.k = T_EQ;
                    strcpy(t.s, "==");
                }
                else
                    t.k = T_ASSIGN;
                break;
            case '<':
                if (src[i] == '=')
                {
                    i++;
                    col++;
                    t.k = T_LE;
                    strcpy(t.s, "<=");
                }
                else
                    t.k = T_LT;
                break;
            case '>':
                if (src[i] == '=')
                {
                    i++;
                    col++;
                    t.k = T_GE;
                    strcpy(t.s, ">=");
                }
                else
                    t.k = T_GT;
                break;
            default:
                failat(l, c, "illegal character '%c'", ch);
            }
        }
        // 最后一个位置留给 T_EOF，即使源码为空，解析器也有明确的结束标记。
        if (nt >= MAXTOK - 1)
            failat(l, c, "too many tokens");
        // 若 nt 原来是 3，这句把整个 Token t 复制到 ts[3]，然后 nt 变为 4。
        // 因此下次循环可以复用局部变量 t，不会覆盖刚存好的那个单词。
        ts[nt++] = t;
    }
    ts[nt++] = (Token){.k = T_EOF, .line = line, .col = col};
}
// cur 只查看；accept 匹配才移动 pos，所以可用来探测可选部分而不丢失下一个单词。
Token *cur(void) { return &ts[pos]; }
int accept(TK k)
{
    if (cur()->k == k)
    {
        pos++;
        return 1;
    }
    return 0;
}
// 必需的符号不能跳过。匹配失败时 pos 未变，可直接用当前 Token 报告实际读到的内容。
void expect(TK k, const char *what)
{
    if (!accept(k))
        failat(cur()->line, cur()->col, "expected %s, got '%s'", what, cur()->s[0] ? cur()->s : "end of file");
}
