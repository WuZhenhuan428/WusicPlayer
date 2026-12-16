#pragma once

#include "plugin/i_basic_plugin.h"
#include "plugin/theme/theme_palette.h"

#include <QtPlugin>

/// 外部主题插件接口。
/// 实现此接口的 QObject 子类编译为 .so/.dll, 放到应用旁的 plugins/ 下即可被加载。
///
/// 主题插件只提供纯数据描述(ThemePalette): 调色板颜色与受限尺寸参数。
/// 样式绘制由宿主的内置 WusicProxyStyle 负责, 插件不得提供 QStyle、回调或外部资源。
/// 数据在应用时被复制, 因此插件被卸载后已应用的主题样式仍然有效。
class IThemePlugin : public IBasicPlugin
{
public:
    /// 其他函数继承自IBasicPlugin
    /// 工厂方法：返回一个填充完整的 ThemePalette(缺省/非法值由宿主规整并回退默认值)
    [[nodiscard]] virtual ThemePalette create_palette() const = 0;
};

// 接口版本保持 1.0; 数据结构变更通过 kWusicThemeSchemaVersion 管理
Q_DECLARE_INTERFACE(IThemePlugin, "com.wusicplayer.IThemePlugin/1.0")
