#include "app_controller.h"

#include "controller/playback_controller.h"
#include "core/config_manager/config_manager.h"
#include "core/config_manager/language_settings.h"
#include "core/logger/logger_manager.h"
#include "core/theme/theme_types.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QStandardPaths>
#include <QTranslator>
#include <qtenvironmentvariables.h>

#include "qtsingleapplication.h"

namespace
{
QString resolve_executable_dir(const char* argv0)
{
    if (argv0 == nullptr) {
        return {};
    }
    QString path = QString::fromLocal8Bit(argv0);
    if (path.isEmpty()) {
        return {};
    }
    const QString resolved = QStandardPaths::findExecutable(path);
    if (!resolved.isEmpty()) {
        path = resolved;
    }
    return QFileInfo(path).absolutePath();
}
} // namespace

int main(int argc, char* argv[])
{
#ifdef Q_OS_LINUX
    // if use wayland. use xcb plugin to enable custom title bar
    qputenv("QT_QPA_PLATFORM", "xcb");
    qputenv("QT_IM_MODULE", "fcitx");
#endif

    // Qt QStylePlugin 按约定从 <libraryPath>/styles 加载;
    // 必须在 QApplication 构造前加入搜索路径, 否则 Qt 初始化样式工厂时可能看不到手动部署的插件。
    // <app>/styles 由 windeployqt 默认布局提供, 应用目录本就在 Qt 默认 libraryPaths 中。
    const QString app_dir = resolve_executable_dir(argc > 0 ? argv[0] : nullptr);
    if (!app_dir.isEmpty()) {
        const QString plugins_dir = app_dir + QStringLiteral("/plugins");
        const QString styles_dir =
            plugins_dir + QLatin1Char('/') + QString::fromLatin1(wusic::kQtStylePluginDirName);
        QDir().mkpath(styles_dir);
        QCoreApplication::addLibraryPath(plugins_dir);
    }

    // 单实例: 第二次启动不再新建窗口, 只通知已运行实例把主窗口提到前台后退出
    QtSingleApplication a(QStringLiteral("WuZhenhuan428.WusicPlayer"), argc, argv);
    if (a.isRunning()) {
        a.sendMessage(QStringLiteral("raise"));
        return 0;
    }

    // ---- 日志系统初始化 ----
    // 必须先于任何 QObject 子类 sink(LogSinkGui)的构造调用:
    // 静态初始化期创建的文件级 logger 会在此补挂 GUI sink,避免在无 QApplication 时构造 QObject。
    auto& logger_mgr = LoggerManager::instance();
    logger_mgr.mark_app_ready();
    qInstallMessageHandler(LoggerManager::qt_bridge); // Qt 日志转发到统一管道

    QCoreApplication::setApplicationName("WusicPlayer");
    QApplication::setWindowIcon(QIcon(":icons/main.ico"));

    Player player;
    PlaybackController playback_controller(&player);
    ConfigManager& cfg_mgr  = ConfigManager::get_instance();

    // 多语言: 语言设置模块在 load_all() 前注册, 以便恢复上次选择的语言
    auto& language_settings = LanguageSettings::instance();
    cfg_mgr.register_module(&language_settings);
    cfg_mgr.load_all();

    // 按语言加载翻译(.qm 位于可执行文件旁的 translations/)
    QTranslator translator;
    const QString qm_path = QCoreApplication::applicationDirPath() +
                            QStringLiteral("/translations/wusicplayer_") +
                            language_settings.locale() + QStringLiteral(".qm");
    Logger* i18n_logger   = LoggerManager::file_logger("i18n", {"console", "gui"});
    if (translator.load(qm_path)) {
        QApplication::installTranslator(&translator);
        i18n_logger->info("translation loaded: {}", qm_path.toStdString());
    } else {
        i18n_logger->warn("translation NOT found: {}", qm_path.toStdString());
    }

    AppController app_controller(&playback_controller);
    app_controller.show_main_window();

    // 已有实例收到新实例的启动消息 → 恢复并激活主窗口
    QObject::connect(&a, &QtSingleApplication::messageReceived, &app_controller,
                     [&app_controller] { app_controller.raise_main_window(); });

    return QApplication::exec();
}
