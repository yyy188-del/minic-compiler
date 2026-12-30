# MiniC 语言规范与算法流程

## 1. 语言范围

MiniC 是一个教学用的受限 C 风格语言。程序入口固定为 `int main() { ... }`。整数运算使用 32 位有符号整数；十进制字面量本身只接受 0 到 2147483647，负数由一元负号构成。局部变量必须先声明再使用，不检查未初始化读取。声明可作为语句块中的语句，但不能直接作为 `if`、`else`、`while` 或 `for` 的单独控制体，需用块包裹。块内允许内层遮蔽，不允许同一块重复声明。

`float` 使用双精度；`char` 使用四字节槽，参与算术时提升为整数，混合实数算术提升到双精度。赋值要求类型相同。字符输出数值编码，字符输入读取十进制整数；入口自然结束返回 0。

每个声明项的初值均可省略。`int a = 1, b = a + 1;` 按从左到右的顺序处理；解析器将每个带初值的声明展开为声明节点和紧随其后的赋值节点，复用赋值的同型检查。此扩展不包括 `for (int i = 0; ...)`，也不允许 `if (1) int x = 1;`。

支持赋值、整数及浮点算术、比较、逻辑短路、`if/else`、`while`、`for`、`return`、`printf(expr)`、`scanf(&id)`。不支持字符串字面量、数组、指针、函数参数、自增自减和一般函数调用。词法标识符由 ASCII 字母或下划线开头，后接 ASCII 字母、数字或下划线。整数词法为十进制非负字面量，值最大为 2147483647；负数由一元负号构成。

## 2. 词法规则

| 类别 | 规则/符号 |
|---|---|
| 标识符 | `[A-Za-z_][A-Za-z0-9_]*` |
| 整数 | `[0-9]+`，数值不超过 2147483647 |
| 实数 | `[0-9]+\.[0-9]+`，不接受指数记法 |
| 字符 | 单引号包围的单个 ASCII 字符或合法转义（换行、制表、回车、反斜杠、单引号、NUL） |
| 关键字 | `int float char main if else while for return printf scanf` |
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
declaration::= ("int" | "float" | "char") declarator ("," declarator)* ";"
declarator ::= identifier ("=" expr)?
assignment ::= identifier "=" expr
expr       ::= logical_or
logical_or ::= logical_and ("||" logical_and)*
logical_and::= equality ("&&" equality)*
equality   ::= relation (("==" | "!=") relation)*
relation   ::= additive (("<" | "<=" | ">" | ">=") additive)*
additive   ::= multiply (("+" | "-") multiply)*
multiply   ::= unary (("*" | "/") unary)*
unary      ::= ("+" | "-" | "!") unary | primary
primary    ::= integer | real | character | identifier | "(" expr ")"
```

优先级从高到低：一元、乘除、加减、关系、相等、逻辑与、逻辑或。各二元层从左向右结合。赋值不是表达式，不能嵌套。

## 4. 编译总流程

```mermaid
flowchart LR
  A[MiniC 源文件] --> B[词法扫描 Token]
  B --> C[递归下降分析 AST]
  C --> D[语义检查与符号绑定]
  D --> E[四元式生成]
  E --> F[块内 DAG 与 CFG 死定义删除]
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
  H -->|是| I[扫描整数或实数并检查字面量] --> K
  H -->|否| P{单引号?}
  P -->|是| Q[读取字符或转义并检查闭合] --> K
  P -->|否| J[最长匹配运算符/分隔符或报错] --> K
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

### 5.4 块内优化与跨块死定义删除

```mermaid
flowchart TD
  A[按标签和终结指令切块] --> B[块内传播与整数化简]
  B --> C[连续赋值与计算建立值 DAG 并重建指令]
  C --> D[连接跳转和顺序后继]
  D --> E[合并后继入口需求并逆序扫描块]
  E --> F{所有块入口需求稳定?}
  F -->|否| E
  F -->|是| G[再扫描一次标记死定义并压缩 IR]
```

`rebuild_region` 按操作码、关系、类型及有序子值共享运算节点，按原写入顺序重建绑定；不越过 I/O 重排计算。`optimize` 为每个基本块记录指令范围和后继：`Q_JNZ` 接目标及顺序后继，`Q_JMP` 只接目标，`Q_RET` 无后继，普通块顺序落入下一块。

`transfer` 从后继入口需求的并集出发，逆序处理每条指令。若纯计算的结果不再需要，则其操作数也不因该指令而变为活跃；对保留的定义先移除目标旧值，再加入实际读取的操作数。`scanf` 写入但不读取目标旧值，`printf`、条件和返回读取各自操作数。保留有副作用的 I/O 和可能异常的整数除法。位集合从空集迭代至稳定，因此循环回边和短路汇合处的使用都会影响前驱；求解期间不删除指令，最后统一标记并压缩。该分析不等同于全局常量传播、不可达块删除或寄存器分配。

### 5.5 短路条件翻译

对 `A && B`，先将 A 的假分支连到整体假出口，真分支连到 B；对 `A || B`，A 的真分支连到整体真出口，假分支连到 B；对 `!A` 交换真假出口。因此右操作数只在必要时执行。

## 6. 四元式与目标代码

四元式使用 `(op, arg1, arg2, result)` 形式；立即数写为 `#n`，变量栈槽写为 `@n`，临时量写为 `tn`，标签写为 `Ln`。算术和比较结果进入临时量，控制流由标签、无条件跳转和条件跳转表示。

目标代码是 GNU Intel 语法 Windows x86-64 汇编。局部变量和临时量映射到 `rbp` 栈帧，按字节偏移寻址；整数用 32 位指令，浮点用 SSE2 双精度指令，混合算术在 IR 中显式转换；调用 printf/scanf 时按 Windows x64 参数寄存器及 32 字节 shadow space 约定准备参数。GCC 负责汇编和链接。

算法验证：可用 `repeated_runtime` 观察计算共享，用 `dag_redefined_rep` 检查名字重新绑定，用 `dead_div_input` 检查整数除法保留，用 `logical_return` 观察短路值汇合。完整清单见[示例索引：输入、预期结果与验证目的](examples.md)。
