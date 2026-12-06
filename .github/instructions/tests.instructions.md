---
applyTo: "test/**/*.cpp,test/CMakeLists.txt"
---

测试规范见 `docs/CONTRIBUTING.md` §4。工具层面容易踩的:

- Catch2 v3；用 `wusic_add_test(<target> <src>)` 注册，默认已链接测试入口，不需要自带 `main`。
- 目录/文件名镜像被测源文件；新增测试必须同步 `test/CMakeLists.txt`。
- `CHECK(a && b)` 必须加括号，否则宏展开出错。
- 需要 `QSignalSpy` 时链接 `Qt6::Test`；链接 `wusic_view` 的测试通常要一并链接
  `wusic_service wusic_controller wusic_model`，否则缺符号。
- 只测本次新增/修复的行为；不测常量、平凡 getter、框架自身行为，不追覆盖率。
