#include <catch2/catch_session.hpp>

#include <QCoreApplication>

/**
 * @brief 测试统一入口:先构造 QCoreApplication(Qt 事件循环/路径), 再进入 Catch2 会话。
 *
 * QStandardPaths::AppDataLocation 以可执行文件名隔离, 因此每个测试可执行文件
 * 拥有独立的缓存目录, 不会互相污染。
 */
int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    return Catch::Session().run(argc, argv);
}
