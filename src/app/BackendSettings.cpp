// cppcheck-suppress-file missingIncludeSystem
#include "app/Backend.h"

#include <QCoreApplication>
#include <QSettings>
#include <QStandardPaths>

#include "app/PlatformAutoStart.h"

QString Backend::logPath() const {
    if (!m_settings.log_path.isEmpty())
        return m_settings.log_path;
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
            + QStringLiteral("/freetunnel.log");
}

void Backend::setLoggingEnabled(bool v) {
    if (m_settings.logging_enabled == v)
        return;
    m_settings.logging_enabled = v;
    persistSettings();
    m_client.setSessionLogging(v);
    emit settingsChanged();
}

void Backend::setVerboseLogs(bool v) {
    if (m_settings.verbose_logs == v)
        return;
    m_settings.verbose_logs = v;
    persistSettings();
    emit settingsChanged();
    // Apply the new level live over IPC — no need to drop the tunnel for a logging
    // preference. A fresh connect also picks it up via the config TOML.
    m_client.setLogLevel(v ? QStringLiteral("info") : QStringLiteral("warn"));
}

// cppcheck-suppress functionStatic
bool Backend::autoStart() const {
    return freetunnel::platformAutoStartEnabled();
}

void Backend::setAutoStart(bool v) {
    freetunnel::setPlatformAutoStart(v);
    emit settingsChanged();
}

void Backend::persistSettings() { saveAppSettings(m_settings); }

void Backend::setLanguage(const QString &v) {
    if (m_settings.language == v) return;
    m_settings.language = v; persistSettings(); emit settingsChanged(); emit languageChanged(v);
}
void Backend::setThemeMode(const QString &v) {
    if (m_settings.theme_mode == v) return;
    m_settings.theme_mode = v; persistSettings(); emit settingsChanged();
}
void Backend::setAutoConnect(bool v) {
    if (m_settings.auto_connect_on_start == v) return;
    m_settings.auto_connect_on_start = v; persistSettings(); emit settingsChanged();
}
void Backend::setMinimizeToTray(bool v) {
    if (m_settings.minimize_to_tray == v) return;
    m_settings.minimize_to_tray = v; persistSettings(); emit settingsChanged();
}
void Backend::setStartMinimized(bool v) {
    if (m_settings.start_minimized == v) return;
    m_settings.start_minimized = v; persistSettings(); emit settingsChanged();
}
void Backend::setKillSwitch(bool v) {
    if (m_settings.killswitch_enabled == v) return;
    m_settings.killswitch_enabled = v; persistSettings();
    m_client.setKillSwitch(v);
    reapplyIfConnected();
    emit settingsChanged();
}
// Travels like the kill switch, but needs no rebuilt session: the core takes it
// live, for the flows opened from then on.
void Backend::setStunPolicy(int v) {
    if (v < 0 || v > 3 || m_settings.stun_policy == v) return;
    m_settings.stun_policy = v; persistSettings();
    m_client.setStunPolicy(v);
    emit settingsChanged();
}
// As the STUN policy: taken live, by the questions asked from then on.
void Backend::setDnsThroughVpn(bool v) {
    if (m_settings.dns_through_vpn == v) return;
    m_settings.dns_through_vpn = v; persistSettings();
    m_client.setDnsThroughVpn(v);
    emit settingsChanged();
}
// Travels and applies exactly like the kill switch itself: the helper decides
// what the core gets, and the ports are fixed when the tunnel is built, so a live
// session is rebuilt with them.
void Backend::setKillSwitchPortsFromConfig(bool v) {
    if (m_settings.killswitch_ports_from_config == v) return;
    m_settings.killswitch_ports_from_config = v; persistSettings();
    m_client.setKillSwitchPortsFromConfig(v);
    reapplyIfConnected();
    emit settingsChanged();
}

// Only the three lists of the Split page: a name from QML is not a settings path.
static bool isSplitSection(const QString &section)
{
    return section == QLatin1String("rules") || section == QLatin1String("apps")
            || section == QLatin1String("vpnonly");
}

bool Backend::splitSectionOpen(const QString &section) const
{
    if (!isSplitSection(section))
        return false;
    return QSettings().value(QStringLiteral("ui/split_open/") + section, false).toBool();
}

void Backend::setSplitSectionOpen(const QString &section, bool open)
{
    if (!isSplitSection(section))
        return;
    QSettings().setValue(QStringLiteral("ui/split_open/") + section, open);
}
