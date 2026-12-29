# MiniC 语言规范与算法流程

## 1. 语言范围

MiniC 是一个教学用的受限 C 风格语言。程序入口固定为 `int main() { ... }`。目标运算使用 32 位有符号整数；十进制字面量本身只接受 0 到 2147483647，负数由一元负号构成。局部变量必须先声明再使用，不检查未初始化读取。声明可作为语句块中的语句，但不能直接作为 `if`、`else`、`while` 或 `for` 的单独控制体，需用块包裹。块内允许内层遮蔽，不允许同一块重复声明。

支持赋值、整数算术、比较、逻辑短路、`if/else`、`while`、`for`、`return`、`printf(expr)`、`scanf(&id)`。不支持字符串字面量、数组、指针、函数参数、声明初始化、自增自减和一般函数调用。词法标识符由 ASCII 字母或下划线开头，后接 ASCII 字母、数字或下划线。整数词法为十进制非负字面量，值最大为 2147483647；负数由一元负号构成。

## 2. 词法规则

| 类别 | 规则/符号 |
|---|---|
| 标识符 | `[A-Za-z_][A-Za-z0-9_]*` |
| 整数 | `[0-9]+`，数值不超过 2147483647 |
| 关键字 | `int main if else while for return printf scanf` |
| 算术运算符 | `+ - * /` |
| 关系运算符 | `< <= > >=` |
| 相等运算符 | `== !=` |
| 逻辑运算符 | `&& || !` |
| 赋值/取地址 | `= &`（`&` 只用于 scanf 目标） |
| 分隔符 | `( ) { } ; ,` |
| 空白与注释 | 空格、制表、回车、换行、`//...`、`/*...*/` |

最长匹配用于双字符运算符。注释不产生 Token。词法错误报告源文件、行和列；当前编译器在首错后退出。

## 3. 文法与优先级

下列 EBNF 与递归下降实现一致；`ε` 表示空，重复项按左结合构造。语句中的 `if` 采用最近未匹配的 `if` 绑定 `else`。

```text
program    ::= "int" "main" "(" ")" block
block      ::= "{" statement* "}"
statement  ::= block | declaration | assignment ";"
             | "if" "(" expr ")" controlled_statement ("else" controlled_statement)?
             | "while" "(" expr ")" controlled_statement
             | "for" "(" assignment? ";" expr? ";" assignment? ")" controlled_statement
             | "return" expr? ";" | "printf" "(" expr ")" ";"
             | "scanf" "(" "&" identifier ")" ";"
controlled_statement ::= block | assignment ";"
                       | "if" "(" expr ")" controlled_statement ("else" controlled_statement)?
                       | "while" "(" expr ")" controlled_statement
                       | "for" "(" assignment? ";" expr? ";" assignment? ")" controlled_statement
                       | "return" expr? ";" | "printf" "(" expr ")" ";"
                       | "scanf" "(" "&" identifier ")" ";"
declaration::= "int" identifier ("," identifier)* ";"
assignment ::= identifier "=" expr
expr       ::= logical_or
logical_or ::= logical_and ("||" logical_and)*
logical_and::= equality ("&&" equality)*
equality   ::= relation (("==" | "!=") relation)*
relation   ::= additive (("<" | "<=" | ">" | ">=") additive)*
additive   ::= multiply (("+" | "-") multiply)*
multiply   ::= unary (("*" | "/") unary)*
unary      ::= ("+" | "-" | "!") unary | primary
primary    ::= integer | identifier | "(" expr ")"
```

优先级从高到低：一元、乘除、加减、关系、相等、逻辑与、逻辑或。各二元层从左向右结合。赋值不是表达式，不能嵌套。

## 4. 编译总流程

```mermaid
flowchart LR
  A[MiniC 源文件] --> B[词法扫描 Token]
  B --> C[递归下降分析 AST]
  C --> D[语义检查与符号绑定]
  D --> E[四元式生成]
  E --> F[基本块局部优化]
  F --> G[Windows x86-64 汇编]
  G --> H[MinGW GCC 汇编与链接]
  H --> I[可执行程序]
  B -.词法错误.-> X[诊断并停止]
  C -.语法错误.-> X
  D -.语义错误.-> X
```

## 5. 关键算法图

### 5.1 词法扫描

```mermaid
flowchart TD
  A[读取当前位置] --> B{空白?}
  B -->|是| C[更新行列并前进] --> A
  B -->|否| D{注释起始符?}
  D -->|是| E[跳过注释并更新行列] --> A
  D -->|否| F{字母或下划线?}
  F -->|是| G[扫描标识符并查关键字] --> K[发出 Token]
  F -->|否| H{数字?}
  H -->|是| I[扫描十进制并检查范围] --> K
  H -->|否| J[最长匹配运算符/分隔符或报错] --> K
  K --> L{文件结束?}
  L -->|否| A
  L -->|是| M[追加 EOF]
```

### 5.2 递归下降表达式分析

```mermaid
flowchart LR
  O[expr] --> OR[logical_or]
  OR --> AND[logical_and]
  AND --> EQ[equality]
  EQ --> REL[relation]
  REL --> ADD[additive]
  ADD --> MUL[multiply]
  MUL --> UN[unary]
  UN --> PRI[primary]
```

每层先调用更高优先级子程序，再循环读取本层运算符并构造左结合 AST 节点；括号递归调用完整表达式分析。

### 5.3 符号作用域和绑定

```mermaid
flowchart TD
  A[进入 block] --> B[depth 增加]
  B --> C[按源码顺序遍历语句]
  C --> D{声明?}
  D -->|是| E{当前深度同名?}
  E -->|是| X[重复声明诊断]
  E -->|否| F[加入符号表并分配栈槽]
  D -->|否| G{变量引用/写入?}
  G -->|是| H[从符号表末尾查找有效项并绑定下标]
  G -->|否| I[遍历子表达式或子语句]
  F --> J{尚有语句?}
  H --> J
  I --> J
  J -->|是| C
  J -->|否| K[失效当前深度符号]
  K --> L[depth 减少并退出]
```

### 5.4 基本块局部优化

```mermaid
flowchart TD
  A[原始四元式] --> B[按标签和跳转切分基本块]
  B --> C[初始化块内常量/复制和值编号表]
  C --> D[顺序扫描四元式]
  D --> E{可传播或常量折叠?}
  E -->|是| F[替换操作数或折叠常量]
  E -->|否| G{纯表达式已有等价值?}
  G -->|是| H[复用已有结果]
  G -->|否| I[记录新表达式值编号]
  F --> J[失效被覆盖变量相关事实]
  H --> J
  I --> J
  J --> K{块结束?}
  K -->|否| D
  K -->|是| L[删除块内死定义和未使用临时量]
  L --> M{还有基本块?}
  M -->|是| C
  M -->|否| N[输出优化 IR]
```

优化仅在基本块内执行，不跨控制流边传播事实。在基本块内，输入、输出和控制指令保持原位。`rebuild_region` 对相邻的赋值与计算先建立显式值 DAG：叶子表示初值或立即数，运算节点按操作码、比较关系、类型标记和有序子节点共享。随后按原写入顺序重建四元式：若仍有名字保存该值则生成复制，否则从子节点的当前持有者生成运算。变量重赋值会更新绑定；不会跨输入输出重新安排运算。最后清理死定义。不导出图文件。

### 5.5 短路条件翻译

对 `A && B`，先将 A 的假分支连到整体假出口，真分支连到 B；对 `A || B`，A 的真分支连到整体真出口，假分支连到 B；对 `!A` 交换真假出口。因此右操作数只在必要时执行。

## 6. 四元式与目标代码

四元式使用 `(op, arg1, arg2, result)` 形式；立即数写为 `#n`，变量栈槽写为 `@n`，临时量写为 `tn`，标签写为 `Ln`。算术和比较结果进入临时量，控制流由标签、无条件跳转和条件跳转表示。

目标代码是 GNU Intel 语法 Windows x86-64 汇编。局部变量和临时量映射到 `rbp` 栈帧，使用 32 位整数运算；调用 printf/scanf 时按 Windows x64 参数寄存器及 32 字节 shadow space 约定准备参数。GCC 负责汇编和链接。
