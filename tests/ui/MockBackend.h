// cppcheck-suppress-file missingIncludeSystem
#pragma once

#include <QObject>
#include <QString>
#include <QMap>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "app/LogModel.h"
#include "app/WholeTextRendering.h"

// Lightweight Backend stand-in for headless QML/UI tests (no VPN core).
class MockBackend : public QObject {
    Q_OBJECT
    // Test-only scratch pad. QML closures cannot write into a C++ test directly,
    // and QML objects reject properties they did not declare, so a confirm
    // callback needs somewhere real to record that it ran. Used by
    // aSecondConfirmQueuesInsteadOfReplacingTheLiveOne to tell WHICH callback
    // fired, which is the whole question when two dialogs are queued.
    Q_PROPERTY(QString confirmLog MEMBER m_confirmLog)
    Q_PROPERTY(bool connected READ connected WRITE setConnected NOTIFY stateChanged)
    Q_PROPERTY(bool connecting READ connecting WRITE setConnecting NOTIFY stateChanged)
    Q_PROPERTY(bool disconnecting READ disconnecting WRITE setDisconnecting NOTIFY stateChanged)
    // NOTIFY signals mirror Backend's so bindings re-evaluate the same way here
    // (speeds/session time on tick, names on configsChanged, …).
    Q_PROPERTY(QString sessionTime READ sessionTime NOTIFY tick)
    Q_PROPERTY(QString downSpeed READ downSpeed NOTIFY tick)
    Q_PROPERTY(QString upSpeed READ upSpeed NOTIFY tick)
    Q_PROPERTY(QList<qreal> downHistory READ downHistory NOTIFY tick)
    Q_PROPERTY(QList<qreal> upHistory READ upHistory NOTIFY tick)
    Q_PROPERTY(qreal speedScale READ speedScale NOTIFY tick)
    Q_PROPERTY(QString activeConfig READ activeConfig NOTIFY configChanged)
    Q_PROPERTY(QStringList configs READ configs NOTIFY configsChanged)
    Q_PROPERTY(int activeIndex READ activeIndex NOTIFY configChanged)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
    Q_PROPERTY(QString themeMode READ themeMode WRITE setThemeMode NOTIFY settingsChanged)
    Q_PROPERTY(bool autoConnect READ autoConnect WRITE setAutoConnect NOTIFY settingsChanged)
    Q_PROPERTY(bool killSwitch READ killSwitch WRITE setKillSwitch NOTIFY settingsChanged)
    Q_PROPERTY(int stunPolicy READ stunPolicy WRITE setStunPolicy NOTIFY settingsChanged)
    Q_PROPERTY(bool dnsThroughVpn READ dnsThroughVpn WRITE setDnsThroughVpn NOTIFY settingsChanged)
    Q_PROPERTY(bool killSwitchPortsFromConfig READ killSwitchPortsFromConfig WRITE
                       setKillSwitchPortsFromConfig NOTIFY settingsChanged)
    Q_PROPERTY(QObject *logModel READ logModel CONSTANT)
    Q_PROPERTY(bool splitEnabled READ splitEnabled WRITE setSplitEnabled NOTIFY splitChanged)
    Q_PROPERTY(QString vpnMode READ vpnMode WRITE setVpnMode NOTIFY splitChanged)
    // Mirrors Backend: "selective" with no rules would route nothing through the
    // tunnel, so the Backend keeps the full tunnel and the Split page explains it.
    // Derived here the same way, so the page under test sees the real relationship
    // rather than a constant.
    Q_PROPERTY(bool selectiveModeWouldLeak READ selectiveModeWouldLeak NOTIFY splitChanged)
    // Geo routing, as Backend has it. Available here unless a test says not:
    // the page's geo rows are what the tests look at.
    Q_PROPERTY(bool geoRoutingAvailable READ geoRoutingAvailable CONSTANT)
    Q_PROPERTY(QString geoMode READ geoMode WRITE setGeoMode NOTIFY geoChanged)
    Q_PROPERTY(bool geoActive READ geoActive NOTIFY geoChanged)
    Q_PROPERTY(bool geoBusy READ geoBusy NOTIFY geoChanged)
    Q_PROPERTY(QString geoStatus READ geoStatus NOTIFY geoChanged)
    Q_PROPERTY(bool geoAutoUpdate READ geoAutoUpdate WRITE setGeoAutoUpdate NOTIFY geoChanged)
    Q_PROPERTY(QString geoSitesSource READ geoSitesSource NOTIFY geoChanged)
    Q_PROPERTY(QString geoAddressesSource READ geoAddressesSource NOTIFY geoChanged)
    Q_PROPERTY(bool geoSourcesCustomized READ geoSourcesCustomized NOTIFY geoChanged)
    Q_PROPERTY(QString activeConfigProfile MEMBER m_activeConfigProfile NOTIFY splitChanged)
    Q_PROPERTY(QStringList domains READ domains NOTIFY splitChanged)
    Q_PROPERTY(QStringList excludedRoutes READ excludedRoutes NOTIFY splitChanged)
    Q_PROPERTY(QStringList appRules READ appRules NOTIFY splitChanged)
    Q_PROPERTY(QStringList appRuleLabels READ appRuleLabels NOTIFY splitChanged)
    Q_PROPERTY(QStringList vpnOnlyApps READ vpnOnlyApps NOTIFY splitChanged)
    Q_PROPERTY(QStringList vpnOnlyAppLabels READ vpnOnlyAppLabels NOTIFY splitChanged)
    // Main's scan runs on a worker; true here unless a test is waiting on it.
    Q_PROPERTY(bool installedAppsReady MEMBER installedAppsReady NOTIFY splitChanged)
    Q_PROPERTY(bool updateErrorOpensPage MEMBER updateErrorOpensPage NOTIFY updateChanged)
    Q_PROPERTY(QStringList profiles READ profiles NOTIFY splitChanged)
    Q_PROPERTY(QString activeProfile READ activeProfile NOTIFY splitChanged)
    Q_PROPERTY(bool hotkeysSupported READ hotkeysSupported CONSTANT)
    Q_PROPERTY(bool hotkeysEnabled READ hotkeysEnabled WRITE setHotkeysEnabled NOTIFY hotkeysChanged)
    Q_PROPERTY(QString hotkeyToggle READ hotkeyToggle WRITE setHotkeyToggle NOTIFY hotkeysChanged)
    Q_PROPERTY(QString hotkeyConnect READ hotkeyConnect WRITE setHotkeyConnect NOTIFY hotkeysChanged)
    Q_PROPERTY(QString hotkeyDisconnect READ hotkeyDisconnect WRITE setHotkeyDisconnect NOTIFY hotkeysChanged)
    Q_PROPERTY(QStringList unavailableHotkeys MEMBER unavailableHotkeys NOTIFY hotkeyAvailabilityChanged)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QString coreVersion READ coreVersion CONSTANT)
    Q_PROPERTY(QString updateState READ updateState NOTIFY updateChanged)
    Q_PROPERTY(QString updateMessage READ updateMessage NOTIFY updateChanged)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY updateChanged)
    Q_PROPERTY(QString logPath READ logPath CONSTANT)
    Q_PROPERTY(bool loggingEnabled READ loggingEnabled WRITE setLoggingEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool verboseLogs READ verboseLogs WRITE setVerboseLogs NOTIFY settingsChanged)
    Q_PROPERTY(bool autoStart READ autoStart WRITE setAutoStart NOTIFY settingsChanged)
    Q_PROPERTY(bool minimizeToTray READ minimizeToTray WRITE setMinimizeToTray NOTIFY settingsChanged)
    Q_PROPERTY(bool startMinimized READ startMinimized WRITE setStartMinimized NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList pings READ pings NOTIFY pingsChanged)
    Q_PROPERTY(QString credentialStorageWarning READ credentialStorageWarning NOTIFY
                       credentialStorageChanged)

public:
    explicit MockBackend(QObject *parent = nullptr);

    bool connected() const { return m_connected; }
    void setConnected(bool v);
    bool connecting() const { return m_connecting; }
    void setConnecting(bool v);
    bool disconnecting() const { return m_disconnecting; }
    void setDisconnecting(bool v);
    QString sessionTime() const { return m_sessionTime; }
    QString downSpeed() const { return m_downSpeed; }
    QString upSpeed() const { return m_upSpeed; }
    QList<qreal> downHistory() const { return m_downHistory; }
    QList<qreal> upHistory() const { return m_upHistory; }
    qreal speedScale() const { return m_speedScale; }
    void setSpeedHistory(const QList<qreal> &down, const QList<qreal> &up, qreal scale)
    {
        m_downHistory = down;
        m_upHistory = up;
        m_speedScale = scale;
        emit tick();
    }
    QString activeConfig() const { return m_activeConfig; }
    QStringList configs() const { return m_configs; }
    void setConfigs(const QStringList &names) { m_configs = names; emit configsChanged(); }
    Q_INVOKABLE QString configPath(int index) const
    {
        return index >= 0 && index < m_configs.size()
                ? QStringLiteral("/mock/%1.toml").arg(m_configs.at(index)) : QString();
    }
    Q_INVOKABLE int configIndex(const QString &path) const
    {
        for (int i = 0; i < m_configs.size(); ++i) {
            if (configPath(i) == path)
                return i;
        }
        return -1;
    }
    int activeIndex() const { return m_activeIndex; }

    QString language() const { return m_language; }
    void setLanguage(const QString &v);
    QString themeMode() const { return m_themeMode; }
    void setThemeMode(const QString &v);
    bool autoConnect() const { return m_autoConnect; }
    void setAutoConnect(bool v);
    bool killSwitch() const { return m_killSwitch; }
    void setKillSwitch(bool v);
    bool dnsThroughVpn() const { return m_dnsThroughVpn; }
    void setDnsThroughVpn(bool v)
    {
        if (m_dnsThroughVpn == v)
            return;
        m_dnsThroughVpn = v;
        emit settingsChanged();
    }
    int stunPolicy() const { return m_stunPolicy; }
    void setStunPolicy(int v)
    {
        if (v < 0 || v > 3 || m_stunPolicy == v)
            return;
        m_stunPolicy = v;
        emit settingsChanged();
    }
    bool killSwitchPortsFromConfig() const { return m_killSwitchPortsFromConfig; }
    void setKillSwitchPortsFromConfig(bool v)
    {
        if (m_killSwitchPortsFromConfig == v)
            return;
        m_killSwitchPortsFromConfig = v;
        emit settingsChanged();
    }
    bool loggingEnabled() const { return m_loggingEnabled; }
    void setLoggingEnabled(bool v) {
        if (m_loggingEnabled == v)
            return;
        m_loggingEnabled = v;
        emit settingsChanged();
    }
    bool verboseLogs() const { return m_verboseLogs; }
    void setVerboseLogs(bool v) {
        if (m_verboseLogs == v)
            return;
        m_verboseLogs = v;
        emit settingsChanged();
    }

    QObject *logModel() { return &m_logModel; }
    bool splitEnabled() const { return m_splitEnabled; }
    void setSplitEnabled(bool v);
    QString vpnMode() const { return m_vpnMode; }
    bool selectiveModeWouldLeak() const
    {
        return m_geoMode == QLatin1String("off") && m_splitEnabled
                && m_vpnMode == QLatin1String("selective") && m_domains.isEmpty();
    }

    // Set before the page is loaded: CONSTANT on Backend.
    bool m_geoRoutingAvailableForTests = true;
    bool geoRoutingAvailable() const { return m_geoRoutingAvailableForTests; }
    QString geoMode() const { return m_geoMode; }
    void setGeoMode(const QString &v)
    {
        if (m_geoMode == v)
            return;
        m_geoMode = v;
        emit geoChanged();
        emit splitChanged();
    }
    bool geoActive() const { return m_geoActive; }
    bool geoBusy() const { return m_geoBusy; }
    QString geoStatus() const { return m_geoStatus; }
    // What a test puts on the status line.
    void setGeoState(bool active, bool busy, const QString &status)
    {
        m_geoActive = active;
        m_geoBusy = busy;
        m_geoStatus = status;
        emit geoChanged();
    }
    bool geoAutoUpdate() const { return m_geoAutoUpdate; }
    void setGeoAutoUpdate(bool v)
    {
        if (m_geoAutoUpdate == v)
            return;
        m_geoAutoUpdate = v;
        emit geoChanged();
    }
    QString geoSitesSource() const { return m_geoSitesSource; }
    QString geoAddressesSource() const { return m_geoAddressesSource; }
    bool geoSourcesCustomized() const { return m_geoSourcesCustomized; }
    Q_INVOKABLE bool setGeoSitesSource(const QString &source)
    {
        m_geoSitesSource = source;
        m_geoSourcesCustomized = true;
        emit geoChanged();
        return true;
    }
    Q_INVOKABLE bool setGeoAddressesSource(const QString &source)
    {
        m_geoAddressesSource = source;
        m_geoSourcesCustomized = true;
        emit geoChanged();
        return true;
    }
    Q_INVOKABLE void resetGeoSources()
    {
        m_geoSourcesCustomized = false;
        emit geoChanged();
    }
    Q_INVOKABLE void updateGeoLists() { ++m_geoUpdates; }
    int m_geoUpdates = 0; // how many times the page asked for an update
    void setVpnMode(const QString &v);
    QStringList domains() const { return m_domains; }
    void setDomains(const QStringList &d) { m_domains = d; emit splitChanged(); }
    QStringList excludedRoutes() const { return m_excludedRoutes; }
    void setExcludedRoutes(const QStringList &r) { m_excludedRoutes = r; emit splitChanged(); }
    QStringList appRules() const { return m_appRules; }
    void setAppRules(const QStringList &rules, const QStringList &labels)
    {
        m_appRules = rules;
        m_appRuleLabels = labels;
        emit splitChanged();
    }
    // Deliberately NOT the file names of the rules: the page is supposed to show
    // what the picker called the program, and a mock that echoed the path would
    // let a page that ignores these labels render identically.
    QStringList appRuleLabels() const { return m_appRuleLabels; }
    QStringList vpnOnlyApps() const { return m_vpnOnlyApps; }
    QStringList vpnOnlyAppLabels() const { return m_vpnOnlyAppLabels; }
    void setVpnOnlyApps(const QStringList &rules, const QStringList &labels)
    {
        m_vpnOnlyApps = rules;
        m_vpnOnlyAppLabels = labels;
        emit splitChanged();
    }
    QStringList profiles() const { return m_profiles; }
    void setProfiles(const QStringList &p) { m_profiles = p; emit splitChanged(); }
    QString activeProfile() const { return m_activeProfile; }

    bool hotkeysSupported() const { return m_hotkeysSupported; }
    bool hotkeysEnabled() const { return m_hotkeysEnabled; }
    void setHotkeysEnabled(bool v);
    QString hotkeyToggle() const { return m_hotkeyToggle; }
    QString hotkeyConnect() const { return m_hotkeyConnect; }
    QString hotkeyDisconnect() const { return m_hotkeyDisconnect; }
    void setHotkeyToggle(const QString &v);
    void setHotkeyConnect(const QString &v);
    void setHotkeyDisconnect(const QString &v);
    // Backend maps a key's physical position to its Latin letter; nothing to map
    // headlessly, so report "not a letter key" like the real one does.
    Q_INVOKABLE QString physicalLetterForKey(quint32, quint32) const { return QString(); }
    Q_INVOKABLE void suspendHotkeys(bool suspend) { hotkeySuspensions += suspend ? 1 : -1; }
    int hotkeySuspensions = 0;
    QStringList unavailableHotkeys;

    // Empty = the OS keychain works, which is the normal desktop case.
    QString credentialStorageWarning() const { return m_credentialStorageWarning; }

    QString appVersion() const { return QStringLiteral("1.0.0-test"); }
    QString coreVersion() const { return QStringLiteral("test-core"); }
    QString updateState() const { return m_updateState; }
    QString updateMessage() const { return m_updateMessage; }
    void setUpdate(const QString &state, const QString &message)
    {
        m_updateState = state;
        m_updateMessage = message;
        emit updateChanged();
    }
    int updateChecks = 0;
    int updateOffersTaken = 0;
    int routeRestores = 0;
    QString latestVersion() const { return QString(); }
    QString logPath() const;
    bool autoStart() const { return m_autoStart; }
    void setAutoStart(bool v);
    bool minimizeToTray() const { return m_minimizeToTray; }
    void setMinimizeToTray(bool v);
    bool startMinimized() const { return m_startMinimized; }
    void setStartMinimized(bool v);
    QVariantList pings() const { return m_pings; }

    int toggleCount() const { return m_toggleCount; }

    Q_INVOKABLE QString readBundledText(const QUrl &url) const;
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void connectVpn() { m_connecting = true; emit stateChanged(); }
    Q_INVOKABLE void disconnectVpn() { m_connected = false; emit stateChanged(); }
    Q_INVOKABLE void selectConfig(int index);
    Q_INVOKABLE void removeConfig(int index);
    Q_INVOKABLE void moveConfig(int from, int to); // manual reorder (drag in the list)
    Q_INVOKABLE bool importDeepLink(const QString &link);
    Q_INVOKABLE bool confirmDeepLinkImport(const QString &link, bool replaceExisting = false);
    Q_INVOKABLE bool importFile(const QString &path);
    Q_INVOKABLE bool createConfig(const QVariantMap &fields);
    int createConfigCalls = 0;
    QVariantMap lastCreateConfig;
    Q_INVOKABLE QVariantMap configFields(int index) const;
    // Subscriptions: which config paths update from one, and what the window asked for.
    QStringList subscriptionPaths;
    QStringList begunSubscriptions;
    QStringList fetchedSubscriptions;
    QStringList canceledSubscriptions;
    QStringList refreshedSubscriptions;
    QStringList detachedSubscriptions;
    QList<QPair<QString, bool>> hostnameAnswers;
    QString configOpenInEditor;
    Q_INVOKABLE bool hasSubscription(const QString &path) const { return subscriptionPaths.contains(path); }
    Q_INVOKABLE bool beginSubscriptionImport(const QString &url) { begunSubscriptions.append(url); return true; }
    Q_INVOKABLE bool fetchSubscriptionForImport(const QString &token) { fetchedSubscriptions.append(token); return true; }
    Q_INVOKABLE void cancelSubscriptionImport(const QString &token) { canceledSubscriptions.append(token); }
    Q_INVOKABLE bool refreshSubscription(const QString &path) { refreshedSubscriptions.append(path); return true; }
    Q_INVOKABLE bool detachSubscription(const QString &path)
    {
        detachedSubscriptions.append(path);
        subscriptionPaths.removeAll(path);
        return true;
    }
    Q_INVOKABLE bool answerHostnameChange(const QString &path, bool accept)
    {
        hostnameAnswers.append({path, accept});
        return true;
    }
    Q_INVOKABLE void setConfigOpenInEditor(const QString &path) { configOpenInEditor = path; }
    // Set, the editor is told the config's password could not be read (see Backend::configFields).
    QString configSecretError;
    // Set, the link and the export fail as the real ones do: with nothing to show for
    // it, the reason being the backend's to give (errorOccurred).
    bool linkFails = false;
    bool exportFails = false;
    Q_INVOKABLE QString configDeepLink(int index)
    {
        lastDeepLinkRow = index;
        return linkFails ? QString() : QStringLiteral("tt://?mock");
    }
    Q_INVOKABLE bool exportConfigToml(int index, const QString &)
    {
        lastExportRow = index;
        return !exportFails;
    }
    // The page's Show QR code: what Backend::configQrCode answers, set by a test.
    Q_INVOKABLE QVariantMap configQrCode(int index) const
    {
        lastQrRow = index;
        return qrCode;
    }
    QVariantMap qrCode{{QStringLiteral("size"), 21}, {QStringLiteral("modules"), QString(21 * 21, QLatin1Char('1'))}};
    int lastDeepLinkRow = -1;
    int lastExportRow = -1;
    mutable int lastQrRow = -1;
    Q_INVOKABLE void clearLogs() { m_logModel.clear(); }
    void appendLog(const QString &msg) { m_logModel.append(QStringLiteral("12:00:01"), QStringLiteral("INFO"), msg); }
    Q_INVOKABLE void openLogFolder() {}
    bool installedAppsReady = true;
    bool updateErrorOpensPage = false;
    // Read once, when a page loads: a test that needs a path of its own sets it first.
    QString logPathOverride;
    Q_INVOKABLE QString logText() const { return m_logModel.toPlainText(); }
    // The real thing, not a stand-in: what it does is what the Logs page tests check.
    Q_INVOKABLE void renderWholeText(QObject *textEdit) const { freetunnel::renderWholeText(textEdit); }
    Q_INVOKABLE void copyToClipboard(const QString &) const {}
    // What a certificate pick reads. Empty by default, which is what the real one
    // returns for a file it refuses.
    QString textFileContent;
    int textFileReads = 0;
    Q_INVOKABLE QString readTextFile(const QString &)
    {
        ++textFileReads;
        return textFileContent;
    }
    Q_INVOKABLE bool addDomain(const QString &) { return false; }
    Q_INVOKABLE void removeDomain(int) {}
    Q_INVOKABLE void clearDomains() {}
    Q_INVOKABLE bool addExcludedRoute(const QString &) { return false; }
    Q_INVOKABLE void removeExcludedRoute(int) {}
    Q_INVOKABLE void clearExcludedRoutes() {}
    Q_INVOKABLE bool addAppRule(const QString &) { return false; }
    Q_INVOKABLE bool addApplicationFromPath(const QString &) { return false; }
    // What the page and the picker asked for, so a test can tell which list a
    // pick went to.
    Q_INVOKABLE bool addVpnOnlyApp(const QString &rule)
    {
        m_vpnOnlyAdded << rule;
        return true;
    }
    Q_INVOKABLE bool addVpnOnlyAppFromPath(const QString &path)
    {
        m_vpnOnlyAdded << path;
        return true;
    }
    Q_INVOKABLE void removeVpnOnlyApp(int index) { m_vpnOnlyRemoved << index; }
    // Open unless a test folds one: most tests type into, or click on, what is
    // under the headings.
    Q_INVOKABLE bool splitSectionOpen(const QString &section) const
    {
        return m_splitOpen.value(section, true);
    }
    Q_INVOKABLE void setSplitSectionOpen(const QString &section, bool open) { m_splitOpen[section] = open; }
    QMap<QString, bool> m_splitOpen;
    Q_INVOKABLE void clearVpnOnlyApps() { ++m_vpnOnlyCleared; }
    QStringList m_vpnOnlyAdded;
    QList<int> m_vpnOnlyRemoved;
    int m_vpnOnlyCleared = 0;
    // Two rows so the picker renders with content, one of them a long path,
    // which is what the left elide in the delegate is for.
    Q_INVOKABLE QVariantList installedApplications() {
        QVariantList out;
        if (!installedAppsReady)
            return out; // as Backend's, until its scan is in
        QVariantMap a; a["name"] = QStringLiteral("Firefox"); a["path"] = QStringLiteral("/usr/bin/firefox");
        QVariantMap b; b["name"] = QStringLiteral("Some App");
        b["path"] = QStringLiteral("/usr/lib/some/very/long/path/to/a/program");
        out << a << b;
        return out;
    }
    Q_INVOKABLE QVariantList matchingApplications(const QString &query, int limit = 24) {
        QVariantList out;
        for (const QVariant &entry : installedApplications()) {
            const QVariantMap row = entry.toMap();
            if (row.value(QStringLiteral("name")).toString().contains(query, Qt::CaseInsensitive)
                || row.value(QStringLiteral("path")).toString().contains(query, Qt::CaseInsensitive))
                out << row;
            if (out.size() >= limit) break;
        }
        return out;
    }
    Q_INVOKABLE void removeAppRule(int) {}
    Q_INVOKABLE void clearAppRules() {}
    Q_INVOKABLE void restoreDefaultExcludedRoutes() { ++routeRestores; }
    Q_INVOKABLE void addRecommendedRussia() {}
    // These two are real, unlike their neighbours: the page has to show that
    // applications belong to the profile, and a stub that stores nothing can
    // never switch a list it does not keep.
    Q_INVOKABLE void selectProfile(const QString &name) {
        if (!m_profiles.contains(name) || m_activeProfile == name)
            return;
        m_profileApps.insert(m_activeProfile, m_appRules);
        m_profileAppLabels.insert(m_activeProfile, m_appRuleLabels);
        m_activeProfile = name;
        m_appRules = m_profileApps.value(name);
        m_appRuleLabels = m_profileAppLabels.value(name);
        emit splitChanged();
    }
    Q_INVOKABLE void addProfile(const QString &name) {
        if (name.isEmpty() || m_profiles.contains(name))
            return;
        m_profiles << name;
        m_profileApps.insert(name, {});
        m_profileAppLabels.insert(name, {});
        emit splitChanged();
    }
    Q_INVOKABLE void removeProfile(const QString &) {}
    Q_INVOKABLE void checkForUpdates() { ++updateChecks; }
    Q_INVOKABLE void downloadUpdate() {}
    Q_INVOKABLE void openLatestRelease() { ++updateOffersTaken; }
    Q_INVOKABLE void openUrl(const QString &) {}
    Q_INVOKABLE void startWindowDrag(QObject *) { ++windowDrags; }
    int windowDrags = 0;
    Q_INVOKABLE void pingConfigs() {}
    Q_INVOKABLE bool importFromClipboard() { ++clipboardImports; return false; }
    int clipboardImports = 0;
    Q_INVOKABLE void prepareQuit()
    {
        m_shutdownPrepared = true;
        emit aboutToShutdown();
    }
    Q_INVOKABLE void quitApplication() { prepareQuit(); }
    // Main.qml's onClosing asks this before treating a close as a real quit.
    Q_INVOKABLE bool applicationClosingDown() const { return m_shutdownPrepared || m_exiting; }
    // For a test that quits and has others to run after it in the same process.
    void resetShutdown() { m_shutdownPrepared = false; m_exiting = false; }
    // The application is on its way out without anyone having said so to the window:
    // QCoreApplication::closingDown() is true, and aboutToShutdown never came.
    void setExitingSilently(bool exiting) { m_exiting = exiting; }

signals:
    void stateChanged();
    void tick();
    void configChanged();
    void configsChanged();
    void settingsChanged();
    void splitChanged();
    void geoChanged();
    void hotkeysChanged();
    void hotkeyAvailabilityChanged();
    void updateChanged();
    void pingsChanged();
    void languageChanged(const QString &lang);
    void credentialStorageChanged();
    void errorOccurred(const QString &msg);
    void deepLinkImportConfirmationRequired(const QString &message, const QString &link,
                                            const QString &existingName);
    void deepLinkDisconnectConfirmationRequired();
    void subscriptionConsentRequired(const QString &token, const QVariantMap &details);
    void subscriptionHostnameChanged(const QString &path, const QString &oldHostname, const QString &newHostname);
    void configImported(const QString &name); // a config was added via file/clipboard/deep-link
    void aboutToShutdown();
    void instanceNameHandedOver();

private:
    bool m_connected = false;
    bool m_connecting = false;
    bool m_disconnecting = false;
    QString m_confirmLog;
    // The hours are two digits, as Backend::sessionTime writes them.
    QString m_sessionTime = QStringLiteral("00:00:01");
    QString m_downSpeed = QStringLiteral("1.2");
    QString m_upSpeed = QStringLiteral("0.4");
    QList<qreal> m_downHistory;
    QList<qreal> m_upHistory;
    qreal m_speedScale = 64000;
    QString m_activeConfig = QStringLiteral("Test Config");
    QStringList m_configs = {QStringLiteral("Test Config"), QStringLiteral("Backup")};
    int m_activeIndex = 0;
    QString m_language = QStringLiteral("en");
    QString m_themeMode = QStringLiteral("dark");
    bool m_autoConnect = false;
    bool m_killSwitch = false;
    bool m_killSwitchPortsFromConfig = false;
    int m_stunPolicy = 0;
    bool m_dnsThroughVpn = false;
    bool m_loggingEnabled = true;
    QString m_activeConfigProfile = QStringLiteral("Default");
    QString m_updateState;
    QString m_updateMessage;
    bool m_verboseLogs = false;
    LogModel m_logModel;
    bool m_splitEnabled = false;
    QString m_vpnMode = QStringLiteral("general");
    QString m_geoMode = QStringLiteral("off");
    bool m_geoActive = false;
    bool m_geoBusy = false;
    QString m_geoStatus;
    bool m_geoAutoUpdate = true;
    QString m_geoSitesSource = QStringLiteral("https://example.com/ru-blocked.txt");
    QString m_geoAddressesSource = QStringLiteral("https://example.com/geoip.dat#ru-blocked");
    bool m_geoSourcesCustomized = false;
    QStringList m_domains;
    QStringList m_excludedRoutes = {QStringLiteral("10.0.0.0/8")};
    // One bare name and one long path, so the page is rendered with both
    // shapes a rule can take — the path is what exercises the left elide.
    QStringList m_appRules = {QStringLiteral("firefox"),
                              QStringLiteral("/usr/lib/some/very/long/path/to/a/program")};
    QStringList m_appRuleLabels = {QStringLiteral("Firefox Web Browser"),
                                   QStringLiteral("Some App")};
    QStringList m_vpnOnlyApps;
    QStringList m_vpnOnlyAppLabels;
    QStringList m_profiles = {QStringLiteral("Default")};
    QString m_activeProfile = QStringLiteral("Default");
    QMap<QString, QStringList> m_profileApps;
    QMap<QString, QStringList> m_profileAppLabels;
    bool m_hotkeysSupported = true;
    bool m_hotkeysEnabled = true;
    QString m_hotkeyToggle = QStringLiteral("Ctrl+Alt+T");
    QString m_hotkeyConnect;
    QString m_hotkeyDisconnect;
    bool m_autoStart = false;
    bool m_minimizeToTray = false;
    bool m_startMinimized = false;
    QVariantList m_pings = {QStringLiteral("42 ms"), QStringLiteral("—")};
    QString m_credentialStorageWarning;
    bool m_shutdownPrepared = false;
    bool m_exiting = false;
    int m_toggleCount = 0;
};
