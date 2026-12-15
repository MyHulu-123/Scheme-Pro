# OurScheme：本项目实现的 R5RS 子集与边界

本文按项目建议完成顺序说明项目中的 Scheme 行为：Reader → Analyzer → Evaluation → main interactive loop → Expander。它是实现行为说明。每一节先给出对应的标准章节和规范要点，再解释项目的行为、示例与边界。

R5RS 官方文本受版权保护。为避免大量转载标准原文，本文使用章节编号、官方链接和中文转述定位规范；需要核对规范措辞时请打开对应原文。**除非明确标注，本文件中的“支持”均表示项目子集行为**

## 参考与阅读方法

- [R5RS HTML 原文](https://www.schemers.org/Documents/Standards/R5RS/HTML/r5rs.html)
- [R5RS PDF](https://standards.scheme.org/r5rs.pdf)
- [README：分阶段实现任务](README.md)
- [Preview：AST、解释器阶段和宏概念](Preview.md)

若标准的完整语义与这里列出的项目行为不一致，应把它视为项目限制或已知差异，而不是推断项目已经实现了标准的全部行为。

文中提到的非法形式和运行时错误都应当报错；不要求使用特定异常子类、错误分类或错误消息。实现可以提供更详细的诊断以方便调试，但不能把错误伪装成正常结果。

## 总览：本项目承诺的范围

完整解释器的数据路径为：

```text
字符 -> Reader ( Datum) -> Expander -> Analyzer / AST -> Evaluator / 值
```
本项目的核心C++语法是多态。
| 阶段 | 本项目关注的能力 | 注意事项|
|---|---|---|
| Reader | 字符流处理 | 仅读入，要求Datum按照Reader分类 |
| Analyzer | AST抽象 | 不应将太多派生语法作为AST节点 |
| Evaluator | 多态求值 | 部分行为我们要求返回值 |
| Expander | 模式匹配 | 不是完整宏系统 |

**所有未指明的原语和派生形式都保证不要求支持**。


# Subtask 1 — Reader：从字符得到 Datum

## R5RS 对照

主要参考 R5RS **§6.3（其他数据类型）**与 **§7.1.1（词法结构）、§7.1.2（外部表示）、§7.1.3（程序语法）**。这些章节定义注释、标识符、常量、组合形式和数据外部表示。Reader 的任务是依据词法/外部表示把字符流转换为结构化 datum，而不是执行 datum。

## 1.1 布尔、数字和 radix 字面量

项目接受：

```scheme
#t
#f
0
-17
+23
3/4
#b1010
#o17
#d42
#x2a
```

前缀 `#b`、`#o`、`#d`、`#x` 分别选择二、八、十、十六进制，统一转化为10进制存储。项目数值表示使用 C++ `int` 保存整数，以及一对 `int` 保存有理数的分子/分母；

不是 R5RS 完整数值塔。

边界行为：

- 非法 radix 数字、数字 token 中混入非法字符会报错。
- 有理数分母不能为零,按无符号整数部分解析；Reader 读取有理数字面量时应将分子与分母约分到最简分数（例如 `6/8` 存储并输出为 `3/4`，`-6/4` 存储并输出为 `-3/2`）；
- 整数、有理数分子或分母在超出实现范围时不能假设可安全表示；应作为错误处理，而不是依赖整数溢出
- 有理数的约分、运算中间值和最终值是不同的边界。即使输入分子/分母可表示，**中间运算也可能超范围**。
- 布尔字面量必须在合法 delimiter（见下形式化规则中的 `DELIM`）处结束。
- `+`、`-` 作为标识符/运算符名称与带符号数字的识别，要由 Reader 的 token 规则决定；在任意表达式里添加空格很可能改变 token 解析

数字 token 的分类：

- 基数前缀：可选 radix 前缀仅支持小写 `#b/#o/#d/#x`，不接受大写。
- 符号位：在 radix 前缀之后（或十进制开头），最多允许一个符号位 `+` 或 `-`。
- 无符号数字主体：主体必须**至少有一位**该进制合法数字；不能出现空主体。
- 有理数形式要求：可写成 `分子/分母`，其中分母必须为正数字串（不带符号），且不为 `0`。
- 数字Token判断：数字 token 后必须在 delimiter 处结束；例如 `12abc` 是非法 token。

形式化Number token 规则(regex)：
> 简单认识一下**正则表达式**吧？
>
>  `[` `]`中的内容表示字符集合，`-`表示范围，例如 `[0-9]` 表示任意十进制数字，`[A-Za-z]` 表示任意 ASCII 字母，中间不用隔开。
>
> `+`、`-`、`.` 等单字符可以直接写在字符集合中，例如 `[+\-]` 表示 `+` 或 `-`。注意在字符集合中 `-` 需要转义，写作 `\-`，否则表示范围。 
>
> `?`表示出现 0 次或 1 次。
>
> `*`表示出现 0 次或多次。
>
> `+`表示出现 1 次或多次。
>
> `|` 表示选择，例如 `a|b` 表示 `a` 或 `b`。

```text
WHITESPACE := ' ' | '\t' | '\r' | '\n'     ; 及其他 ASCII 空白字符
DELIM      := EOF | WHITESPACE | '(' | ')' | '"' | ';' | '\''
BOOL       := '#t' | '#f'                  ; 仅小写
RADIX      := '#b' | '#o' | '#d' | '#x'    ; 仅小写
SIGN       := '+' | '-'
DEC_DIGIT  := [0-9]
BIN_DIGIT  := [01]
OCT_DIGIT  := [0-7]
HEX_DIGIT  := [0-9A-Fa-f]

INT10      := ['#d']? [SIGN]? DEC_DIGIT+
INT2       := '#b' [SIGN]? BIN_DIGIT+
INT8       := '#o' [SIGN]? OCT_DIGIT+
INT16      := '#x' [SIGN]? HEX_DIGIT+

RAT10      := ['#d']? [SIGN]? DEC_DIGIT+ '/' DEC_DIGIT+
RAT2       := '#b' [SIGN]? BIN_DIGIT+ '/' BIN_DIGIT+
RAT8       := '#o' [SIGN]? OCT_DIGIT+ '/' OCT_DIGIT+
RAT16      := '#x' [SIGN]? HEX_DIGIT+ '/' HEX_DIGIT+

NUMBER     := INT10 | INT2 | INT8 | INT16 | RAT10 | RAT2 | RAT8 | RAT16

TOKEN合法 当且仅当：
1) NUMBER 匹配上述任一式；
2) '/' 若存在则仅出现一次；
3) 分母数值不为 0；
4) token 末尾紧跟 DELIM。
```

例如，整数 token `12abc` 不应该被静默拆成 `12` 和 `abc`；它是一个完整 token且不是字面量或合法identifier，应被拒绝。

## 1.2 符号和标识符

符号既可作为表达式变量，也可作为普通数据。项目使用 ASCII 字母、数字和 Scheme 常见标点。`+` 和 `-` 是重要的单字符标识符；`...` 为宏重复语法保留并可作为符号读取。

```scheme
alpha
set!
list?
...
'alpha
```

相似拼写要逐个按 token 判断。例如 `alpha.beta` 可作为一个符号；
列表中的独立 `.` 有 dotted-list-tail 意义，不能和符号中的点混为一谈。

错误边界：

- 空 token 不是标识符。
- 不符合首字符/后续字符规则的匹配的 token 应拒绝。

标识符 token 的分类：

- 首字符分类：首字符必须是 ASCII 字母或 `!$%&*/:<=>?^_~`。
- 后续字符分类：后续字符允许首字符集合、数字 `0-9`，以及 `+ - . @`。
- 特例分类：`+` 和 `-` 可以单独作为合法标识符，但只能是单字符，`++`、`--`、`+-` 都非法。
- 保留特例：`...` 作为合法符号读取（供宏模式重复语法使用）。
- 大小写分类：标识符按原样保存并比较，大小写敏感；`abc` 与 `ABC` 是不同符号。

形式化Symbol token 规则：

```text
INITIAL         := [A-Za-z] | [!$%&*/:<=>?^_~]
SPECIAL_SUBSEQ  := [+.\-@]
SUBSEQUENT      := INITIAL | [0-9] | SPECIAL_SUBSEQ

IDENTIFIER      := INITIAL SUBSEQUENT*
PECULIAR        := '+' | '-'
ELLIPSIS        := '...'

SYMBOL_TOKEN    := IDENTIFIER | PECULIAR | ELLIPSIS

TOKEN_OK(SYMBOL_TOKEN) 当且仅当 token 末尾紧跟 DELIM。
```

## 1.3 字符与字符串

字符外部形式采用 `#\` 加一个ASCII字符，例如：

```scheme
#\a
#\x
```

当前实现按单字符读取；R5RS 的 `#\space` 等命名字符形式和转义字符不受支持，若 `#\` 后面没有字符，应报错。

字符串使用双引号。 Reader 识别的转义为：

| 输入 | 字符串中的内容 |
|---|---|
| `\n` | 换行 |
| `\t` | 制表符 |
| `\\` | 反斜线 |
| `\"` | 双引号 |
其他反斜线转义属于非法输入。

未闭合字符串、转义符后立即 EOF 都必须报错，不应返回半截字符串。

例子：

```scheme
"hello"
"one\n two"
"quote: \""
```

## 1.4 列表、Pair 和 dotted tail

R5RS 中 Pair 是基本复合数据；proper list 是由 Pair 链接并以**空表**结束的结构。项目支持：

```scheme
()
(a)
(a b c)
(a (b c))
(a . b)
(a b . c)
(a . (b . c))
```

以下边界必须区分：

```scheme
(alpha.beta)       ; 一个符号元素
(alpha . beta)     ; 合法Pair 结构，beta 是尾部
(alpha . (beta))   ; 尾部是一个一元列表
```

dotted list 中的点必须位于列表元素边界。点前必须已有至少一个元素，点后必须**恰有一个** datum，之后只能关闭（即右括号）当前列表：

```scheme
(. a)              ; 错：点前没有元素
(a .)              ; 错：点后没有 datum
(a . b c)          ; 错：点后又多出一个元素
(a . b . c)        ; 错：一个列表不能有两个 dotted-tail 分隔点
(.alpha)           ; 不表示 dotted pair；若符号规则不允许则报错
```

Remark: Reader 产生 Pair，不负责断言它是不是 proper list。比如 `(a . b)` 是合法 Pair datum；后续原语中的 `list?` 可将它判断为 improper list。

## 1.5 空白、注释和多 datum 输入

空格、换行、制表符等 whitespace 作为delimiter用于分隔 token，不改变 datum 的语义。分号 `;` 开始行注释，直到换行或输入结束：

```scheme
; 顶层注释
(a ; 列表中的注释
 b)
```

一个字符流可以包含多个 datum，Reader 每次读取一个；顶层驱动循环继续读取直到 EOF。列表内部如果存在，也要跳过注释和空白。

需要重点测试的 Reader 边界：

- 文件开头、表达式之间和列表内部的空白。
- 空行、连续注释、EOF 前无换行的注释。
- `;`、括号、引号出现在字符串中时不应误当作语法分隔符。
- 读取一个错误 datum 后，循环应当重新开始读取 ，而不是让错误传播到下一个 datum。
## 1.6 Quote 类缩写

Reader 支持把缩写转换为显式列表形状：

```scheme
'x       ; (quote x)
```

这些形式是 Reader 的结构转换。quote (`'`) 对应的 `quote` 表达式。

# Subtask 2 — Analyzer：检查表达式并生成 AST

## R5RS 对照

主要参考 **§3.1（变量、语法关键字和环境）**、**§4.1（基本表达式）**及 **§5.2（程序和定义）**。Analyzer 的工作是把 Reader datum 放入程序语境抽象为AST

## 2.1 表达式 Datum 与 AST

同一个列表形状可能是调用，也可能是特殊形式或数据：

```scheme
(+ 2 3)        ; 调用
'(+ 2 3)       ; 引用的数据，内容不分析为加法
(if #t 1 2)    ; 条件表达式
```

Analyzer 通常先检查 Pair/list 形状和关键字，再递归分析子表达式。非法形式应在此阶段拒绝，而不是让 Evaluator 猜测其意图。

AST是什么详见 [Preview.md 的 AST 章节](Preview.md#6-ast)。

## 2.2 变量引用和词法作用域

变量引用需要能解析到编译期环境中的绑定。局部环境逐层嵌套，内层同名绑定遮蔽外层绑定：

```scheme
(define x 10)
((lambda (x) x) 20)  ; 局部 x
x                    ; 顶层 x 仍是 10
```

未绑定变量会在分析阶段报错。

解析与运行时值查找是两个相关但不同的操作：Analyzer从编译期环境获得绑定信息 ，Evaluator 从运行时环境取得值。

边界：

- `set!` 只能修改已解析到的绑定，不可以创建变量后赋值。
- lambda 参数名称在其过程体中形成新绑定。
- 过程的重复参数应被拒绝。
- 名称在内部环境中的遮蔽不等于重复定义同一层绑定。

## 2.3 建议的核心表达式

| 形式 | 边界行为注意| 例子 |
|---|---|---|
| 常量 | datum 类型中属于可作为字面量的类型 | `42`、`#t`、`"hi"` |
| `quote` | 必须有且只有一个 datum 参数 | `(quote (a b))` |
| 变量 | 变量在解析阶段不求值 | `counter` |
| `if` | 一个条件、一个 consequent、可选一个 alternative | `(if test yes no)` |
| `begin` | 表达式序列满足项目要求 | `(begin e1 e2)` |
| `define` | 定义目标需要合法 | `(define x 10)` |
| `set!` | 合法变量名和一个赋值表达式，绑定须存在 | `(set! x 11)` |
| `lambda` | 参数表需要合法且必须有过程体 | `(lambda (x) (+ x 1))` |
| 调用 | 将 operator 与每个 operand 递归分析 | `(f e1 e2)` |


错误形状示例：

```scheme
(quote a b)          ; quote 参数过多
(if #t 1 2 3)       ; if 参数过多
(begin)              ; 空 begin 不符合项目约束
(lambda (x x) x)     ; 重复参数
(lambda () )         ; 没有过程体
(set! missing 1)     ; 若 missing 未绑定则失败
```

## 2.4 定义与过程调用

项目支持顶层变量定义和函数定义简写：

```scheme
(define answer 42)
(define (square x) (* x x))
```

函数定义简写可转换为“绑定一个 lambda”的等价结构。调用形式本身可使用计算得到的过程：

```scheme
((if #t + -) 3 4)
```

Analyzer 检查表达式结构和名称；

过程值是否可调用、primitive参数类型是否正确，属于运行时检查在evaluator。

`define` 只允许在顶层进行，禁止在局部作用域（如lambda内define）。新顶层名称在分析初始化表达式前预留，因此可以定义直接递归过程；若初始化分析失败，预留名称会回滚。

尚未出现的未来顶层定义不会自动预声明，所以在它定义之前分析对该名称的引用会失败。

重复定义同一全局名称也会失败。

# Subtask 3 — Evaluator：在环境中求值 AST

## R5RS 对照

主要参考 **§3.1（环境与求值）**、**§3.5（proper tail recursion）**、**§4.1（基本表达式）**、**§6.3（数据类型）**、**§6.4（控制特性）**、**§6.5（等价谓词）**与 **§6.6（数值）**。Evaluator 的工作是把 AST 计算求值，并产生定义、赋值、输出等。

## 3.1 真值、分支和表达式结果

Scheme 中有只有 `#f` 是假；`0`、空表、字符串和其他值都是真：

```scheme
(if 0 'yes 'no)      ; yes
(if '() 'yes 'no)    ; yes
(if #f 'yes 'no)     ; no
```

`if` 只求值被选择的分支。`begin` 从左到右执行，返回最后一个表达式的结果。`and` 和 `or` 从左到右短路，并返回决定结果的原始值。

错误行为：

```scheme
(and #f (/ 1 0))  ; 不会执行除法
(or 0 (/ 1 0))    ; 0 为真，后续除法不执行
```

顶层定义、赋值等产生 Void 的表达式不会打印 Scheme 值。Void 不是 `#f`，也不等于空列表。

## 3.2 环境、闭包和递归

过程调用会创建参数环境。闭包捕获其定义时的词法环境，因此可以引用外层参数并保留可变状态：

```scheme
(define make-counter
  (lambda (n)
    (lambda ()
      (set! n (+ n 1))
      n)))
(define c (make-counter 0))
(c) ; 1
(c) ; 2
```

两个独立的 `make-counter` 调用持有不同的 `n`；同一闭包的重复调用共享自己的 `n`。递归过程通过可见的外层绑定调用自身。

项目bonus尾递归实现要求尾递归和互相尾递归不会随着调用次数持续增加 C++ 调用栈。例如：

```scheme
(define loop
  (lambda (n)
    (if (= n 0)
        'done
        (begin (set! n (- n 1))
               (loop n)))))
(loop 1000000)
```
不能爆栈

## 3.3 参数列表和 arity

支持以下 lambda 参数形状：

```scheme
(lambda (x y) body ...)       ; 固定 arity
(lambda (x . rest) body ...)  ; 至少一个，额外参数进入 rest
(lambda args body ...)        ; 所有参数进入 rest
```

例如：

```scheme
((lambda (x . rest) rest) 1 2 3) ; (2 3)
((lambda args args) 1 2)         ; (1 2)
```

参数数量不足、固定参数过多都应报错。不同 primitive 可以有不同的允许参数数量；不能假定所有过程都是固定二元。

## 3.4 Pair/list 与内建过程

全局环境提供的主要原语包括：

| 类别 | 名称 |
|---|---|
| 算术 | `+`、`-`、`*`、`/` |
| 比较 | `=`、`<`、`>`、`<=`、`>=` |
| Pair/list | `cons`、`car`、`cdr`、`list` |
| 谓词 | `pair?`、`null?`、`list?`、`not`、`boolean?`、`number?`、`symbol?`、`eq?`、`equal?` |
| 输出 | `write`、`newline` |

以下过程的参数是已经求值的 Scheme 值。参数个数不符合要求，或者 `car` / `cdr` 的参数不是 Pair，均应报错。

| 过程 | 参数数量 | 行为 |
|---|---:|---|
| `cons` | 2 | 创建一个 Pair；第一个参数是 car，第二个参数是 cdr，第二个参数不必是列表。 |
| `car` | 1 | 返回 Pair 的 car；空表不是 Pair。 |
| `cdr` | 1 | 返回 Pair 的 cdr；结果可以是任意值。 |
| `list` | 0 个或更多 | 按参数顺序构造以空表结尾的列表；无参数时返回空表。 |
| `pair?` | 1 | 参数是 Pair 时返回 `#t`，否则返回 `#f`。 |
| `null?` | 1 | 参数是空表时返回 `#t`，否则返回 `#f`。 |
| `list?` | 1 | 参数是以空表结尾的 proper list 时返回 `#t`，否则返回 `#f`；空表本身也是列表。 |
| `not` | 1 | 参数是 `#f` 时返回 `#t`，其他值均返回 `#f`。 |
| `boolean?` | 1 | 参数是 `#t` 或 `#f` 时返回 `#t`，否则返回 `#f`。 |
| `number?` | 1 | 参数是整数或有理数时返回 `#t`，否则返回 `#f`。 |
| `symbol?` | 1 | 参数是符号时返回 `#t`，否则返回 `#f`；字符串不是符号。 |

`eq?` 和 `equal?` 各接收两个参数，具体规则见 [3.6](#36-eqequal-和身份)。Pair 和 proper list 的区别：

```scheme
(cons 'a 'b)     ; (a . b)
(cons 'a '(b c)) ; (a b c)
(car '(a . b))   ; a
(cdr '(a . b))   ; b
(list 1 2 3)     ; (1 2 3)
(list)           ; ()
(pair? '(a . b)) ; #t
(list? '(a . b)) ; #f
(list? '(a b))   ; #t
(null? '())      ; #t
(not '())        ; #f：只有 #f 为假
(boolean? #f)    ; #t
(number? 3/4)    ; #t
(symbol? "a")    ; #f
```

`list?` 对非循环结构判断 proper list；项目不要求处理循环列表。

## 3.5 数值范围和精确运算

实现以整数和精确有理数为主，不提供完整 R5RS 数值塔（如完整的 exact/inexact、实数、复数、特殊数值语义）。Reader 和 Datum 使用 32 位 C++ `int` 范围约束输入/最终结果；运算及比较的分子分母交叉乘积使用 `int64_t`，但没有每个中间乘法的溢出检查。大整数边界输入必须谨慎：不能把超过 `int64_t` 中间范围的乘积作为可靠测试预期。

示例：

```scheme
(+ 1/2 1/3)  ; 5/6
(/ 6 4)      ; 3/2
(* 3/7 14/9) ; 2/3
```

有理数要化简；分母为 1 时结果可为整数：

数值超范围或除零必须显式报错。

## 3.6 `eq?`、`equal?` 和身份

两个谓词都恰好接收两个参数。`eq?` 不做结构比较：本项目的整数、布尔值和符号分别按数值、真假和符号名比较；其他对象按内部对象身份比较。R5RS 允许数字和字符的 `eq?` 结果依实现而异，本项目的有理数和字符采用对象身份比较，使用时不应将其当作可移植的值比较。

`equal?` 比较字符串内容，并递归比较 Pair 的 car 和 cdr，因此可比较嵌套表和点对；整数和有理数按数值比较，字符按字符值比较，符号和布尔值按值比较，过程按对象身份比较。当前项目没有向量或公开的 `eqv?` 原语。`equal?` 只保证对非循环结构终止。

```scheme
(eq? (list 1 2) (list 1 2))    ; #f：分别构造的 Pair
(equal? (list 1 2) (list 1 2)) ; #t：内容和结构相同
(equal? '(a . b) '(a . c))     ; #f
(equal? "abc" "abc")           ; #t
```

不要依赖标准未指定的 `eq?` 结果，例如两个相同的列表或字符串字面量是否共享对象。数值相等也可以使用 `=`。

## 3.7 输出与错误恢复

`write` 恰好接收一个参数，将该值通过 Datum 的 `write` 接口输出到标准输出，**不自动追加换行**，返回 Void。`newline` 不接收参数，向标准输出写入一个换行符并返回 Void。参数个数不符合要求时应报错。`display` 不属于本作业要求的原语。

当前提供的 Datum 输出格式如下；列表与点对中的元素使用相同规则递归输出：

| 值 | 输出示例 |
|---|---|
| 布尔、整数、有理数、符号 | `#t`、`42`、`3/4`、`abc` |
| 字符、字符串 | `#\a`、`"hello"` |
| 空表、列表、点对 | `()`、`(1 2)`、`(a . b)` |
| 过程、Void | `#<procedure>`、`#<void>` |

提供的字符串打印实现只在内容外加双引号，不对内部引号、反斜线或换行做转义，因此不能保证所有字符串输出都能被 Reader 原样读回。过程和 Void 的输出也是项目使用的表示，而不是可读入的 Scheme 字面量。

例如连续执行 `(write "hello")`、`(write '(1 2))` 和 `(newline)` 会输出 `"hello"(1 2)` 再换行。REPL 自身还会对每个非 Void 求值结果调用 Datum 的 `write` 并输出换行；不要把它与 `write` 过程本身添加换行混淆。

REPL 在表达式级别捕获展开、分析和求值异常并继续后续输入。Reader 错误后的恢复依赖当前字符流能否可靠跳到下一 datum；不能保证对每一种不完整列表或字符串都能精准同步。

## 3.8 OJ 驱动

`src/oj_main.cpp` 是独立的 OJ 入口，学生需在 CMake 中将其构建为 `code` 并链接`SCHEME_LIB`，**放在根目录下** 。它不输出交互提示。输入第一行选择模式，后续输入是 Scheme datum：

- `READER`：逐个读入并输出 datum；没有 datum 或读取失败时输出 `ERROR`。
- `ANALYZER`：直接分析核心语法，每个 datum 分析成功输出 `OK`，失败输出 `ERROR`；预先登记基本过程名称。此模式不要求具体 AST 节点分类，与参考实现输出节点类别的协议不同。
- `EVALUATOR`：直接分析和求值核心语法，输出非 Void 值。
- `INTEGRATION`：先展开再分析和求值，输出非 Void 值；宏定义本身不输出结果。

每条输出占一行；求值过程中的 `write` 和 `newline` 仍按自身语义输出。分析、展开或求值错误输出 `ERROR` 后继续读取下一 datum；Reader 发生错误时输出 `ERROR` 并结束本次驱动。无效或缺失模式输出 `ERROR`

```text
READER
42
'(a b)
```

输出为 `42` 和 `(quote (a b))`，各占一行。自行验证时应同时检查正常结果、错误以及后续表达式是否继续处理。

# Subtask 4 — main interactive loop：连接各阶段

交互循环的结果输出、错误恢复及其限制见 [3.7 输出与错误恢复](#37-输出与错误恢复)。在 Expander 完成前，将 Reader 的结果直接送给 Analyzer；完成后再将展开器接入。

REPL 入口需要同时适配**交互式终端输入**与**管道/文件重定向输入**两种场景：
- 终端交互模式下，应在阻塞等待用户输入前先输出并刷新提示符（如 `scheme> `）；
- 管道或文件重定向模式下，到达输入末尾（EOF）时应正常退出并返回 `0`，不得阻塞或依赖不存在的额外输入（是否在非交互模式下省略或先检查 EOF 再输出提示符均可，测试脚本会自动剥离行首提示符）。

Windows 与 Linux/macOS 下检测标准输入是否为交互终端存在平台差异，完整原理与参考代码见 [README：必看：交互模式与非交互模式](README.md#必看交互模式与非交互模式)。

# Subtask 5 — Expander：派生形式和语法规则

## R5RS 对照

主要参考 **§4.2（派生表达式）**、**§4.3（宏）**与 **§5.2（顶层定义）**。R5RS 的 derived expressions 允许以更方便的形式表达核心语法；`syntax-rules` 则使用模式和模板描述语法转换。

## 5.1 `let`

普通 `let` 建立一组局部绑定，初始化式在新绑定生效前求值，形式可理解为匿名过程调用：

```scheme
(let ((x 2)
      (y 3))
  (+ x y))
```

它与下面的基本结构类似：

```scheme
((lambda (x y) (+ x y)) 2 3)
```

注意多个初始化式的作用域：普通 `let` 的初始化表达式不能引用同一组新绑定中的其他名称。是否保证初始化式求值顺序要遵循标准/项目明确语义，避免在多个初始化式间依赖副作用顺序。

本项目支持普通 `let`，不应推断支持所有命名 `let` 变体。

## 5.2 `letrec`

`letrec` 用于定义相互递归过程：

```scheme
(letrec ((even? (lambda (n)
                  (if (= n 0) #t (odd? (- n 1)))))
         (odd? (lambda (n)
                 (if (= n 0) #f (even? (- n 1))))))
  (even? 10))
```

递归过程体需要在所有名字已建立后调用。项目通过占位绑定和后续赋值来实现这种效果；当前占位初值为 `#f`，因此它不是完整 R5RS 对未初始化递归绑定的错误语义。

对于一般形式，先用 `let` 建立全部占位绑定，再依次赋值并执行过程体：

```scheme
;; 输入
(letrec ((name1 init1) (name2 init2))
  body1 body2 ...)

;; 展开结果；其中的 let 还需要继续展开
(let ((name1 #f) (name2 #f))
  (set! name1 init1)
  (set! name2 init2)
  body1 body2 ...)
```

绑定数量可以为零；每个名称和初始化式按输入顺序对应，过程体按顺序执行。展开后的占位绑定必须对所有初始化式和过程体可见，使过程体中的递归引用能解析到相应绑定。

安全使用建议：只在 `letrec` 初始化式中创建 lambda/过程，不要在初始化阶段立即读取另一个尚未初始化的变量。

## 5.3 `cond`

项目支持普通分支、`else`、test-only 分支和 `=>` 接收过程的分支：

```scheme
(cond ((> x 0) 'positive)
      ((= x 0))
      (else 'negative))
```

test-only 分支在测试为真时返回测试值。`=>` 分支把真测试值交给接收过程；测试表达式不能为了构造展开结果而求值多次。`else` 只能出现在有效的最后分支位置。分支缺少必要表达式、`else` 后有分支、无匹配且无 `else` 等情况应分别检查。

```scheme
(cond ((= 2 2)))                ; test-only，结果为真测试值
(cond ((> x 0) => handle))      ; 将测试值传给 handle
(cond ((= x 0) 'zero)
      (else 'other))
```

以下是各类分支的展开规则；`clause ...` 表示后续分支，展开出的 `cond` 和 `let` 需要继续展开：

| 输入形式 | 等价展开 |
|---|---|
| `(cond)` | `(if #f #f)`，求值得到 Void |
| `(cond (else e1 e2 ...))` | `(begin e1 e2 ...)` |
| `(cond (test e1 e2 ...) clause ...)` | `(if test (begin e1 e2 ...) (cond clause ...))` |
| `(cond (test) clause ...)` | `(let ((tmp test)) (if tmp tmp (cond clause ...)))` |
| `(cond (test => proc) clause ...)` | `(let ((tmp test)) (if tmp (proc tmp) (cond clause ...)))` |

`else` 必须是最后一个分支且至少有一个结果表达式；`=>` 分支恰有一个接收过程表达式。`tmp` 代表新引入的临时绑定，不能捕获输入中已有的同名变量；它保证 test-only 和 `=>` 分支的测试式只求值一次。`=>` 的过程表达式只在测试为真时求值。没有分支匹配且没有 `else` 时，最终展开到 `(cond)`，得到 Void。

## 5.4 `and` 和 `or`

`and` 和 `or` 从左到右求值并短路，返回决定结果的原始值，而不是一律返回布尔值。`(and)` 得到 `#t`，`(or)` 得到 `#f`；`(and #f (/ 1 0))` 不会除零，`(or 0 (/ 1 0))` 得到 `0`。

## 5.5 `define-syntax` / `syntax-rules`

宏定义使用 `syntax-rules` 的 literal 列表、一个或多个规则、模式与模板：

```scheme
(define-syntax identity
  (syntax-rules ()
    ((identity expression) expression)))

(identity (+ 20 22))
```

### 模式边界

- `_` 可作为不捕获输入内容的通配位置。
- 模式变量捕获一个语法片段；同一规则中重复使用时必须满足匹配约束。
- literal 标识符用来匹配语法关键字，不应简单理解为普通字符串比较。
- 列表、嵌套列表和 dotted-tail 模式需要分别覆盖。
- 一个宏可以有多条规则；选择规则的先后和匹配失败行为必须验证。

### Ellipsis 边界

```scheme
(define-syntax make-list
  (syntax-rules ()
    ((make-list item ...)
     (list item ...))))
```

`...` 表示对匹配元素重复模板片段。至少要测试零次、一次、多次、嵌套两层、dotted pattern 和模板中不同重复变量路径。模板引用重复变量时，必须处于对应的 ellipsis 深度。

### 宏定义位置

项目把用户 `define-syntax` 限制在顶层 definition section：在顶层普通表达式开始前可定义宏；首个普通表达式后，再出现自定义宏定义会被拒绝。宏定义本身不产生普通运行时值。

### 卫生性与当前限制

宏模板引入的标识符会被转换成内部唯一名称，以减少与调用位置局部变量意外冲突；模板自由标识符通过定义侧 alias 解析。这是实现卫生性的机制之一。

但项目的 literal 名称匹配目前按符号名，而非完整的词法绑定身份比较。因此不要把它描述为完整 R5RS hygienic macro 系统。碰到同名但来自不同词法绑定的 literal 时，当前实现可能与标准要求不同。宏展开后还需检查错误源位置、递归展开和 alias 环境的一致性。

## 项目测试入口

仓库在 [`test/`](test/README.md) 目录下提供了分阶段 Python 自动化黑盒测试套件（不依赖内部 AST 子类或特定报错文本）。构建好 `./code` 与 `./build/SCHEME_INT` 后，可通过以下命令按阶段或全量运行：

```sh
cmake -S . -B build
cmake --build build
python3 test/run_tests.py -v
```

各阶段对应的驱动方式与单独复现方法见 [test/README.md](test/README.md)。

## R5RS 章节索引

| 主题 | R5RS 章节 |
|---|---|
| 标识符、数字、注释与词法构造 | §7.1.1 |
| 字面量和 Pair/list 外部表示 | §6.3、§7.1.2 |
| Scheme 程序与定义 | §5.2、§7.1.3 |
| 基本表达式、quote、if、lambda、set!/define | §4.1 |
| `cond`、`and`、`or`、`let`、`letrec` | §4.2 |
| `syntax-rules` 模式与模板 | §4.3 |
| 过程调用和控制特性 | §6.4 |
| 等价谓词 | §6.5 |
| 数值运算 | §6.6 |
