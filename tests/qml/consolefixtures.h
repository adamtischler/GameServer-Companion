#pragma once
#include <QAbstractListModel>
#include <QUrl>
#include <QTimer>
#include <QVariantMap>

// Deterministic host/app boundaries for exercising the production QML shell.
// These fixtures never perform network, power, pairing, or streaming operations.
class ConsoleSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList launchWarnings MEMBER launchWarnings CONSTANT)
public:
    using QObject::QObject;
    QStringList launchWarnings;
    bool started = false;
    bool reportSteamOverlayOff = false;
    bool reportDockAccessDenied = false;
    Q_INVOKABLE bool recoverDockVrr(QObject*) {
        if (!reportDockAccessDenied) return false;
        QTimer::singleShot(0, this, [this]() { emit dockVrrChecked("skipped usb-access-denied"); });
        return true;
    }
    Q_INVOKABLE bool initialize(QObject*) { return true; }
    Q_INVOKABLE bool checkSteamPerformanceOverlay(QObject*) {
        if (!reportSteamOverlayOff) return false;
        QTimer::singleShot(75, this, [this]() { emit steamPerformanceOverlayChecked(true); });
        return true;
    }
    Q_INVOKABLE void start() { started = true; }
signals:
    void stageStarting(const QString& stage);
    void stageFailed(const QString& stage, int errorCode, const QString& failingPorts);
    void connectionStarted();
    void displayLaunchError(const QString& text);
    void steamPerformanceOverlayChecked(bool off);
    void quitStarting();
    void sessionFinished(int portTestResult);
    void readyForDeletion();
    void dockVrrChecked(const QString& result);
};

class ConsoleHostModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QStringList hostsMissingCalibrationProtocol MEMBER hostsMissingCalibrationProtocol NOTIFY calibrationHostsChanged)
    Q_PROPERTY(QVariantList calibrationHosts MEMBER calibrationHosts NOTIFY calibrationHostsChanged)
public:
    using QAbstractListModel::QAbstractListModel;
    inline static int hostCount=2;
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : hostCount; }
    QHash<int,QByteArray> roleNames() const override {
        return {{Qt::UserRole,"name"},{Qt::UserRole+1,"online"},{Qt::UserRole+2,"paired"},
            {Qt::UserRole+3,"busy"},{Qt::UserRole+4,"wakeable"},{Qt::UserRole+5,"statusUnknown"},
            {Qt::UserRole+6,"serverSupported"},{Qt::UserRole+7,"details"},
            {Qt::UserRole+8,"hasStartScreen"},{Qt::UserRole+9,"runningApp"}};
    }
    QVariant data(const QModelIndex& index, int role) const override {
        return get(index.row()).value(QString::fromUtf8(roleNames().value(role)));
    }
    Q_INVOKABLE QVariantMap get(int row) const {
        if (row<0 || row>=hostCount) return {};
        return {{"name",row ? "Living Room PC" : "Gaming PC"},{"uuid",row ? "host-two" : "host-one"},
            {"online",row==0},{"paired",true},{"busy",false},{"wakeable",true},
            {"statusUnknown",false},{"serverSupported",true},{"details","Test host"},
            {"hasStartScreen",hasStartScreen},{"runningApp",""}};
    }
    // What Connect starts on an online PC. Empty means only the library can.
    inline static QVariantMap target;
    inline static bool hasStartScreen = false;
    inline static ConsoleSession* startSession = nullptr;
    inline static QList<int> startedRows;
    Q_INVOKABLE QVariantMap startTarget(int row) const {
        const auto host = get(row);
        return host.value("online").toBool() && host.value("paired").toBool() ? target : QVariantMap{};
    }
    Q_INVOKABLE ConsoleSession* createStartSession(int row) { startedRows.append(row); return startSession; }
    Q_INVOKABLE void initialize(QObject*) {}
    Q_INVOKABLE QString uuidAt(int row) const { return get(row).value("uuid").toString(); }
    Q_INVOKABLE int indexOfUuid(const QString& uuid) const { return uuid=="host-one" ? 0 : uuid=="host-two" ? 1 : -1; }
    QStringList hostsMissingCalibrationProtocol;
    QVariantList calibrationHosts = {QVariantMap{{"name","Gaming PC"},{"uuid","host-one"}},
                                     QVariantMap{{"name","Studio PC"},{"uuid","host-two"}}};
    Q_INVOKABLE void wakeComputer(int) {}
    Q_INVOKABLE void renameComputer(int,const QString&) {}
    Q_INVOKABLE void deleteComputer(int) {}
    Q_INVOKABLE void testConnectionForComputer(int) {}
    Q_INVOKABLE QString generatePinString() const { return "1234"; }
    Q_INVOKABLE void pairComputer(int,const QString&) {}
signals:
    void calibrationHostsChanged();
    void pairingCompleted(QVariant error);
    void connectionTestCompleted(int result, QString blockedPorts);
};

class ConsoleAppModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool includeHostActions MEMBER includeHostActions)
    Q_PROPERTY(bool appListLoading MEMBER appListLoading NOTIFY appListStateChanged)
    Q_PROPERTY(bool appListUnavailable MEMBER appListUnavailable NOTIFY appListStateChanged)
    Q_PROPERTY(bool hostSleepAvailable READ sleepAvailable CONSTANT)
public:
    using QAbstractListModel::QAbstractListModel;
    bool includeHostActions=false;
    bool appListLoading=false;
    bool appListUnavailable=false;
    QList<int> ids = {1, 2, 3, 4, 5};
    QSet<int> hiddenIds;
    ConsoleSession* launchSession = nullptr;
    QList<int> launchedAppIds;
    int runningAppId = 0;
    QHash<int, QUrl> artworkOverrides;
    bool sleepAvailable() const { return false; }
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : ids.size(); }
    QHash<int,QByteArray> roleNames() const override {
        return {{Qt::UserRole,"name"},{Qt::UserRole+1,"appid"},{Qt::UserRole+2,"boxart"},
            {Qt::UserRole+3,"running"},{Qt::UserRole+4,"hidden"},{Qt::UserRole+5,"directLaunch"}};
    }
    QVariant data(const QModelIndex& index, int role) const override {
        return get(index.row()).value(QString::fromUtf8(roleNames().value(role)));
    }
    Q_INVOKABLE QVariantMap get(int row) const {
        if (row<0 || row>=ids.size()) return {};
        const int game = ids[row] - 1;
        const QStringList names={"Forza Horizon 5","Hollow Knight","No Man’s Sky","Control","Desktop"};
        const QStringList art={"fixture-racing.svg","fixture-hollow.svg","fixture-space.svg","fixture-control.svg","no_app_image.png"};
        return {{"name", names.value(game, QString("Game %1").arg(ids[row]))}, {"appid",ids[row]},
            {"boxart",artworkOverrides.value(ids[row], QUrl("qrc:/res/"+art.value(game, "no_app_image.png")))},
            {"running",ids[row] == runningAppId},{"hidden",hiddenIds.contains(ids[row])},{"directLaunch",false}};
    }
    Q_INVOKABLE void initialize(QObject*,int,bool) {}
    Q_INVOKABLE int indexOfApp(int id) const { return ids.indexOf(id); }
    Q_INVOKABLE int getDirectLaunchAppIndex() const { return -1; }
    Q_INVOKABLE int getRunningAppId() const { return runningAppId; }
    Q_INVOKABLE QString getRunningAppName() const { return get(indexOfApp(runningAppId)).value("name").toString(); }
    Q_INVOKABLE ConsoleSession* createSessionForApp(int row) {
        if (launchSession) launchedAppIds.append(ids.at(row));
        return launchSession;
    }
    Q_INVOKABLE void requestHostSleep() {}
    Q_INVOKABLE void setAppHidden(int row,bool hidden) {
        if (row < 0 || row >= ids.size()) return;
        if (hidden) hiddenIds.insert(ids[row]); else hiddenIds.remove(ids[row]);
        emit dataChanged(index(row), index(row), {Qt::UserRole+4});
    }
    void removeApp(int id) {
        const int row = ids.indexOf(id);
        if (row < 0) return;
        beginRemoveRows({}, row, row); ids.removeAt(row); endRemoveRows();
    }
    void insertApp(int id, int row = 0) {
        beginInsertRows({}, row, row); ids.insert(row, id); endInsertRows();
    }
    void refreshArtwork(int id) {
        const int row = ids.indexOf(id);
        emit dataChanged(index(row), index(row), {Qt::UserRole+2});
        emit artworkAvailable(id, get(row).value("boxart").toUrl());
    }
    Q_INVOKABLE void setAppDirectLaunch(int,bool) {}
    int quitRequests = 0;
    Q_INVOKABLE void quitRunningApp() { ++quitRequests; }
signals:
    void appListStateChanged();
    void artworkAvailable(int appId, const QUrl& image);
    void computerLost();
    void hostSleepCompleted(QString error);
};

// The library page's view of GameServer. The real model talks to the host; this
// one is filled by tests through applyLibrary(), which has the same shape.
class ConsoleLibrary : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool available MEMBER available NOTIFY supportChanged)
    Q_PROPERTY(bool installAvailable MEMBER installAvailable NOTIFY supportChanged)
    Q_PROPERTY(int homeAppId MEMBER homeAppId NOTIFY supportChanged)
    Q_PROPERTY(bool homeIdle MEMBER homeIdle NOTIFY libraryChanged)
    Q_PROPERTY(QString runningGame MEMBER runningGame NOTIFY libraryChanged)
    Q_PROPERTY(bool loading MEMBER loading CONSTANT)
    Q_PROPERTY(bool loaded MEMBER loaded NOTIFY libraryChanged)
    Q_PROPERTY(QString error MEMBER error NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList collections MEMBER collections NOTIFY libraryChanged)
    Q_PROPERTY(QStringList sources MEMBER sources NOTIFY libraryChanged)
    Q_PROPERTY(QString source MEMBER source NOTIFY filterChanged)
    Q_PROPERTY(QString search MEMBER search NOTIFY filterChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    using QAbstractListModel::QAbstractListModel;
    bool available = false, installAvailable = false, loading = false, loaded = false, homeIdle = false;
    int homeAppId = 0, refreshes = 0;
    QString error, source, search, runningGame;
    QVariantList collections, games;
    QStringList sources, installed;
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : games.size(); }
    QHash<int,QByteArray> roleNames() const override {
        return {{Qt::UserRole,"gameId"},{Qt::UserRole+1,"name"},{Qt::UserRole+2,"source"},{Qt::UserRole+3,"state"},
            {Qt::UserRole+4,"progress"},{Qt::UserRole+5,"sizeBytes"},{Qt::UserRole+6,"message"}};
    }
    QVariant data(const QModelIndex& index, int role) const override {
        return get(index.row()).value(role == Qt::UserRole ? "id" : QString::fromUtf8(roleNames().value(role)));
    }
    Q_INVOKABLE void initialize(QObject*, const QString&) {}
    Q_INVOKABLE void refresh() { ++refreshes; }
    Q_INVOKABLE void refreshStore() {}
    Q_INVOKABLE void install(const QString& id) {
        installed.append(id);
        const int row = indexOfGame(id);
        auto game = games[row].toMap(); game["state"] = "needs-attention"; games[row] = game;
        emit dataChanged(index(row), index(row));
        emit installAnswered(game["name"].toString(), "needs-attention", "", "");
    }
    Q_INVOKABLE QVariantMap get(int row) const { return games.value(row).toMap(); }
    Q_INVOKABLE int indexOfGame(const QString& id) const {
        for (int i = 0; i < games.size(); ++i) if (games[i].toMap()["id"] == id) return i;
        return -1;
    }
    void applyLibrary(const QVariantList& newCollections, const QVariantList& newGames) {
        beginResetModel(); games = newGames; endResetModel();
        available = installAvailable = loaded = true;
        collections = newCollections; sources = QStringList{"steam", "xbox"};
        emit supportChanged(); emit libraryChanged(); emit countChanged();
    }
signals:
    void supportChanged();
    void libraryChanged();
    void filterChanged();
    void countChanged();
    void installAnswered(QString name, QString state, QString message, QString error);
};
