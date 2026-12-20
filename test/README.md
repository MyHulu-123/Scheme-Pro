# Scheme-Pro 自动化测试与调试指南

本目录提供一套轻量级、分阶段的 Python 3 黑盒自动化测试套件，覆盖 **Subtask 1 ~ 5** 的核心语义、边界条件与错误恢复行为，帮助你快速定位实现中的 Bug。

> **说明**：本测试套用于本地快速调试（以基础与边界测试为主），不包含 OJ 隐藏测试点、长算法综合题以及 Bonus 尾递归压测。

## 目录结构

```text
test/
├── README.md                 # 本说明文档
├── run_tests.py              # 零依赖 Python 3 测试运行器
└── cases/
    ├── 01_reader/            # Subtask 1: Reader 词法与结构边界（READER 模式）
    ├── 02_analyzer/          # Subtask 2: Analyzer 语法、作用域、define 回滚与错误恢复（ANALYZER 模式）
    ├── 03_evaluator/         # Subtask 3+4: Evaluator 核心求值、原语与 REPL 错误恢复（默认走 SCHEME_INT）
    ├── 04_expander/          # Subtask 5: Expander 派生形式与 syntax-rules 宏（默认走 SCHEME_INT）
    └── 05_integration/       # 跨阶段联动与 OJ 协议检查（默认走 ./code 的 INTEGRATION 模式）
```

## 分阶段前置依赖与默认驱动

| 阶段 (`--stage`) | 默认驱动 | 默认可执行文件 | 需要完成的前置任务 |
|---|---|---|---|
| `reader` | OJ 驱动 (`READER`) | `./code` | Subtask 0 + Subtask 1（无需 Analyzer / Evaluator / REPL） |
| `analyzer` | OJ 驱动 (`ANALYZER`) | `./code` | Subtask 0 + Subtask 1 + Subtask 2（无需 Evaluator / REPL） |
| `evaluator` | **REPL 驱动** | `./build/SCHEME_INT` | Subtask 0 + Subtask 1 + Subtask 2 + Subtask 3 + Subtask 4（若仅完成 Subtask 3，可加 `--driver oj` 先测 `./code`） |
| `expander` | **REPL 驱动** | `./build/SCHEME_INT` | Subtask 0 ~ Subtask 5（Expander 接入 `main.cpp`；接入前可加 `--driver oj` 先测 `./code`） |
| `integration` | OJ 驱动 (`INTEGRATION`) | `./code` | Subtask 0 ~ Subtask 5（核对最终 OJ 入口 `./code`） |

> **REPL 约定**：`evaluator` 与 `expander` 默认直接运行你的交互循环可执行文件 `./build/SCHEME_INT`，无需额外适配任何内部 C++ 类或对象读取接口。测试脚本会自动探测并剥离行首提示符（如 `scheme> `），只要求正常结果输出到 `std::cout`、报错信息输出到 `std::cerr`、且遇到错误后能继续处理后续输入并在 EOF 时返回 `0`。

## 常用运行命令

首先确保已按 `README.md` 配置并构建项目（生成 `./build/SCHEME_INT` 和根目录 `./code`）：

```sh
cmake -S . -B build
cmake --build build
```

1. **按开发进度分阶段测试**：

```sh
# 完成 Subtask 1 (Reader) 后：
python3 test/run_tests.py --stage reader -v

# 完成 Subtask 2 (Analyzer) 后：
python3 test/run_tests.py --stage analyzer -v

# 完成 Subtask 3 后（尚未完成 Subtask 4 的 main.cpp 时，先走 ./code）：
python3 test/run_tests.py --stage evaluator --driver oj -v

# 完成 Subtask 3 + 4 (Evaluator + main REPL) 后：
python3 test/run_tests.py --stage evaluator -v

# 完成 Subtask 5 (Expander) 后（尚未接入 main.cpp 时可先加 --driver oj）：
python3 test/run_tests.py --stage expander -v

# 全部 5 个阶段一起验证：
python3 test/run_tests.py -v
```

2. **在 REPL 与 OJ 驱动之间切换（适用于 `evaluator` / `expander` / `integration`）**：

```sh
# 使用 ./code 的 EVALUATOR / INTEGRATION 模式运行后三个阶段
python3 test/run_tests.py --stage evaluator --stage expander --stage integration --driver oj

# 使用 ./build/SCHEME_INT 运行 integration 阶段
python3 test/run_tests.py --stage integration --driver repl
```

3. **筛选用例、快速失败与列出用例**：

```sh
# 列出所有阶段和用例
python3 test/run_tests.py --list

# 只跑包含某个关键词的用例，并在第一个失败处停下
python3 test/run_tests.py --filter rationals -x -v
```

4. **手动单独复现某一个失败用例**：

失败时脚本会直接打印 `Repro` 命令，也可以直接将输入文件重定向给对应可执行文件查看完整输出：

```sh
# Reader / Analyzer (.in 文件自带首行模式)
./code < test/cases/01_reader/03_rationals.in

# Evaluator / Expander (.scm 文件直接喂给 REPL)
./build/SCHEME_INT < test/cases/03_evaluator/05_arithmetic_and_rationals.scm

# 或在 OJ 模式下手动运行 .scm 文件
{ echo INTEGRATION; cat test/cases/05_integration/01_macros_closures_and_state.scm; } | ./code
```

## Bonus A 尾递归验收

`test/tail_calls.scm` 通过宏生成 `begin` 的尾位置，并用计数器核对自递归和相互递归的副作用。下面的命令分别运行十万次和百万次尾调用，两次都使用 128 KiB 的栈上限。

```sh
for calls in 100000 1000000; do
    { cat test/tail_calls.scm; printf '\n(check-tail-calls %s)\n' "$calls"; } |
        (ulimit -s 128 && ./build/SCHEME_INT)
done
```

每轮输出 `(done n even n)`，两个计数都应等于本轮的 `n`。

## 其他选项

- `--oj-exe <path>`：指定 OJ 驱动可执行文件路径（默认 `./code`）。
- `--repl-exe <path>`：指定 REPL 可执行文件路径（默认 `./build/SCHEME_INT`）。
- `--timeout <sec>`：单用例超时时间（默认 `3.0` 秒）。
