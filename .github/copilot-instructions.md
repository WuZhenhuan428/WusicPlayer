# WusicPlayer 协作约定

Qt6 / C++26 音乐播放器。GCC 16、CMake ≥3.24 + Ninja、Qt 6.11、Catch2 v3。Linux 优先, 兼顾 Windows。

完整规范见 [docs/CONTRIBUTING.md](../docs/CONTRIBUTING.md)（分层、命名、测试、提交、CI 现状）。

以下是评审会直接依据、最容易出错的部分:

## 验证命令

```bash
cmake --build --preset debug
ctest --preset debug
clang-format --dry-run --Werror <改动文件>
```

## 硬约束

- `thirdparty/*` 是 submodule: 不改、不格式化。
- 不提交他人在途改动: `git status` 里与本任务无关的修改一律不动。
- 全局 `-Werror -Wall -Wextra`: 不要引入需要关闭警告的写法。
- 新增源文件同步 `src/<layer>/CMakeLists.txt`; 新增测试同步 `test/CMakeLists.txt`。
- 分层: `view -> controller -> service -> model -> core`; `view/` 不直接碰 SQL / 文件系统。
- 提交信息中文, 说明"为什么"; 使用 AI 辅助时末尾附 `Co-authored-by`。
