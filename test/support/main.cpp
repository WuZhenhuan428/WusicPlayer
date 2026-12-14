#include <catch2/catch_session.hpp>

#include <QCoreApplication>

/**
 * @brief 测试统一入口:先构造 QCoreApplication(Qt 事件循环/路径), 再进入 Catch2 会话。
 *
 * 需要实际文件参与的测试(如播放列表缓存)使用 test_support::temp_path(), 写到仓库内
 * temp/ 下, 不污染用户目录; 该目录由 .gitignore 忽略。
 */
int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    return Catch::Session().run(argc, argv);
}
