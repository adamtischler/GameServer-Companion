#pragma once

#include "backend/companionapi.h"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QPointer>
#include <functional>

class ComputerManager;

// The GameServer library of one PC: its collections, and as list rows the games
// that are not ready to play yet. Installed games are in AppModel.
class CompanionLibrary : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY supportChanged)
    Q_PROPERTY(bool installAvailable READ installAvailable NOTIFY supportChanged)
    // GameServer's own start screen, which is safe to replace with a game.
    Q_PROPERTY(int homeAppId READ homeAppId NOTIFY supportChanged)
    // Whether the host has just said that no game is open behind the start screen.
    Q_PROPERTY(bool homeIdle READ homeIdle NOTIFY libraryChanged)
    Q_PROPERTY(QString runningGame READ runningGame NOTIFY libraryChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool loaded READ loaded NOTIFY libraryChanged)
    Q_PROPERTY(QString error READ error NOTIFY loadingChanged)
    Q_PROPERTY(QVariantList collections READ collections NOTIFY libraryChanged)
    Q_PROPERTY(QStringList sources READ sources NOTIFY libraryChanged)
    Q_PROPERTY(QString source MEMBER m_Source WRITE setSource NOTIFY filterChanged)
    Q_PROPERTY(QString search MEMBER m_Search WRITE setSearch NOTIFY filterChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles { IdRole = Qt::UserRole, NameRole, SourceRole, StateRole, ProgressRole, SizeRole, MessageRole };

    explicit CompanionLibrary(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    Q_INVOKABLE void initialize(ComputerManager* computerManager, const QString& hostUuid);
    // Collections and what is running. Does nothing while a request is running
    // or when the host has no library.
    Q_INVOKABLE void refresh();
    // Games that can be installed, and downloads. The host may ask Steam and
    // Microsoft for these, so call it only while they are on screen.
    Q_INVOKABLE void refreshStore();
    Q_INVOKABLE void install(const QString& gameId);
    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE int indexOfGame(const QString& gameId) const;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool available() const { return m_Support.library; }
    bool installAvailable() const { return m_Support.library && !m_InstallProviders.isEmpty(); }
    int homeAppId() const { return m_Support.homeAppId; }
    bool homeIdle() const { return m_HomeIdle && !m_LibraryLoading; }
    QString runningGame() const { return m_RunningGame; }
    bool loading() const { return m_Loading; }
    bool loaded() const { return m_Loaded; }
    QString error() const { return m_Error; }
    QVariantList collections() const { return m_Collections; }
    QStringList sources() const { return m_Sources; }
    int count() const { return m_Rows.size(); }
    void setSource(const QString& source);
    void setSearch(const QString& search);

signals:
    void supportChanged();
    void loadingChanged();
    void libraryChanged();
    void filterChanged();
    void countChanged();
    // The host answered an install request. error is empty when it was accepted.
    void installAnswered(QString name, QString state, QString message, QString error);

private:
    void updateSupport();
    void applyLibrary(const QVariantMap& library);
    void applyInstalls(const QVariantList& installs);
    void finishStore(const QString& error);
    void updateGames();
    void updateRows();
    void request(const QByteArray& verb, const QString& path, const QByteArray& json, int timeoutMs,
                 std::function<void(QByteArray, QString)> completed);

    QPointer<ComputerManager> m_ComputerManager;
    QString m_HostUuid;
    CompanionApi::Support m_Support;
    bool m_LibraryLoading = false;
    bool m_HomeIdle = false;
    QString m_RunningGame;
    QStringList m_InstallProviders;
    bool m_Loading = false;
    bool m_Loaded = false;
    QString m_Error;
    QString m_Source;
    QString m_Search;
    QStringList m_Sources;
    QVariantList m_Collections;
    QList<QVariantMap> m_Games;
    QList<QVariantMap> m_Rows;
    QVariantList m_Installable;
    QVariantList m_Installs;
    QElapsedTimer m_InstallableAge;
    QSet<QString> m_PendingInstalls;
    // Accepted by the host, which has opened the store to confirm them.
    QSet<QString> m_AskedInstalls;
};
