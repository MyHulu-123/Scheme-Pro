# Scheme Pro：实现一个 Scheme 解释器

> SJTU CS1965-01 2026Fall 第四次大作业
> 
> 本次大作业受启发于CS61A，预计验收时间12月25日，
>
> 本作业实现 [OurScheme.md](OurScheme.md) 定义的 Scheme 子集。

> 助教已实现过所有程序，但是该项目还是不算完善（比如测试覆盖深度、OurScheme.md文档的完整性验证，因为是从无到有先实现然后写的readme等内容）

建议先阅读 [Preview.md](Preview.md)，了解 S-expression、Pair、AST 和解释器。然后概览整个README，理解各阶段的目标和要求。
**尤其是bonus，希望大家多多支持**

仓库在 [`test/`](test/README.md) 目录下提供了分阶段的 Python 自动化黑盒测试，用于开发过程中快速验证与调试（OJ 测评还会包含更完整的隐藏测试数据）。

在开始代码前，请确保自己已先完成 **Subtask 0：CMake 构建**

各阶段的详细语义、支持范围和错误边界以 [OurScheme.md](OurScheme.md) 为最终解释；非法输入及无法执行的操作应报错，虽然我们给出exception，但**不要求错误分类、特定异常子类或消息**。良好的错误报告可以增加诊断信息帮助调试，在CR时我会检查。

代码实现共 80 分：Reader 20、Analyzer 20、Evaluation 20、交互循环 5、Expander 15；Subtask 0 是后续任务的构建前提，不单独计分。CodeReview 部分 25 分。Bonus 四选一，额外 5 分每个，封顶10分，可计入CodeReview部分，总分最高 **100** 不溢出。

## 构建和起始代码

需要支持 C++23 的编译器和 CMake 4.1.2 或更新版本。起始 `CMakeLists.txt` 只是占位文件，无配置； 


## Subtask 0 — 编写 CMake 构建配置

在仓库根目录的 `CMakeLists.txt` 中完成构建配置，使项目能从源代码编译出解释器。你不需要预先学过 CMake：下面先介绍所需语法，再列出本项目需要连接的文件。

### CMake 是什么

CMake 的核心文件是 `CMakeLists.txt` ，其中包含对项目和**构建目标**(target)的描述。
调用时，其首先生成构建工具所需的文件，之后再调用编译器编译、链接。
一个目标可以是库(library)，也可以是可执行程序(executable)。
库把实现组织在一起；链接库的目标可以使用库中定义的函数和类。

> 库文件分为动态库、静态库和接口库，动态库会根据程序需要资源动态加载所需数据（windows下为 `.dll`，Linux 下为 `.so`），静态库在编译时就被链接进程序（windows 下为 `.lib`，Linux 下为 `.a`）。接口库不包含实现，只提供头文件和编译选项。

> 库文件并不等同于头文件，头文件只是声明了函数、类和变量的接口，编译器在编译时需要知道这些接口，但不包含实现。库文件则包含了函数和类的实现，链接器在链接时需要找到这些实现，其中比较特殊的接口库只提供头文件和编译选项，不包含实现。

构建时，通常分两步执行：

```sh
cmake -S . -B build
cmake --build build
```

第一条是**配置**：`-S .` 指定当前目录为源码目录，`-B build` 将生成文件放进 `build`。第二条是**构建**：使用该目录中的配置编译和链接。两条命令都从仓库根目录执行；改了 `CMakeLists.txt` 后可重新执行配置。`build` 是生成目录，不要把自己的源码放进去。

> CMakeList文件在构建时有几个比较重要的变量：`CMAKE_SOURCE_DIR` 是源码根目录，`CMAKE_BINARY_DIR` 是生成目录，`CMAKE_CURRENT_SOURCE_DIR` 和 `CMAKE_CURRENT_BINARY_DIR` 分别是当前处理的 CMakeLists.txt 所在的源码和生成目录。可以用 `message(STATUS "text")` 输出调试信息。
### 需要认识的语法
CMake 是全字符串编程，所有的命令对大小写不敏感，

CMake 命令写成 `命令名(参数...)`；参数之间用空格或换行分隔，`#` 开始是行注释。下面是独立的示例，文件名只是示意，不属于本项目：

```cmake
cmake_minimum_required(VERSION 4.1.2)
project(Example LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 98)

add_library(example_lib example/helper.cpp)
target_include_directories(example_lib PUBLIC example/include)

add_executable(example_app example/main.cpp)
target_link_libraries(example_app PRIVATE example_lib)
```
命令解析：
- `cmake_minimum_required` 声明需要的最低 CMake 版本，建议作为固有命令第一条写；
- `project` 声明项目名及使用 C++(所有的C++在CMake里都应写为CXX)，建议作为固有命令第二条写。
- `set` 设置环境变量，如果没有则会创建。。
- `add_library(目标名 源文件...)` 创建库，`add_executable(目标名 源文件...)` 创建程序。源文件路径相对于当前 `CMakeLists.txt`；头文件通常通过 `#include` 使用，不必作为编译单元逐个列出。
- `target_include_directories(目标名 PUBLIC 路径...)` 指定查找头文件的目录。`PUBLIC` 表示该目标及使用它的目标都继承此目录；`PRIVATE` 只供该目标自身使用。它不会自动把 `.cpp` 加入构建；而`INTERFACE` 只供使用它的目标使用，自己不使用。`target_include_directories` 只影响编译器查找头文件的路径，不会影响链接器查找库文件的路径。
- `target_link_libraries(使用者 PRIVATE 库)` 将库链接(link)到使用者；如果一个库的公开接口也依赖另一库，可以用 `PUBLIC` 将依赖传递给使用者。链接关系不能代替列出各目标自身的源文件。

示例中 `example_app` 链接 `example_lib`，因此既能使用库的实现，也能继承库公开的头文件目录。`PRIVATE` / `PUBLIC` 描述的是目标的使用范围，与C++类成员的访问权限。更多语法可查 [CMake 官方教程](https://cmake.org/cmake/help/latest/guide/tutorial/index.html)。

### 本项目的目标与依赖

删除占位的 `message(FATAL_ERROR ...)`，保留或重写文件开头，然后定义以下目标：

| 目标 | 类型 | 源文件 | 依赖 |
|---|---|---|---|
| `UTILITY` | 库 | `src/Exception.cpp`、`src/Frame.cpp`、`src/Datum.cpp` | 无其他项目库 |
| `SCHEME_LIB` | 库 | `src/Reader.cpp`、`src/Analyzer.cpp`、`src/Evaluator.cpp`、`src/Expander.cpp` | `UTILITY` |
| `SCHEME_INT` | 可执行程序 | `src/main.cpp` | `SCHEME_LIB` |
| `code` | 可执行程序 | `src/oj_main.cpp` | `SCHEME_LIB` |

`code`（`src/oj_main.cpp`）是项目用于 OJ 评测和分阶段验证的驱动入口（详见 [OurScheme：OJ 驱动](OurScheme.md#38-oj-驱动)），需通过以下属性配置使其输出到仓库根目录（`${CMAKE_SOURCE_DIR}`）：

```cmake
set_target_properties(code PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR})
```

> 注意：`src/oj_main.cpp` 会链接全部四个阶段的公开接口，因此在完成后续 Subtask 之前，请保留 `SCHEME_LIB` 中的起始占位源文件（`src/Reader.cpp`、`src/Analyzer.cpp`、`src/Evaluator.cpp`、`src/Expander.cpp`）及头文件中的公开函数签名，不要删改或移除，否则 `code` 将无法通过编译链接。

配置库和程序能找到 `include` 下的头文件，并让使用 `SCHEME_LIB` 的其他目标也能包含项目头文件、链接所需实现。保持这些目标名称，便于后续编写自己的驱动；如果需要添加`.cpp` 时，也要把它加入对应目标

### 验收

从一个尚未使用的构建目录配置并构建：

```sh
cmake -S . -B build
cmake --build build
```
> -S 指定源码目录，-B 指定生成目录（没有会创建）。两条命令都从仓库根目录执行；改了 `CMakeLists.txt` 后可重新执行配置。
> `build` 是生成目录，不要把自己的源码放进去。Cmake存在的目的便是把可执行文件和库文件放在源码目录之外，避免污染源码目录（`code` 是为满足 OJ 入口约定而特意输出到 `${CMAKE_SOURCE_DIR}` 的唯一构建产物）。
配置和构建均应成功，生成 `./build/SCHEME_INT` 和根目录下的 `./code`。在 Linux 或其他单配置生成器下运行 `./build/SCHEME_INT`；起始程序输出未实现提示并返回非零值是预期行为，不代表构建失败。运行 `./code` 后输入 `READER`（并紧接一行空或测试输入）应能正常启动并进入相应模式（未实现的阶段会输出 `ERROR`）。

## Subtask 1 — Reader：字符流 → Datum（20 分）

目标：实现 `Reader::read_datum`：每次从 `CharStream` 读取一个 datum，后续输入留给下一次读取。CharStream是对istream的简单封装，里面封装了所有需要的字符流操作

- 正确读取布尔、整数、有理数、字符、字符串和符号；支持项目规定的数字进制。
- 跳过空白和行注释，支持同一流中的多个 datum。
- 读取空表、嵌套表和点对。例如 `(a b)` 是以空表结尾的列表，`(a . b)` 是一个 Pair
- 将 `'x` 读为 `(quote x)`；

具体字符、数字和列表规则见 [OurScheme：Reader](OurScheme.md#subtask-1--reader从字符得到-datum)。自行检查嵌套结构、多 datum 输入以及不完整和非法输入。Datum 的类型和构造函数见 `Datum.h`，可以用 `Datum_Utility` 中的辅助函数wirte创建和检查 Datum。

**C++ implementation hints：**

- CharStream本质流操作`std::istream::peek()` 查看字符，`get()` 消费字符；返回值是 `int`，可先判断 EOF(int 值为-1)。
- (C++17)`std::optional` 和 `std::variant` 可表示数字解析结果；`std::get_if` 可检查当前分支。
- (#include <cctype>)如果使用库函数`std::isdigit` 等字符分类函数使用时应注意 `unsigned char` 和项目的 ASCII 范围，这个问题存在主要是C的历史遗留。
- `std::vector` 可用于暂存列表元素；
- 对于多态指针向子类转换，有两种途径：一种是用`Datum_Type` 和 `std::static_pointer_cast`组合，Tag保证了后者的正确转换；第二者是使用`std::dynamic_pointer_cast`，它会在运行时检查类型是否匹配，如果不匹配返回空指针。二者正常都很安全，后者依赖于RTTI（Run-Time Type Information），如果仅是指针转换会比较慢，但是好写，TradeOff is yours.

## Subtask 2 — Analyzer：Datum → 核心 AST（20 分）

实现 `Analyzer::analyze`，检查并分析程序结构和名称，将 Datum 转换为你设计的 AST；分析时不执行程序。建议参考以下核心语法组织实现AST节点：

| 形式 | 要表达的行为 |
|---|---|
| 字面量和变量 | 表示自身的值，或引用词法环境中的绑定 |
| `(quote datum)` | 将 datum 当作数据 |
| `(if test yes [no])` | 根据test选择一个分支 |
| `(begin e1 e2 ...)` | 按顺序执行表达式 |
| `(define x e)`、`(define (f x) body ...)` | 定义顶层变量或过程 |
| `(set! x e)` | 修改已有绑定 |
| `(lambda formals body ...)` | 建立过程和其词法作用域 |
| `(operator operand ...)` | 调用求值得到的过程 |

例如 `((lambda (x) x) 3)` 中的 `x` 引用参数；嵌套过程可以引用外层绑定，内层同名绑定遮蔽外层。Analyzer 需为递归定义和词法作用域提供正确的名称解析。`and`、`or`、`let`、`letrec` 和 `cond` 由 Expander 处理。允许自行决定 AST 如何表示这些核心形式，不按具体节点类别验收，最后与Evaluator实现组合行为符合预期即可。

语法形状、定义和作用域规则见 [OurScheme：Analyzer](OurScheme.md#subtask-2--analyzer检查表达式并生成-ast)。自行验证每种形式、嵌套作用域和错误输入。

**C++ hints：**

- 虚函数和继承需要通过 `ASTNodeBase` 访问不同的表达式表示。
- 推荐用`std::shared_ptr` 可管理 AST 的共享生命周期。
- `std::unordered_set` 可用于查重。
- Evaluation 尚未完成时，可在自己的驱动中用 `CompileEnv::add` 登记名称，独立检查分析行为。

## Subtask 3 — Evaluation：AST → 值和输出（20 分）

实现 AST 的运行求值行为、过程调用、全局环境和基本过程。`include/Frame.h`、`src/Frame.cpp` 中已提供编译期名称环境 `CompileEnv`；运行时环境 `Frame::Env` 只保留基本接口，存储结构和行为由你实现。编译期名称环境和运行时值环境建议要一致地表示绑定。

- **运行时环境：** 设计当前环境保存绑定以及关联外层环境的方式，完成 `Env` 的构造、`get`、`set` 和 `add`。`CompileEnv::resolve` 给出的词法地址包含环境深度和槽位：深度为 0 表示当前环境，深度为 1 表示外层环境。
- **环境与调用：** 在开始求值时需要创建全局环境并注册原语；每次调用过程时建立参数绑定，过程返回后被闭包捕获的环境仍须可用。全局定义、参数绑定和 `CompileEnv` 分配的槽位应相互对应。

- **控制和变量：** `define` 和 `set!` 更新绑定并返回 Void。
- **闭包和调用：** lambda 创建捕获定义时环境的过程；
- **数值：** 提供 `+ - * / = < > <= >=`，支持整数与精确有理数。
- **列表与谓词：** 提供 `cons car cdr list pair? null? list? not boolean? number? symbol? eq? equal?`。
- **输出：**提供 `write`、`newline`。`write` 输出可读表示，`newline` 输出换行；输出操作返回 Void（`display` 不属于本作业要求）。

过程参数、数字、相等性和其他运行时规则见 [OurScheme：Evaluator](OurScheme.md#subtask-3--evaluator在环境中求值-ast)。自行检查词法遮蔽、递归、闭包、数值运算和过程调用。

### 不实现尾递归优化时如何使用接口

`ASTNodeBase::eval` 的 `tail_position` 参数以及 `EvalResult` 中的 `TailCall` 是为尾递归 bonus 预留的，并非完成基础求值所必需的优化。`tail_position` 表示当前表达式是否位于尾位置；OJ 驱动会向顶层的 `Evaluator::evaluate` 传入 `true`。

如果暂时不做尾递归优化，保留公开接口即可：

- 各 AST 节点的 `eval` 接受 `bool tail_position`，但可以不使用它；正常递归求值子表达式和调用过程，不论该参数为 `true` 还是 `false` 都执行相同的求值逻辑。
- `eval` 和过程的 `apply` 返回 `EvalResult` 时，使用 `EvalResult(Datum)` 保存最终值，不创建 `TailCall`。
- 实现 `Evaluator::evaluate` 时，调用节点的 `eval` 并从其 `result` 取出 `Datum` 返回；`Evaluator::apply` 同样调用过程并取出结果。由于这种实现约定不会产生 `TailCall`，如果实际取到它，应明确报错，不要伪造结果。

例如，已有一个求值结果 `value` 时，可返回 `Evaluator::EvalResult(value)`；检查返回值可使用 `std::get_if<Datum>(&result.result)`。这种方式可以完成基础语义，但 Scheme 递归调用仍会消耗 C++ 调用栈，深递归可能栈溢出；无法完成尾递归 bonus

**C++ hints：**

- `std::shared_ptr` 可表示共享的环境，但注意对象的所有权和生命周期。
- `std::function` 可保存原语函数，它是一个函数对象的包装

## Subtask 4 — main interactive loop：连接解释器（5 分）

在 `src/main.cpp` 中创建编译期环境和全局运行时环境，循环读取、分析、求值并输出结果，直到输入结束。环境应跨输入保留：输入 `(define x 10)` 后，下一条 `(+ x 1)` 得到 `11`。对非 Void 结果调用 Datum 的 `write` 并换行。

本阶段直接将 Reader 结果交给 Analyzer；第 5 阶段再加入长期存在的 Expander。宏定义若不产生表达式，则不分析或打印结果。正常输出应写入 `std::cout`，错误诊断信息写入 `std::cerr`；表达式报错后循环应能继续处理后续输入，并在输入结束（EOF）时返回 `0` 正常退出。在重定向或管道等非交互输入模式下，请不要向 `std::cout` 输出启动欢迎语或带动态行号的提示符，以便自动化验证可靠解析输出。恢复范围见 [OurScheme：输出与错误恢复](OurScheme.md#37-输出与错误恢复)。

### 必看：交互模式与非交互模式

编写 `src/main.cpp` 的 REPL 时，程序可能面对**两种完全不同的标准输入来源**：
1. **交互式终端（TTY）**：直接运行 `./build/SCHEME_INT`，由人从键盘逐行输入表达式；
2. **非交互式输入（管道或文件重定向）**：例如 `./build/SCHEME_INT < test.scm`、`echo "(+ 1 2)" | ./build/SCHEME_INT`，或自动化测试 `python3 test/run_tests.py` 将 `.scm` 文件喂给解释器。

#### 1. 为什么必须区分这两种模式？

核心矛盾在于 **`input.peek()` 与提示符 `scheme> ` 的先后顺序**：
- **在交互模式下**：`input.peek()`（底层调用 `std::istream::peek()`）在输入缓冲区为空时会**阻塞等待用户敲入下一行并按回车**（或按 EOF 快捷键结束输入：Linux/macOS 为 `Ctrl+D`，Windows 为 `Ctrl+Z` 后回车）。如果先调用 `input.peek()` 再打印 `scheme> `，终端上会一片空白，用户根本不知道程序正在等待输入。因此交互模式**必须先输出 `scheme> ` 并 `std::flush`，再去 `peek()`**。
- **在非交互模式下**：如果也在检查 EOF 之前就打印 `scheme> `，当输入文件读到末尾（EOF）时，程序会多打印一个孤立的 `scheme> ` 再退出。因此非交互模式应**先判断 `input.peek() == -1` 是否到达 EOF**，确认还有剩余输入再打印提示符（或者干脆在非交互模式下不打印提示符；两种写法都兼容 `test/run_tests.py` 的自动提示符剥离逻辑）。

#### 2. 跨平台原理与新概念（Windows vs. Linux/macOS）

C++ 标准库本身没有提供“判断 `stdin` 是否连接在交互终端上”的接口，必须调用操作系统 API，而 Windows 与类 Unix（Linux/macOS）的头文件和函数名不同。这里涉及三个概念：

| 概念 | 作用与说明 |
|---|---|
| 条件编译 `#ifdef _WIN32 ... #else ... #endif` | 预处理器在正式编译前根据宏定义决定保留哪一段代码。`_WIN32` 在 Windows（包括 64 位 Windows，无论 MSVC 还是 MinGW）下默认已定义，在 Linux/macOS 下未定义，从而一份源码可在不同平台编译通过。 |
| `stdin` 与 `fileno` / `_fileno` | 操作系统用整数**文件描述符（fd）**标识打开的 I/O 流。`stdin`（来自 `<cstdio>`）是 C 标准输入流；`fileno(stdin)`（Windows 下为 `_fileno(stdin)`）用于取出其底层整数描述符。 |
| `isatty` / `_isatty` | 名字源自 *is a teletype (terminal)*。传入文件描述符后，返回**非 `0`** 表示标准输入来自交互终端，返回 **`0`** 表示标准输入来自文件重定向或管道。Linux/macOS 需 `#include <unistd.h>`，Windows 需 `#include <io.h>`。 |

#### 3. 参考代码

你可以直接参考以下跨平台交互模式检测与提示符输出时机的写法：

```cpp
#include <cstdio>
#include <iostream>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

const bool interactive =
#ifdef _WIN32
    _isatty(_fileno(stdin)) != 0;
#else
    isatty(fileno(stdin)) != 0;
#endif

while (true) {
    // 交互模式：先输出提示符并刷新，再等待 peek()
    if (interactive) std::cout << "scheme> " << std::flush;
    if (input.peek() == -1) break;
    // 非交互模式：确认未到 EOF 再输出提示符（也可省略此行，非交互时不输出提示符）
    if (!interactive) std::cout << "scheme> " << std::flush;

    // 在这里继续完成读取（Reader）、分析（Analyzer）、求值（Evaluator）与输出/错误恢复逻辑
}
```

> **提示：** 若输入文件末尾是未闭合括号等真正不完整的 datum（例如 `(1 2` 后直接 EOF），需要注意区分“纯空白/注释导致的正常结束”与“不完整表达式报错”；同时请保证测试脚本 `test/run_tests.py` 能收到正常结果在 `std::cout`、报错信息在 `std::cerr`、并在 EOF 时返回 `0`。

**C++ hints：**

- `std::optional` 可表示没有产生表达式。
- `std::cout`、`std::cerr` 可分别输出结果和诊断，`std::flush` 可刷新提示。
- 区分输入结束和读取不完整 datum；不要无条件吞掉错误。

## Subtask 5 — Expander：派生形式和宏（15 分）

在 Analyzer 之前将派生语法转换成核心表达式。展开处理的是语法 datum，完成后把 Expander 接入交互循环。

- **`let`：**创建局部绑定；`(let ((x 2) (y 3)) (+ x y))` 得到 `5`。
- **`letrec`：**使递归过程能够引用自身及其他递归过程。
- **`cond`：**依次选择为真的分支，支持 `else`、test-only 和 `=>`。
- **`and` / `or`：**按顺序短路并返回决定结果的值；例如 `(or #f 0 3)` 得到 `0`。
- **`define-syntax` / `syntax-rules`：**保存宏规则，匹配输入语法并生成展开结果。支持 pattern、template、literal 和 `...`，并避免宏引入的名称意外捕获调用处的绑定。

```scheme
(define-syntax make-list
  (syntax-rules ()
    ((make-list item ...) (list item ...))))
(make-list 1 2 3) ; (1 2 3)
```

展开、宏定义位置、重复模式及卫生性要求范围见 [OurScheme：Expander](OurScheme.md#subtask-5--expander派生形式和语法规则)。自行验证重复匹配嵌套宏

**C++ hints：**

- `std::unordered_map` 可按名称保存宏；`std::vector` 可保持规则顺序。
- `std::optional` 可表达匹配失败或不产生表达式的结果。
- `std::unique_ptr` 可持有 `Expander::Impl` 的状态。

## 自动化测试与调试

完成 Subtask 0 并编译出 `./code`（OJ 驱动）和 `./build/SCHEME_INT`（交互循环）后，可以按任务进度使用 Python 3 运行分阶段自动化测试：

```sh
python3 test/run_tests.py --stage reader -v                 # Subtask 1（走 ./code）
python3 test/run_tests.py --stage analyzer -v               # Subtask 2（走 ./code）
python3 test/run_tests.py --stage evaluator --driver oj -v  # 仅完成 Subtask 3 时可先走 ./code
python3 test/run_tests.py --stage evaluator -v              # Subtask 3 + 4（默认测 SCHEME_INT）
python3 test/run_tests.py --stage expander -v               # Subtask 5（接入 main.cpp 后默认测 SCHEME_INT；接入前可加 --driver oj）
python3 test/run_tests.py -v                                # 全部 5 个阶段（含 integration）
```

详细用法、单用例手动复现方法与参数说明见 [test/README.md](test/README.md)。

## Bonus — 四选一（10 分）

完整完成其中一项即可获得 5 分，封顶10分。

**提交仓库时在main函数最上方注明选择！**

### 选项 A：尾递归

**要求：**支持 proper tail recursion：尾位置上的自递归和相互递归不随调用次数增长 C++ 调用栈，结果和副作用保持正确。

**验收：**分别运行至少 1,000,000 次尾调用的自递归和相互递归程序，检查返回值及副作用，不得栈溢出；分别比较 100,000 次和 1,000,000 次调用，确认调用栈空间不随次数增长。包含 `if`、`begin` 和宏展开后的尾位置。
Hint：尾调用优化可在 `Evaluator` 中实现，目前的架构是留好接口实现的，你需要的知识在 R5Rs文档的Tail Recursion部分

### 选项 B：垃圾回收

**要求：**回收不再可达的 Scheme 对象，包括闭包与环境形成的循环；仍可达的值、闭包及其捕获的状态必须保持可用。

**验收：**使用 Valgrind 的 Memcheck 对解释器运行自行编写的输入：在同一进程中反复创建并丢弃闭包与环境构成的循环，同时保留一个可达的有状态闭包，在分配前后分别调用，检查状态连续且结果正确。在运行期间分别于 2,000 次和 22,000 次循环后采集 Valgrind 泄漏检查快照，比较各泄漏类别及仍可达内存的总字节数，后者相对前者增长不得超过 16 MiB。进程正常退出后，Valgrind 不得报告由解释器产生的 `definitely lost` 或 `indirectly lost` 内存。提交输入、验收命令、两次运行中快照和最终泄漏摘要。

```sh
valgrind --leak-check=full --show-leak-kinds=all ./build/SCHEME_INT < gc-test.scm
```

### 选项 C: Be A Contributor!
这个项目由我重构，个人能力有限，但是大家学习了git！任何地方的理解、文稿、代码、编译、运行、调试、测试等问题都可以向我提出，如果确实出现错误，可以考虑向我提出并且向仓库正确提交PullRequest，每个正确发送且我确认收到的PR获得2分

### 选项 D:How to Organize History Gracefully?

Git 提交历史的组织与管理，作为git主讲，我希望更多的人能将git融入自己的工作流；Keep your  commit history  reasonable and Try to explore the power of GIT.


### Acknowledgement:
Developed by 2025级肖睿铭 [@albus](mailto:albus.xiao@sjtu.edu.cn)

Thanks to 2026级宛建宇 [@SDY](mailto:purplecloud@sjtu.edu.cn) ,感谢他在第一轮实现过程中的积极反馈和谏言。
