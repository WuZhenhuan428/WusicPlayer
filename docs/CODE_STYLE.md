# 代码规范与命名风格

> 本文件绝大部分的命名规范均可由`clang-format`与`clang-tidy`自动检查, 但是部分规则仍然需要手动调整

## 1. 命名规范

### 1.1. C++ 基本命名规范

> 主要基于 Google Code Style, 在此基础上有一定的修改

| 分类          | 规则                 | 例子                           |
| ------------- | -------------------- | ------------------------------ |
| 类型          | PascalCase           | `class MainWindow;`            |
| 函数与变量    | snake_case           | `void parse() {}`              |
| 成员变量      | snake_case + `_`后缀 | `int Type::member_`            |
| 常量          | `k` + PascalCase     | `constexpr int kMaxSize = 10;` |
| 全局变量      | `g` + PascalCase     | `static int gTimer = 0;`       |
| 命名空间      | snake_case           | `namespace wusic {}`           |
| 枚举/枚举成员 | PascalCase           | `enum class Enum { Member, }`  |
| 宏定义常量    | UPPER_CASE           | `#define MACRO 50`             |

### 2.1. Qt 相关命名规范

1. 函数: 鉴于 Qt 函数大量使用 `camelCase`, 因此在实现 Qt 类接口时, 可以按照原样, 无需额外包装, 同时可以起到区分的作用
2. 信号与槽:
   1. 信号本质上是一个空的函数声明, 因此使用 `sgn_` + snake_case 的方式命名, 注意使用陈述性的短语进行描述, 例如 `MyButton::sgn_clicked()`
   2. 槽函数: 与普通函数相同
3. Qt 控件: 鉴于需要在代码中手动排列控件, 因此控件成员按照缩写前缀 + snake_case + `_` 的方式命名, 常用缩写参考下表:
    | 前缀    | 类型                      |
    | ------- | ------------------------- |
    | `le_`   | QLineEdit                 |
    | `btn_`  | QPushButton               |
    | `lbl_`  | QLabel                    |
    | `cmb_`  | QComboBox                 |
    | `chk_`  | QCheckBox                 |
    | `rb_`   | QRadioButton              |
    | `tv_`   | QTreeView                 |
    | `lv_`   | QListView                 |
    | `tw_`   | QTableWidget              |
    | `tab_`  | QTabWidget                |
    | `sl_`   | QSlider                   |
    | `sp_`   | QSpinBox / QDoubleSpinBox |
    | `pgb_`  | QProgressBar              |
    | `grp_`  | QGroupBox                 |
    | `fr_`   | QFrame                    |
    | `act_`  | QAction                   |
    | `menu_` | QMenu                     |
    > 规则:缩写前缀只解决"局部 UI 构建代码的易读性", 不允许扩散到业务层.

## 2. 代码排版

整体按照 `LLVM` 风格排版, 有部分变动, 可参考 `.clang-format` 文件, 其余细节基本上可由 `clang-tidy` 的 `readability-*` 项检查出

下面列出部分可能需要手动调整的内容:

1. 头文件
    1. 使用 `#pragma once` 进行保护, 不使用保护宏
2. 缩进与层级
    1. 任何地方都使用花括号进行分层, 不依赖缩进
3. 结构体
    1. 就地构造结构体时优先使用语义化的聚合初始化, 并且为了实现更好的格式化, 在最后一项后也要加上逗号. 例如
        ```cpp
        Point2D<float> p = {
            .x = 1.0f,
            .y = 2.0f, // <- 注意此处的尾随逗号
        };
        ```
4. 枚举
    1. 优先使用`enum class`, 只有需要按照第三方库的惯例时才用`enum` (例如 C 库或 Qt 库)
    2. 除非明确需要定义长度与符号, 否则使用默认类型
    3. 定义枚举时在最后一个枚举成员后面加上尾随逗号, 以便于格式化, 例如
        ```cpp
        enum class MyEnum : uint8_t
        {
            First = 0,
            Second, // <- 注意此处的尾随逗号
        };
        ```
5. 注释
    1. `/**/`块注释仅限于内联注释, 此外均使用行注释
    2. `doxygen`注释优先使用`///`, 不推荐使用`/** */`, 现有的保留
    3. 结构体成员使用行尾`///<`进行简短说明
    4. doxygen注释可以使用 markdown 语法, 建议添加标签以便于 LSP 导航 (类似于`@brief`)
