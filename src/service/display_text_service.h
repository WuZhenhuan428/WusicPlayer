#pragma once

#include "core/config_manager/i_configurable.h"
#include "core/types.h"

#include <QObject>
#include <QString>
#include <QStringList>

/**
 * @brief 窗口标题 / 托盘提示文本: 持有 pattern, 随切歌格式化并广播。
 *
 * 设计:
 * - pattern 来自设置面板(DisplayWidget), 由本服务校验、持久化并应用
 * - 切歌时由 PlaybackService 推送当前元数据 → 重新格式化 → 广播
 *   `sgn_display_text_changed`, 由组合根(AppController)写到窗口标题与托盘提示
 * - 尚无曲目(或格式化结果为空)时回退到程序名
 */
class DisplayTextService : public QObject, public IConfigurable
{
    Q_OBJECT
public:
    explicit DisplayTextService(QObject* parent = nullptr);

    /// 默认 pattern: `${title} - ${artist} - WusicPlayer`
    [[nodiscard]] static QString default_pattern();
    /// 程序名(所有回退路径使用)
    [[nodiscard]] static QString application_title();

    [[nodiscard]] QString pattern() const
    {
        return pattern_;
    }

    /**
     * @brief 校验并应用 pattern。
     * @return 含未知属性时返回 false 且不修改(错误可选输出)
     */
    bool set_pattern(const QString& pattern, QStringList* unknown_out = nullptr);

    /// 元数据变化(切歌): 重新格式化并广播
    void update_meta(const TrackMetaData& meta);
    /// 用最近一次元数据重新格式化(例如 pattern 更新后)
    void refresh();

    /// 设置界面的实时预览(不改变当前状态)
    [[nodiscard]] QString preview(const QString& pattern) const;
    /// 未知占位符(空 = 合法)
    [[nodiscard]] static QStringList unknown_properties(const QString& pattern);

    /// 当前应显示的文本
    [[nodiscard]] QString display_text() const
    {
        return display_text_;
    }

    // ---- IConfigurable ----
    void load_from_json(const QJsonObject& json) override;
    QJsonObject save_to_json() override;
    [[nodiscard]] QString config_sub_key() const override;

signals:
    void sgn_display_text_changed(const QString& text);
    void sgn_pattern_changed(const QString& pattern);

private:
    [[nodiscard]] static QString format(const QString& pattern, const TrackMetaData& meta);
    void recompute();

    QString pattern_;
    TrackMetaData meta_;
    bool has_meta_ = false;
    QString display_text_;
};
