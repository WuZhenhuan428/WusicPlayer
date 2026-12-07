# 贡献指南

> 面向所有贡献者。构建环境与依赖安装见 [BUILDING.md](BUILDING.md)，
> 架构分层与模块职责见 [ARCHITECTURE.md](ARCHITECTURE.md)。

## 1. 构建与验证

```bash
cmake --preset debug                       # 首次配置 (生成 build/debug)
cmake --build --preset debug               # 增量构建
ctest --preset debug                       # 全部测试
ctest --preset debug -R <regex>            # 按名称过滤
clang-format --dry-run --Werror <改动文件> # 格式检查
clang-tidy-22 -p build/debug <改动文件>    # 静态检查
```

- 全局编译选项为 `-Werror -Wall -Wextra`，**不要引入需要关闭警告的写法**。
- `clang-tidy` 会报 `-freflection` 未知参数，属已知噪声；`misc-const-correctness` 在既有代码中
  尚未清理，非本次改动引入的可忽略。
- 提交前，改动文件必须通过 `clang-format`。

## 2. 分层与放置

```
view -> controller -> service -> model -> core
```

- `core/` —— 无业务依赖; 不得依赖任何上层模块。
- `model/` —— 只依赖 `core`; 不得依赖 UI (QtWidgets)。
- `service/` —— 依赖 `core` / `model`; 不直接操作控件。
- `controller/` —— 依赖 `core` / `model` / `service`; 不直接碰 SQL 与文件系统。
- `view/` —— 可依赖全部; 但**不得**直接访问 SQL / 文件系统。

- 跨模块业务放 `service/`；组合根是 `src/app_controller.cpp`，UI 面板编排是 `src/panel_coordinator.cpp`。
- 新增源文件要同步 `src/<layer>/CMakeLists.txt`；新增测试要同步 `test/CMakeLists.txt`。
- 平台差异（Windows / X11 / Wayland）集中到平台层，用编译期宏隔离，调用点保持平台无关。

## 3. 命名与代码风格

- 类型 `PascalCase`；函数与变量 `snake_case`；成员变量后缀 `_`；常量 `kPascalCase`。
- 头文件用 `#pragma once`；不在头文件中使用 `using namespace`；不用裸 `new`（Qt 父子对象除外）。
- 信号/槽使用成员函数指针形式，避免字符串式 `SIGNAL/SLOT`。
- 注释只写"为什么"，用中文；不复述代码。
- 与 UI 无关的逻辑（坐标换算、解析、校验）抽成纯函数，便于单测。

## 4. 测试

- 测试框架为 Catch2 v3，每个测试文件编译为独立可执行文件。
- 在 `test/CMakeLists.txt` 中用 `wusic_add_test(<target> <src...>)` 注册，默认已链接测试入口。
- 目录与文件名镜像被测源文件，例如 `test/library/library_repo.cpp` ↔ `src/model/library/library_repo.cpp`。
- `CHECK(a && b)` 必须加括号（宏展开陷阱）。
- 需要 `QSignalSpy` 时链接 `Qt6::Test`；链接 `wusic_view` 的测试通常还要一并链接
  `wusic_service wusic_controller wusic_model`。
- 只测本次新增/修复的行为：几个会在缺少该改动时失败的用例，覆盖边界即可，不追覆盖率。

## 5. 文档

- 文档分两类：给使用者的说明 (`docs/*.md`) 与模块级设计 (`docs/design/*.md`)。
- 设计文档只写 **what 与 why**：背景与目标 → 概念与边界 → 结构/流程 → 决策与理由 →
  改动时必须满足的约束 → 已知限制。**不写**逐步骤的实施记录、大段代码与"改造方向"清单 ——
  这些属于提交历史与代码本身。
- 流程用简图表达（注册/加载/触发/失败恢复），其余用列表；避免大表格（列宽难维护、format 后 diff 噪声大）。
- **已验证与推测必须分开写**；未实机验证的显式标注。
- 不贴大段日志或代码，用 `文件:符号` 作锚点。

## 6. 提交规范

- 一次只做一件事；重构与功能改动分成不同提交。
- 不修与本任务无关的既有问题。
- **不要提交他人在途改动**：`git status` 中与本任务无关的修改一律不动。
- 不修改 `thirdparty/` 下的内容（其中包含 submodule），也不对其格式化。
- 提交信息用中文，说明"做了什么"与"为什么"；若使用 AI 辅助，末尾附
  `Co-authored-by: <工具名> <邮箱>`。

## 7. 持续集成

当前**尚未接入 CI**。原因是本项目要求 GCC 16 / Qt 6.11 / C++26 反射支持，
通用托管 runner 不满足；接入前需要一台具备该工具链的 self-hosted runner（或固定容器镜像），
并固定 `clang-format` 版本（不同版本的格式化结果不一致，否则会产生假失败）。

在 CI 就绪之前，第 1 节的四条命令就是评审时的验收标准：PR 请附上执行结果。
