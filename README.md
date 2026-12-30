# MiniC 教学编译器

当前版本支持 `int`、`float` 和 `char` 局部变量。实数写成 `0.5`（小数点两侧都要有数字），内部按 64 位双精度计算；字符常量使用单引号，限单个 ASCII 字符或受支持的转义。字符参与算术时提升为整数；整数和实数混算时提升为双精度。赋值要求两侧类型一致。`printf` 对字符输出数值编码，`scanf` 对字符槽读取十进制整数而不是单字符。`int main()` 执行到末尾返回 0。示例见 `examples/typed_values.mc`。

这是一个使用 C11 实现的受限 C 风格语言教学编译器。编译流程包括词法分析、递归下降语法分析与 AST 构建、作用域语义检查、四元式中间代码生成、块内优化与跨块死定义删除，以及 GNU Intel 语法的 Windows x86-64 汇编生成。项目按编译阶段拆分为多个 C 文件，并在 `compiler.h` 中共享声明：

- `core.c`：共享状态、错误诊断和源文件读取
- `lexer.c`：词法扫描和 Token 游标
- `parser.c`：递归下降语法分析和 AST 构建
- `semantic.c`：符号查找、作用域检查和 AST 绑定
- `ir.c`：四元式生成和 IR 输出
- `optimizer.c`：块内优化与 CFG 活跃性分析
- `backend.c`：x86-64 汇编生成
- `main.c`：命令行驱动程序

## 目标平台与构建

目标平台为 Windows x86-64，使用 MinGW-w64 GCC。GCC 用于构建编译器，以及汇编、链接编译器生成的 `.s` 文件；它**不会直接编译 MiniC 源文件**。

```sh
gcc -std=c11 -Wall -Wextra -Werror -O2 core.c lexer.c parser.c semantic.c ir.c optimizer.c backend.c main.c -o minic.exe
python tests/run_tests.py
```

在安装了 GNU Make 的系统上，也可以使用 `Makefile` 提供的 `make test`。如果 Windows 系统没有 GNU Make，可直接运行上面的命令。测试脚本要求 GCC 和 Python 已加入 `PATH`。

## 支持的语言功能

- 单一入口函数 `int main()` 和 `int`、`float`、`char` 局部变量
- 逗号分隔的变量声明、赋值、嵌套块和词法作用域变量遮蔽
- 整数与双精度浮点算术、比较，以及一元运算符 `+`、`-`、`!`
- `if/else`、`while` 和 `for`；`for` 的初始化、条件和迭代赋值均可省略
- `&&` 和 `||`，采用基于分支的短路求值
- `return`、`printf(expression)` 和 `scanf(&variable)`
- `//` 和 `/* ... */` 注释

整数槽和整数算术采用 32 位。十进制整数字面量必须为非负数，最大值为 2147483647；负数通过一元负号构成。变量必须先声明后使用；编译器不诊断未初始化变量读取。块中可以声明变量，但不能将声明直接用作 `if`、`else`、`while` 或 `for` 的控制体，需要用块包裹。内层块可以遮蔽外层变量；同一块中重复声明会报错。

目前不支持数组、指针、字符串、函数参数、声明初始化、自增自减、一般函数调用，以及除 `main` 以外的函数。本项目实现的是有意限制的语言，并非完整 C。语法和详细规则见[语言规范](docs/language-and-algorithms.md)。

## 命令行选项

```sh
minic.exe examples/basic.mc --tokens
minic.exe examples/basic.mc --ir                 # 优化后的四元式
minic.exe examples/basic.mc --ir-raw             # 优化前的四元式
minic.exe examples/basic.mc --asm out.s           # 优化后的汇编
minic.exe examples/basic.mc --asm-raw out-raw.s   # 未优化的汇编
gcc out.s -o program.exe
program.exe
```

必须指定一种输出模式。汇编模式必须且只能提供一个输出路径。未知选项、缺少路径或多余参数会输出用法诊断，并以状态码 2 退出。

## 优化

块内执行常量/复制传播、受限整数折叠与显式 DAG 重建；跨块只传播活跃需求，用于删除无用定义，不做跨块常量传播。整数除法可能触发异常，即使商无人读取也保留。对 `repeated_runtime.mc`，输入 3 和 5 时两种模式均输出 30：DAG 将两次乘法合一，CFG 分析删除无人再读的 `@12` 写入。见[算法与流程图](docs/language-and-algorithms.md#54-块内优化与跨块死定义删除)。

## 交互式可视化工具

可视化工具是独立的本地 Web 工具，无需修改编译器 C 源码。请先构建编译器，再运行：

```sh
python visualizer.py
```

然后打开 http://127.0.0.1:8765。工具使用 Python 标准库提供本地服务；汇编、链接和运行生成的代码需要 MinGW-w64 GCC 已加入 `PATH`。按 Ctrl+C 可停止服务。

页面展示编译器输出的 Token、原始和优化后的四元式 IR、AST 展示树、基本块视图、生成的汇编、诊断信息和程序输出。AST 展示树由浏览器中的 JavaScript 根据 Token 流重建，并非编译器导出的内部 AST；基本块视图根据打印出的 IR 标签和跳转指令推断。页面支持选择或编辑源码示例、提供可选标准输入，并选择执行优化版或原始版程序。如果汇编生成成功但 GCC 不可用于链接，编译器各阶段面板仍会显示，运行状态则会提示不可用。

面板说明和故障排查方法见[可视化工具指南](docs/visualizer-guide.md)。

## 测试与示例

运行 `python tests/run_tests.py` 后，脚本会构建、链接并运行每个正向用例的优化版和原始版，再将两者输出与预期结果比较。脚本也会检查部分 IR 指令数量，并验证格式错误程序和无效 CLI 参数会产生诊断。正向用例覆盖算术、控制流、嵌套作用域、输入输出、短路求值、运算符优先级、负数比较和空条件 `for` 循环。拒绝用例覆盖词法和语法错误、未声明及重复声明变量、整数字面量溢出、控制体中直接出现声明，以及 CLI 参数校验。

`tests/run_tests.py` 还验证实数/字符、逻辑值返回码、错误位置、无用栈写入消除和整数除法保留。可另运行 `python tests/browser_smoke.py` 验证 Edge 无头浏览器端到端链路。

## 已知限制

编译器报告遇到的第一个错误，不会恢复解析并继续报告后续错误。运行时除零不会在编译期静态诊断。生成的汇编及调用约定假设面向指定的 MinGW-w64 Windows x86-64 环境；后端不是可移植的原生代码生成器。

## 项目文档

- [语言规范与算法图](docs/language-and-algorithms.md)：支持的语法、运算符优先级、IR 约定和 Mermaid 流程图。
- [任务要求对照表](docs/requirements-crosswalk.md)：任务书要求映射、实现依据和实现边界。
- [可视化工具指南](docs/visualizer-guide.md)：启动方式、面板说明，以及展示的 AST/CFG 与编译器输出之间的关系。
