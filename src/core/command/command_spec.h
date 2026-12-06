#pragma once

#include <QKeySequence>
#include <QString>

namespace wusic::commands
{

/// 命令分组: 决定快捷键面板内的段落顺序。
/// 顺序在代码里固定(等价于"配置文件的段落顺序"), 与注册顺序、容器迭代序无关。
enum class CommandGroup
{
    Playback = 0,
    Playlist,
    Library,
    Lyrics,
    Window,
    Help,
    Count,
};

/// 命令的作用域
enum class CommandScope
{
    Application, // 全局: 与具体控件无关
    Component,   // 仅在宿主控件(及其子控件)内生效
};

/// 一条可被触发行为的声明。组件通过 ICommandContributor 提供, 组合根收集。
struct CommandSpec
{
    /// 稳定标识, 形如 "<域>.<动作>" (如 "library.refresh")。写进配置文件, 不要随意改名。
    QString id;
    /// 设置面板/菜单显示文本(注册时已翻译)
    QString display_name;
    CommandGroup group = CommandGroup::Playback;
    /// 组内顺序; 建议用 10/20/30 留出空隙, 避免插入时要重排
    int order          = 0;
    QKeySequence default_key;
    CommandScope scope = CommandScope::Application;
    bool editable      = true;  // 是否允许用户改键
    bool checkable     = false; // 菜单/托盘需要勾选态
    bool in_menu       = false; // 是否需要由注册表托管 QAction
    QString icon;               // 可选: 菜单/托盘图标资源路径
};

} // namespace wusic::commands
