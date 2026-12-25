#pragma once

#include "backend/companionapi.h"

#include <QAbstractListModel>
#include <QPointer>
#include <functional>

class ComputerManager;

// The GameServer library of one PC: its collections, and as list rows the games
// that are not ready to play yet. Installed games stay in AppModel.
class CompanionLibrary : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY supportChanged)
    Q_PROPERTY(bool installAvailable READ installAvailable NOTIFY supportChanged)
    // GameServer's own start screen, which is safe to replace with a game.
    Q_PROPERTY(int homeAppId READ homeAppId NOTIFY supportChanged)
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
    // Does nothing while a request is running or when the host has no library.
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void install(const QString& gameId);
    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE int indexOfGame(const QString& gameId) const;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool available() const { return m_Support.library; }
    bool installAvailable() const { return m_Support.install; }
    int homeAppId() const { return m_Support.home ? m_Support.homeAppId : 0; }
    bool loading() const { return m_Loading; }
    bool loaded() const { return m_Loaded; }
    QString error() const { return m_Error; }
    QVariantList collections() const { return m_Collections; }
    QStringList sources() const { return m_Sources; }
    int count() const { return m_Rows.size(); }
    void setSource(const QString& source);
    void setSearch(const QString& search);

    // The parsed response of a finished request. Public for tests.
    void applyLibrary(const QVariantMap& library);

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
    void updateRows();
    void request(const QByteArray& verb, const QString& path, const QByteArray& json,
                 std::function<void(QByteArray, QString)> completed);

    QPointer<ComputerManager> m_ComputerManager;
    QString m_HostUuid;
    CompanionApi::Support m_Support;
    bool m_Loading = false;
    bool m_Loaded = false;
    QString m_Error;
    QString m_Source;
    QString m_Search;
    QStringList m_Sources;
    QVariantList m_Collections;
    QList<QVariantMap> m_Games;
    QList<QVariantMap> m_Rows;
    QSet<QString> m_PendingInstalls;
};
