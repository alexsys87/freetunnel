// cppcheck-suppress-file missingIncludeSystem
#include <QtTest>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QThread>
#include <QTemporaryFile>

#include "core/CredentialStore.h"
#include "core/ConfigToml.h"

#include <optional>

using namespace freetunnel;

namespace {

StoredSecret secret(SecretStatus status, const QString &value = QString(), bool legacy = false,
                    const QString &detail = QString())
{
    StoredSecret s;
    s.status = status;
    s.value = value;
    s.fromLegacyFile = legacy;
    s.detail = detail;
    return s;
}

StoredSecret foundAs(const QString &value) { return secret(SecretStatus::Found, value); }
StoredSecret notFound() { return secret(SecretStatus::NotFound); }
StoredSecret failed(const QString &why = QStringLiteral("could not ask")) { return secret(SecretStatus::Error, QString(), false, why); }

// FT_TEST_KEYRING for the length of a case, and as it was after: a run on a machine
// with no keyring sets it for the whole process (see CONTRIBUTING.md), so a case
// must not leave it unset for the ones after.
class KeyringEnv {
public:
    KeyringEnv() : m_wasSet(qEnvironmentVariableIsSet("FT_TEST_KEYRING")), m_before(qgetenv("FT_TEST_KEYRING")) {}
    ~KeyringEnv()
    {
        if (m_wasSet)
            qputenv("FT_TEST_KEYRING", m_before);
        else
            qunsetenv("FT_TEST_KEYRING");
    }
    KeyringEnv(const KeyringEnv &) = delete;
    KeyringEnv &operator=(const KeyringEnv &) = delete;
    static void set(const char *what) { qputenv("FT_TEST_KEYRING", what); }

private:
    bool m_wasSet;
    QByteArray m_before;
};

// Warnings the store logged, to say what they carry (and what they never do).
QStringList g_logged;
QtMessageHandler g_previousHandler = nullptr;
void collect(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (QLatin1String(context.category) == QLatin1String("freetunnel.credentialstore") && type == QtWarningMsg) {
        g_logged << message;
        return;
    }
    if (g_previousHandler)
        g_previousHandler(type, context, message);
}

} // namespace

class TestCredentialStore : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void storeLoadDelete();
    void anEntryThatIsNotThereIsNotFound();
    void theLinuxSourcesAddUp();
    void anItemSecretToolStoredThatNothingReturnedIsNotAbsent();
    void aReadFailureIsAnErrorForTheChosenEntriesOnly();
    void anErrorIsLoggedWithoutItsValue();
    void aConfigsInlinePasswordIsUsedWithoutAskingTheStore();
    void aStoredPasswordIsRead();
    void aPasswordThatCannotBeReadIsUnreadable();
    void noConnectConfigIsBuiltWhenThePasswordCannotBeRead();
    void migrateStripsPassword();
    void keepsTheEventLoopRunningWhileItWaits();
    void worksOffTheMainThread();
    void reentryDoesNotStackEventLoops();

private:
    // A config file in the app's folder with the given password inline; the entry
    // it would have in the store is forgotten when the test is done.
    QString configFile(const QString &stem, const QString &password = QString());
    static ConfigToml parsed(const QString &path);
    static QString readText(const QString &path);
    QStringList m_made;
};

void TestCredentialStore::init()
{
    // Hermetic: standard paths point away from the real user scope, and under
    // FT_ENABLE_TEST_HOOKS credentialServiceName() is unique to this process, so
    // nothing here can name — let alone overwrite — a real entry.
    QCoreApplication::setOrganizationName(QStringLiteral("FreeTunnelTest"));
    QCoreApplication::setApplicationName(QStringLiteral("CredentialStoreTest"));
    QStandardPaths::setTestModeEnabled(true);
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir credDir(dir + QStringLiteral("/credentials"));
    if (credDir.exists()) {
        for (const QFileInfo &fi : credDir.entryInfoList(QDir::Files))
            QFile::remove(fi.absoluteFilePath());
    }
}

QString TestCredentialStore::configFile(const QString &stem, const QString &password)
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(base);
    const QString path = QDir(base).filePath(
            QStringLiteral("%1-%2.toml").arg(stem).arg(QCoreApplication::applicationPid()));
    ConfigToml c;
    c.hostname = QStringLiteral("h.example");
    c.addresses = QStringLiteral("1.2.3.4:443");
    c.username = QStringLiteral("u");
    c.password = password;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return QString();
    f.write(buildConfigToml(c).toUtf8());
    f.close();
    m_made << path;
    return path;
}

QString TestCredentialStore::readText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

ConfigToml TestCredentialStore::parsed(const QString &path)
{
    return parseConfigToml(readText(path));
}

void TestCredentialStore::cleanup()
{
    CredentialStore::setCallHookForTest({});
    CredentialStore::setReadFailureForTest({});
    CredentialStore::setLookupOverrideForTest({});
    for (const QString &path : std::as_const(m_made)) {
        CredentialStore::deletePassword(CredentialStore::keyForConfigPath(path));
        QFile::remove(path);
    }
    m_made.clear();
    if (g_previousHandler) {
        qInstallMessageHandler(g_previousHandler);
        g_previousHandler = nullptr;
    }
    g_logged.clear();
}

void TestCredentialStore::storeLoadDelete()
{
    const QString key = QStringLiteral("/tmp/test-config.toml");
    QVERIFY(CredentialStore::storePassword(key, QStringLiteral("s3cret")));
    const StoredSecret stored = CredentialStore::lookup(key);
    QVERIFY2(stored.found(), "a stored entry was not found");
    QCOMPARE(stored.value, QStringLiteral("s3cret"));
    QVERIFY(!stored.fromLegacyFile);
    QCOMPARE(CredentialStore::loadPassword(key), QStringLiteral("s3cret"));
    QVERIFY(CredentialStore::deletePassword(key));
    const StoredSecret gone = CredentialStore::lookup(key);
    QVERIFY2(gone.notFound(), "a deleted entry is not 'not found'");
    QVERIFY(gone.value.isEmpty());
}

// The guard for every entry that is not there, such as a subscription address
// never stored: the real store, on each platform CI runs, says "not found" for an
// entry it holds nothing under, and not that it could not be asked. A store that
// said the second would read every such entry as a locked keyring.
void TestCredentialStore::anEntryThatIsNotThereIsNotFound()
{
    const StoredSecret none = CredentialStore::lookup(QStringLiteral("/tmp/ft-never-stored-%1.toml")
                                                              .arg(QCoreApplication::applicationPid()));
    if (none.failed() && !CredentialStore::secureStorageAvailable())
        QSKIP("there is no credential store on this machine to ask");
    QVERIFY2(none.notFound(), qPrintable(none.detail));
    QVERIFY(none.value.isEmpty());
    QVERIFY(!none.fromLegacyFile);
}

// How the Linux sources become one answer. Pure, so it is checked here on every
// platform; the sources themselves are the rest of the file's, and the probe test's.
void TestCredentialStore::theLinuxSourcesAddUp()
{
    struct Case {
        const char *name;
        std::optional<StoredSecret> libsecret;
        std::optional<StoredSecret> tool;
        StoredSecret file;
        bool fallback;
        SecretStatus want;
        QString value;
        bool legacy;
        QString detail;
    };
    const std::optional<StoredSecret> noSource;
    const QList<Case> cases = {
        {"libsecret has it", foundAs("a"), foundAs("b"), foundAs("c"), false, SecretStatus::Found, "a", false, {}},
        {"libsecret does not, secret-tool does", notFound(), foundAs("b"), notFound(), false, SecretStatus::Found, "b", false, {}},
        {"libsecret could not look, secret-tool has it", failed("l"), foundAs("b"), notFound(), false, SecretStatus::Found, "b", false, {}},
        {"only the legacy file has it", notFound(), notFound(), foundAs("c"), false, SecretStatus::Found, "c", true, {}},
        {"only the legacy file has it, with the fallback", notFound(), notFound(), foundAs("c"), true, SecretStatus::Found, "c", false, {}},
        {"libsecret could not look, the legacy file has it", failed("l"), notFound(), foundAs("c"), false, SecretStatus::Found, "c", true, {}},
        {"libsecret could not look, nothing else has it", failed("l"), notFound(), notFound(), false, SecretStatus::Error, {}, false, "l"},
        {"libsecret could not look, secret-tool is not there", failed("l"), noSource, notFound(), false, SecretStatus::Error, {}, false, "l"},
        {"libsecret says no, secret-tool could not look", notFound(), failed("t"), notFound(), false, SecretStatus::NotFound, {}, false, {}},
        {"libsecret says no, secret-tool is not there", notFound(), noSource, notFound(), false, SecretStatus::NotFound, {}, false, {}},
        {"no libsecret, secret-tool says no", noSource, notFound(), notFound(), false, SecretStatus::NotFound, {}, false, {}},
        {"no libsecret, secret-tool could not look", noSource, failed("t"), notFound(), false, SecretStatus::Error, {}, false, "t"},
        {"no libsecret, secret-tool could not look, the legacy file has it", noSource, failed("t"), foundAs("c"), false, SecretStatus::Found, "c", true, {}},
        {"no libsecret, secret-tool has it", noSource, foundAs("b"), notFound(), false, SecretStatus::Found, "b", false, {}},
        {"nothing to ask, no fallback", noSource, noSource, notFound(), false, SecretStatus::Error, {}, false, {}},
        {"nothing to ask, the legacy file has it", noSource, noSource, foundAs("c"), false, SecretStatus::Found, "c", true, {}},
        {"nothing to ask, with the fallback", noSource, noSource, notFound(), true, SecretStatus::NotFound, {}, false, {}},
        {"nothing to ask, with the fallback, the file has it", noSource, noSource, foundAs("c"), true, SecretStatus::Found, "c", false, {}},
    };
    for (const Case &c : cases) {
        LinuxLookupSources in;
        in.libsecret = c.libsecret;
        in.secretTool = c.tool;
        in.legacyFile = c.file;
        in.insecureFallbackBuild = c.fallback;
        const StoredSecret got = combineLinuxLookup(in);
        QVERIFY2(got.status == c.want, c.name);
        QVERIFY2(got.value == c.value, c.name);
        QVERIFY2(got.fromLegacyFile == c.legacy, c.name);
        if (!c.detail.isEmpty())
            QVERIFY2(got.detail == c.detail, c.name);
    }
}

// A locked item whose prompt was dismissed is returned by neither libsecret nor
// secret-tool, and secret-tool's silence is the same as for no item. The search that
// can tell them apart says the item is there: that wins over "not found" from the
// sources that looked, and over secret-tool's own failure (a timeout while the
// prompt is up), and loses to any source that has the entry.
void TestCredentialStore::anItemSecretToolStoredThatNothingReturnedIsNotAbsent()
{
    struct Case {
        const char *name;
        std::optional<StoredSecret> libsecret;
        std::optional<StoredSecret> tool;
        std::optional<StoredSecret> items;
        StoredSecret file;
        bool fallback;
        SecretStatus want;
        QString value;
        QString detail;
    };
    const std::optional<StoredSecret> noSource;
    const QList<Case> cases = {
        {"libsecret and secret-tool say no, an item is there", notFound(), notFound(), failed("i"), notFound(), false, SecretStatus::Error, {}, "i"},
        {"secret-tool timed out, an item is there", notFound(), failed("t"), failed("i"), notFound(), false, SecretStatus::Error, {}, "i"},
        {"secret-tool is not installed, an item is there", notFound(), noSource, failed("i"), notFound(), false, SecretStatus::Error, {}, "i"},
        {"no libsecret, secret-tool says no, an item is there", noSource, notFound(), failed("i"), notFound(), false, SecretStatus::Error, {}, "i"},
        {"with the fallback, an item is there", noSource, notFound(), failed("i"), notFound(), true, SecretStatus::Error, {}, "i"},
        {"no item is there", notFound(), notFound(), notFound(), notFound(), false, SecretStatus::NotFound, {}, {}},
        {"no item is there, secret-tool failed", notFound(), failed("t"), notFound(), notFound(), false, SecretStatus::NotFound, {}, {}},
        {"the search could not be made", notFound(), notFound(), noSource, notFound(), false, SecretStatus::NotFound, {}, {}},
        {"libsecret has the entry, an item is there too", foundAs("a"), notFound(), failed("i"), notFound(), false, SecretStatus::Found, "a", {}},
        {"secret-tool has the entry, an item is there too", notFound(), foundAs("b"), failed("i"), notFound(), false, SecretStatus::Found, "b", {}},
        {"only the legacy file has it, an item is there too", notFound(), notFound(), failed("i"), foundAs("c"), false, SecretStatus::Found, "c", {}},
    };
    for (const Case &c : cases) {
        LinuxLookupSources in;
        in.libsecret = c.libsecret;
        in.secretTool = c.tool;
        in.secretToolItems = c.items;
        in.legacyFile = c.file;
        in.insecureFallbackBuild = c.fallback;
        const StoredSecret got = combineLinuxLookup(in);
        QVERIFY2(got.status == c.want, c.name);
        QVERIFY2(got.value == c.value, c.name);
        if (!c.detail.isEmpty())
            QVERIFY2(got.detail == c.detail, c.name);
    }
}

void TestCredentialStore::aReadFailureIsAnErrorForTheChosenEntriesOnly()
{
    const QString a = QStringLiteral("/tmp/ft-read-failure-a.toml");
    const QString b = QStringLiteral("/tmp/ft-read-failure-b.toml");
    QVERIFY(CredentialStore::storePassword(a, QStringLiteral("pa")));
    QVERIFY(CredentialStore::storePassword(b, QStringLiteral("pb")));

    CredentialStore::setReadFailureForTest([&a](const QString &key) { return key == a; });
    const StoredSecret failedRead = CredentialStore::lookup(a);
    QVERIFY(failedRead.failed());
    QVERIFY(!failedRead.found() && !failedRead.notFound());
    QVERIFY2(failedRead.value.isEmpty(), "an unreadable entry handed out a value");
    QVERIFY(CredentialStore::loadPassword(a).isEmpty());
    QCOMPARE(CredentialStore::lookup(b).value, QStringLiteral("pb"));

    CredentialStore::setReadFailureForTest({});
    QCOMPARE(CredentialStore::lookup(a).value, QStringLiteral("pa")); // it was never touched

    CredentialStore::deletePassword(a);
    CredentialStore::deletePassword(b);
}

// What the log says about an entry that could not be read: which kind and whose,
// and why. Never what it holds.
void TestCredentialStore::anErrorIsLoggedWithoutItsValue()
{
    const QString secretValue = QStringLiteral("hunter2-do-not-log");
    const QString path = QStringLiteral("/home/someone/configs/office.toml");
    const QString passwordEntry = CredentialStore::keyForConfigPath(path);
    const QString subscriptionEntry = CredentialStore::keyForSubscription(QStringLiteral("source-1"));
    QVERIFY(CredentialStore::storePassword(passwordEntry, secretValue));

    g_previousHandler = qInstallMessageHandler(collect);
    CredentialStore::setReadFailureForTest([](const QString &) { return true; });
    QVERIFY(CredentialStore::lookup(passwordEntry).failed());
    QVERIFY(CredentialStore::lookup(subscriptionEntry).failed());
    QVERIFY(CredentialStore::lookup(CredentialStore::keyForInstanceToken()).failed());
    const QStringList logged = g_logged;
    CredentialStore::setReadFailureForTest({});
    qInstallMessageHandler(g_previousHandler);
    g_previousHandler = nullptr;

    QCOMPARE(logged.size(), 3);
    QVERIFY2(logged.at(0).contains(QStringLiteral("password of office.toml")), qPrintable(logged.at(0)));
    QVERIFY2(logged.at(1).contains(QStringLiteral("subscription address")), qPrintable(logged.at(1)));
    QVERIFY2(logged.at(2).contains(QStringLiteral("instance token")), qPrintable(logged.at(2)));
    for (const QString &line : logged) {
        QVERIFY2(!line.contains(secretValue), qPrintable(line));
        QVERIFY2(!line.contains(QStringLiteral("/home/someone")), "the folder a config is in is not logged");
    }
    CredentialStore::deletePassword(passwordEntry);
}

// The file's own copy of the password is the one in use, and no store is asked
// for it: a Linux machine with no keyring keeps its configs' passwords there.
void TestCredentialStore::aConfigsInlinePasswordIsUsedWithoutAskingTheStore()
{
    const QString path = configFile(QStringLiteral("inline"), QStringLiteral("file-pw"));
    QStringList asked;
    CredentialStore::setCallHookForTest([&asked](const char *call, const QString &key) {
        if (QLatin1String(call) == QLatin1String("load"))
            asked << key;
    });
    const QString passwordEntry = CredentialStore::keyForConfigPath(path);
    // Even a store that could not be read is not asked.
    CredentialStore::setReadFailureForTest([&](const QString &key) { return key == passwordEntry; });

    const ConfigSecrets secrets = readConfigSecrets(path, parsed(path));
    QVERIFY(!secrets.unreadable);
    QCOMPARE(secrets.password, QStringLiteral("file-pw"));
    QVERIFY2(asked.isEmpty(), qPrintable(asked.join(QLatin1Char(' '))));
}

void TestCredentialStore::aStoredPasswordIsRead()
{
    const QString path = configFile(QStringLiteral("stored"));
    QVERIFY(CredentialStore::storePassword(CredentialStore::keyForConfigPath(path), QStringLiteral("store-pw")));
    const ConfigSecrets secrets = readConfigSecrets(path, parsed(path));
    QVERIFY(!secrets.unreadable);
    QCOMPARE(secrets.password, QStringLiteral("store-pw"));

    // And a config that has none anywhere is one with none, not an unreadable one.
    const QString bare = configFile(QStringLiteral("bare"));
    const ConfigSecrets none = readConfigSecrets(bare, parsed(bare));
    if (none.unreadable && !CredentialStore::secureStorageAvailable())
        QSKIP("there is no credential store on this machine to ask");
    QVERIFY(!none.unreadable);
    QVERIFY(none.password.isEmpty());
}

// A locked keyring is not a config without a password: the two are told apart, and
// what a failed read gives is never used as the password.
void TestCredentialStore::aPasswordThatCannotBeReadIsUnreadable()
{
    const QString path = configFile(QStringLiteral("locked"));
    const QString passwordEntry = CredentialStore::keyForConfigPath(path);
    QVERIFY(CredentialStore::storePassword(passwordEntry, QStringLiteral("store-pw")));
    CredentialStore::setReadFailureForTest([&](const QString &key) { return key == passwordEntry; });

    const ConfigSecrets secrets = readConfigSecrets(path, parsed(path));
    QVERIFY(secrets.unreadable);
    QVERIFY2(secrets.password.isEmpty(), "a failed read handed out a password");
}

// A TOML without the password would only fail at the server; none is built, and
// the reason says which: the store could not be read, or the config has none.
void TestCredentialStore::noConnectConfigIsBuiltWhenThePasswordCannotBeRead()
{
    using Problem = ConnectConfig::Problem;

    const QString path = configFile(QStringLiteral("connect-pw"));
    const QString passwordEntry = CredentialStore::keyForConfigPath(path);
    QVERIFY(CredentialStore::storePassword(passwordEntry, QStringLiteral("store-pw")));
    CredentialStore::setReadFailureForTest([&](const QString &key) { return key == passwordEntry; });
    ConnectConfig built = buildConnectConfig(path);
    QVERIFY(built.problem == Problem::PasswordUnreadable);
    QVERIFY(built.toml.isEmpty());
    QVERIFY(buildConnectConfigToml(path).isEmpty());
    CredentialStore::setReadFailureForTest({});

    built = buildConnectConfig(path);
    QVERIFY(built.problem == Problem::None);
    QCOMPARE(parseConfigToml(built.toml).password, QStringLiteral("store-pw"));
    QCOMPARE(buildConnectConfigToml(path), built.toml);

    const QString bare = configFile(QStringLiteral("connect-bare"));
    built = buildConnectConfig(bare);
    if (built.problem == Problem::PasswordUnreadable && !CredentialStore::secureStorageAvailable())
        QSKIP("there is no credential store on this machine to ask");
    QVERIFY(built.problem == Problem::NoPassword);
    QVERIFY(built.toml.isEmpty());
}

void TestCredentialStore::migrateStripsPassword()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(base);
    // A plain file, not a QTemporaryFile: migrateConfigPassword() now commits by
    // renaming over the target, and on Windows that cannot replace a path a live
    // QTemporaryFile still owns. Production configs are plain files anyway.
    const QString path = QDir(base).filePath(
            QStringLiteral("migrate-%1.toml").arg(QCoreApplication::applicationPid()));
    QFile::remove(path);
    QFile tf(path);
    QVERIFY(tf.open(QIODevice::WriteOnly | QIODevice::Truncate));
    ConfigToml c;
    c.hostname = "h.example";
    c.addresses = "1.2.3.4:443";
    c.username = "u";
    c.password = "pw";
    tf.write(buildConfigToml(c).toUtf8());
    tf.close();

    QVERIFY(migrateConfigPassword(path));

    QFile rf(path);
    QVERIFY(rf.open(QIODevice::ReadOnly));
    ConfigToml out = parseConfigToml(QString::fromUtf8(rf.readAll()));
    QVERIFY(out.password.isEmpty());
    QCOMPARE(CredentialStore::loadPassword(CredentialStore::keyForConfigPath(path)),
             QStringLiteral("pw"));

    // Leave nothing behind: the credential entry is real (in the test-only
    // service) and the file is ours.
    CredentialStore::deletePassword(CredentialStore::keyForConfigPath(path));
    rf.close();
    QFile::remove(path);
}

// The OS credential store BLOCKS its caller: on macOS the request goes to
// securityd, which does not answer while the system is asking the user to
// authorize this binary. Called straight from the GUI thread that meant a frozen
// window with a spinning cursor — reported from a real session, on the edit
// form, on save, and on copying a config link.
//
// Rather than time anything (the store answers in microseconds when it is not
// asking a human, so a duration assert would prove nothing), assert the property
// that makes the freeze impossible: while the call is in flight, the calling
// thread's event loop keeps delivering. A queued call posted first is therefore
// dispatched BEFORE loadPassword() returns. A direct, blocking implementation
// cannot do that — it never reaches the event loop.
void TestCredentialStore::keepsTheEventLoopRunningWhileItWaits()
{
    const QString key = QStringLiteral("/tmp/test-responsive.toml");
    QVERIFY(CredentialStore::storePassword(key, QStringLiteral("s3cret")));

    bool painted = false;
    QMetaObject::invokeMethod(qApp, [&painted]() { painted = true; }, Qt::QueuedConnection);
    QVERIFY2(!painted, "the queued call must still be pending when the store is entered");

    QCOMPARE(CredentialStore::loadPassword(key), QStringLiteral("s3cret"));
    QVERIFY2(painted, "the UI thread was blocked for the whole credential call");

    QVERIFY(CredentialStore::deletePassword(key));
}

// ...and the same call off the main thread must still work, since that is the
// path the connect sequence takes. There is no UI to keep alive there, so it
// runs directly — the wrapper must not deadlock waiting on an event loop that
// nobody is running.
void TestCredentialStore::worksOffTheMainThread()
{
    const QString key = QStringLiteral("/tmp/test-worker.toml");
    QString loaded;
    bool stored = false;
    bool deleted = false;
    QThread *worker = QThread::create([&]() {
        stored = CredentialStore::storePassword(key, QStringLiteral("from-worker"));
        loaded = CredentialStore::loadPassword(key);
        deleted = CredentialStore::deletePassword(key);
    });
    worker->start();
    QVERIFY2(worker->wait(10000), "a credential call off the main thread hung");
    delete worker;

    QVERIFY(stored);
    QCOMPARE(loaded, QStringLiteral("from-worker"));
    QVERIFY(deleted);
}

// Keeping the UI painted means running an event loop, and an event loop can
// dispatch a queued call that asks the credential store for something else. That
// must not open a second nested loop on top of the first: nesting has to stay
// bounded no matter what the dispatched code does.
//
// Observable as: a call posted from inside the re-entrant call is NOT dispatched
// before it returns. If the inner call had spun its own loop, it would be.
void TestCredentialStore::reentryDoesNotStackEventLoops()
{
    const QString key = QStringLiteral("/tmp/test-reentry.toml");
    QVERIFY(CredentialStore::storePassword(key, QStringLiteral("s3cret")));

    bool innerDispatched = false;
    bool sawInnerDispatchedTooEarly = false;
    bool reentrantAvailable = false;
    QString reentrantResult;

    QMetaObject::invokeMethod(
            qApp,
            [&]() {
                QMetaObject::invokeMethod(
                        qApp, [&innerDispatched]() { innerDispatched = true; },
                        Qt::QueuedConnection);
                // Deliberately a DIFFERENT operation from the outer one: it
                // returns bool where the outer returns QString, so the two go
                // through separate template instantiations. A guard kept as a
                // static local would be per-instantiation and would not hold
                // here — which is the whole failure mode being pinned.
                reentrantAvailable = CredentialStore::secureStorageAvailable();
                reentrantResult = CredentialStore::loadPassword(key);
                sawInnerDispatchedTooEarly = innerDispatched;
            },
            Qt::QueuedConnection);

    QCOMPARE(CredentialStore::loadPassword(key), QStringLiteral("s3cret"));
    QCOMPARE(reentrantResult, QStringLiteral("s3cret")); // the re-entrant call still works
    QVERIFY(reentrantAvailable);
    QVERIFY2(!sawInnerDispatchedTooEarly,
             "the re-entrant call spun its own event loop — nesting is unbounded");

    QVERIFY(CredentialStore::deletePassword(key));
}

QTEST_MAIN(TestCredentialStore)
#include "test_credentialstore.moc"
