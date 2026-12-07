# WusicPlayer 排序/分类 DSL 设计

> **状态**: 已实现 · 本文是语言参考(语法/属性/原语/语义), 实现细节以 `src/core/dsl/` 为准
>
> **相关文档**: [架构设计](ARCHITECTURE.md) · [使用说明](USAGE.md)
>
> **适用范围**: 歌单排序 (`PlaylistViewModel::set_sort_expression`) 与
> 媒体库自定义分类 (`LibraryBrowseModel::set_dsl_grouping`); 两者共用同一个引擎与属性注册表。

## 1. 设计目标与决策

目标: 用一份**可读、可存、可校验**的文本规则描述"怎么排、怎么分组", 取代散落在代码里的
`SortType` 枚举与 `%key%` 表达式。

- **不做旧格式兼容** —— 当时没有用户, 引擎全新, 保持干净。
- **属性直接引用** —— 不写 `%` 包裹; 属性与关键字大小写无关。
- **显式小节关键字** —— `sort { ... }` / `group { ... }` / `bucket { ... }`。
- **结构化而非语义化** —— 显式定界符、无隐式规则、无歧义。
- **`group` 与 `bucket` 互斥** —— 同一份规则里二选一, 语义清晰: 一个按属性值聚合, 一个按表达式键聚合。
- **字符串排序用 `QCollator`** —— 语言感知、忽略大小写; 不自研排序。
- **花括号定界** —— 语法结构与代码行/缩进无关, 存进 JSON 也不会被格式化破坏。
- **原语模型** —— AST 是原语树; 块式语法只是原语的表面拼写(见 §6), 因此换一种表面语法不需要改引擎。

## 2. 语言总览

一个 DSL 由**三个小节**组成, 每个小节以关键字 + `{}` 块呈现, 各出现至多一次:

```
sort   { ... }   多键排序(可全局)
group  { ... }   多级分组(按属性值聚合)     ── 二选一
bucket { ... }   条件分类(按表达式键聚合)   ── 二选一
```

- 小节顺序任意, 块之间只需空白(换行/空格/`;` 均可, 视作空白)。
- `group` 与 `bucket` 互斥; 缺省 `sort` = 保持原顺序; 缺省 `group`/`bucket` = 平铺。
- 分组后: 组间按分组键排序, 组内按 `sort` 排序。

## 3. 语法规范 (BNF)

### 3.1 结构

```
dsl          := section (SEP? section)*
section      := sort_block | group_block | bucket_block
sort_block   := "sort"   "{" sort_item (SEP sort_item)* "}"
group_block  := "group"  "{" group_item (SEP group_item)* "}"
bucket_block := "bucket" "{" branch      (SEP branch)*      "}"
SEP          := ";" | NEWLINE          -- 等价分隔符; 块外为纯空白
```

### 3.2 小节子句

```
sort_item    := property (dir)? (nulls_mode)?
group_item   := property (dir)?
dir          := "asc" | "desc"                  -- 默认 asc
nulls_mode   := "nulls" ("first" | "last")      -- 仅 sort; 默认 nulls last
branch       := "if"   expr "then" key_expr
              | "elif" expr "then" key_expr
              | "else" key_expr
key_expr     := STRING | expr                   -- 分类键: 字面量或表达式
```

### 3.3 表达式

```
expr      := ternary
ternary   := or_expr ("?" expr ":" expr)?
or_expr   := and_expr (("or" | "||") and_expr)*
and_expr  := not_expr (("and" | "&&") not_expr)*
not_expr  := ("not" | "!") not_expr | cmp_expr
cmp_expr  := add_expr (cmp_op add_expr)?
cmp_op    := "==" | "!=" | "<" | "<=" | ">" | ">="
add_expr  := mul_expr (("+" | "-") mul_expr)*
mul_expr  := unary (("*" | "/" | "%") unary)*
unary     := ("-" | "+") unary | postfix
postfix   := primary
primary   := NUMBER | STRING | "true" | "false" | "null"
           | property | func_call | "(" expr ")"
func_call := ident "(" args? ")"
args      := expr ("," expr)*
```

### 3.4 词法

- 标识符: `[A-Za-z_][A-Za-z0-9_]*`, 解析时大小写无关(归一为小写)。
- 数字: 整数(`0`, `-3`, `2026`)。
- 字符串: 双引号 `"..."` 或单引号 `'...'`; 转义 `\" \' \\ \n \t`。
- 注释: `#` 到行尾, 块内块外均可。
- 保留字: `sort group bucket if elif else then asc desc nulls first last and or not true false null`。
- 属性名不得与保留字冲突(注册表构建时检查)。

## 4. 属性注册表

注册表 = 引擎唯一的数据源: 新增属性只需登记"标识符 + 类型 + 取值函数", 排序/分组/分类自动获得能力。
类型只有 `string` / `int` / `bool` 三种。

**元数据(直接来自 `TrackMetaData`)**

- `title` / `artist` / `album` / `album_artist` / `genre` / `composer` / `comment` / `lyrics` /
  `encoder` / `date`(原始串) —— string
- `year` / `bitrate` / `start_at` —— int
- `track`(别名 `track_number`) / `disc`(别名 `disc_number`) / `disc_total` —— int
- `duration`(别名 `length`, 单位秒) —— int

**文件与路径**

- `filename` —— 文件名 (string)
- `filepath` —— 完整路径 (string)
- `directory` —— 所在目录, 别名 `folder` / `path` (string)
- `extension` —— 扩展名, 不含点 (string, 派生)

**派生与上下文**

- `index` —— 在当前列表中的序号, 从 0 起 (int, 上下文)
- `missing` —— 文件当前是否存在 (bool, 派生)

属性名不得与保留字冲突(注册表构建时检查); 引用未知属性是解析期错误, 见 §8。

## 5. 类型系统与运算

- **类型**: `string` / `int` / `bool`。字面量类型明确, 属性类型由注册表静态给定。
- **静态检查**(解析期): 未知属性、未知原语、类型不匹配、括号不匹配 → 直接报错, 带 `行:列`。
- **运算约束**:
  - 算术 `+ - * / %`: 仅 `int`。
  - 比较 `== != < <= > >=`: 同类型; `int` 可与数字字面量比较。
  - 逻辑 `and or not`: 仅 `bool`。
  - 字符串函数: 见 §6。
- **两套字符串序**(职责分离, 关键):
  - **排序器**(`sort`/`group` 的键序): 统一 `QCollator`, 语言感知、忽略大小写。
  - **比较运算符**(表达式内 `< > <= >=`): 码点序 `QString::compare(..., CaseSensitive)`, 确定性、无歧义。
  - `==` / `!=`: 始终严格(大小写敏感)。

## 6. 原语模型与表面语法

引擎核心是**原语树**(AST): 每个"语言能力"在注册表里声明为
`{ 名称(大小写无关), 形式(结构块/修饰/中缀/前缀), 参数签名, 求值函数 }`。
块式语法只是原语的表面拼写 —— `sort { artist asc }` 解析后就是 `(sort (asc artist))`。

**结构块与修饰**

- `sort` / `group` / `bucket` —— 小节
- `asc` / `desc` —— 方向
- `nulls first` / `nulls last` —— 空值策略
- `if` / `elif` / `else` / `then` —— 分支

**逻辑与比较(中缀, 返回 bool)**

- `and` / `or` —— (bool, bool…) → bool
- `not` —— 前缀
- `==` `!=` `<` `<=` `>` `>=` —— (T, T) → bool, 要求同类型

**算术(中缀, 仅 int)**

- `+` `-` `*` `/` `%` —— (int, int) → int

**字符串与其他(前缀)**

- `contains(s, sub)` / `starts_with(s, pre)` / `ends_with(s, suf)` / `matches(s, regex)` —— 返回 bool
- `in(v, item…)` —— 值是否属于集合, 返回 bool
- `len(s)` → int
- `upper(s)` / `lower(s)` → string
- 三元 `cond ? a : b` —— (bool, T, T) → T

**扩展性**: 若将来需要另一种表面语法(如 S 表达式), 只需新增一个 reader 把新写法映射到同一棵原语树,
求值层零改动。

## 7. 空值与边界语义

- **排序**: 空值默认 `nulls last`, 可由 `nulls first` 覆盖。
- **表达式**: 任何二元运算遇 `null` → `null`; `bool` 上下文 `null` = `false`;
  仅 `x == null` / `x != null` 用于判空。
- **分组**: `group` 的键为空/缺失 → `"unknown"`。
- **分类**: `bucket` 分支按书写顺序求值, 第一个命中者胜出;
  `else` 缺省时未命中 → 固定键 `"未分类"`。

## 8. 错误模型

- **解析错误**: 未知属性 / 未知原语 / 括号不匹配 / 缺 `then`/`else` / 类型不匹配 /
  保留字冲突。错误信息含 `行:列` 与 token 上下文, UI 内联展示。
- **运行错误**(极少): 正则编译失败(`matches`)等, 归为规则级错误。
- **失败策略**: 规则整体无效 → 回退"无规则"(保持原顺序), 不崩溃、不静默错排。

## 9. 实现

```
src/core/dsl/   lexer → ast → parser → registry → evaluator
```

- **数据流**: 表达式字符串 → 词法 → 语法(构建原语树) → 注册表校验(名称/类型) → 编译成求值闭包。
  解析与校验各一次, 之后对每条记录 O(1) 求值, 不会重复解析。
- **错误可见**: 解析/校验失败时保留原状态, 错误文本(含 `行:列`)通过 `dsl_error()` 暴露给界面。
- **集成**:
  - 歌单: `PlaylistViewModel::set_sort_expression()` 接收 DSL, `dsl_source()` 返回当前规则源串。
  - 媒体库: `LibraryBrowseModel::set_dsl_grouping()` 与预设分组互斥, 设置成功后优先。
  - 列头快速排序仍走 `SortType` 枚举, 与 DSL 共享属性注册表。
- **持久化**: 保存 DSL 源字符串(可读、可迁移), 加载时解析并缓存; 失败则回退到"无规则"并提示。

## 10. 示例

**歌单排序: 艺术家(空值置底) → 年份降序 → 标题**

```
sort {
    artist asc nulls last
    year desc
    title asc
}
```

**库分类: 多级分组 + 组内排序**

```
group {
    genre asc
    album
}
sort {
    disc asc
    track asc
    title asc
}
```

**库分类: 按年代分桶(条件分类)**

```
bucket {
    if year < 1990 then "90前"
    elif year < 2010 then "90-00s"
    else "10后"
}
sort {
    album_artist asc
    album asc
    disc asc
    track asc
}
```

**流派归一化 + 逻辑运算**

```
bucket {
    if in(genre, "摇滚", "金属", "硬摇") then "摇滚"
    elif in(genre, "爵士", "蓝调") then "爵士/蓝调"
    elif matches(title, "live") then "现场"
    else "其他"
}
```

**按十年分组(表达式作分类键)**

```
bucket {
    if year > 0 then year / 10 * 10
    else "未知年代"
}
sort {
    album asc
    track asc
}
```

**三元表达式(作为键表达式的一部分)**

```
bucket {
    if duration > 0 then duration < 180 ? "短" : "长"
    else "未知"
}
```

## 11. 开放问题 / 未来工作

- `date` / `added_at` 是否进入真实日期运算(暂作字符串/上下文属性)。
- 是否提供 GUI 构建器(可视化为下拉 + 条件编辑器, 而非纯手写文本)。
- S 表达式表面语法(仅当有脚本化需求时再实现)。
