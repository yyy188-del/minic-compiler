#include "compiler.h"
#include <errno.h>
#include <limits.h>
static int isid0(int c) { return isalpha((unsigned char)c) || c == '_'; }
static int isid(int c) { return isalnum((unsigned char)c) || c == '_'; }
void lex(void)
{
    int i = 0;
    while (src[i])
    {
        int l = line, c = col;
        char ch = src[i];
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
        if (ch == '/' && src[i + 1] == '/')
        {
            while (src[i] && src[i] != '\n')
            {
                i++;
                col++;
            }
            continue;
        }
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
        if (isid0(ch))
        {
            int b = i;
            while (isid(src[i]))
            {
                i++;
                col++;
            }
            int n = i - b;
            if (n >= MAXNAME)
                failat(l, c, "identifier too long");
            memcpy(t.s, src + b, n);
            t.s[n] = 0;
            t.k = T_ID;
#define KW(word, kind)      \
    if (!strcmp(t.s, word)) \
    t.k = kind
            KW("int", T_INT);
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
        else if (isdigit((unsigned char)ch))
        {
            int b = i;
            while (isdigit((unsigned char)src[i]))
            {
                i++;
                col++;
            }
            int n = i - b;
            if (n > 30)
                failat(l, c, "integer literal too long");
            memcpy(t.s, src + b, n);
            t.s[n] = 0;
            t.k = T_NUM;
            errno = 0;
            char *end = NULL;
            long value = strtol(t.s, &end, 10);
            if (errno == ERANGE || !end || *end || value > INT_MAX)
                failat(l, c, "integer literal is outside signed 32-bit range");
            t.v = value;
        }
        else
        {
            i++;
            col++;
            t.s[0] = ch;
            t.s[1] = 0;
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
        if (nt >= MAXTOK - 1)
            failat(l, c, "too many tokens");
        ts[nt++] = t;
    }
    ts[nt++] = (Token){.k = T_EOF, .line = line, .col = col};
}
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
void expect(TK k, const char *what)
{
    if (!accept(k))
        failat(cur()->line, cur()->col, "expected %s, got '%s'", what, cur()->s[0] ? cur()->s : "end of file");
}
