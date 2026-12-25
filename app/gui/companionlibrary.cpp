#include "companionlibrary.h"
#include "backend/computermanager.h"

#include <QDebug>
#include <QRunnable>
#include <QThreadPool>
#include <algorithm>
#include <functional>

namespace {
// Holds a snapshot of the connection, never the computer, which the user can
// delete while a request is running.
class CompanionTask : public QObject, public QRunnable
{
    Q_OBJECT
public:
    CompanionTask(NvAddress address, uint16_t port, QSslCertificate certificate,
                  QByteArray verb, QString path, QByteArray json, int timeoutMs)
        : m_Address(address), m_Port(port), m_Certificate(certificate),
          m_Verb(verb), m_Path(path), m_Json(json), m_TimeoutMs(timeoutMs) {}

    void run() override
    {
        QByteArray body;
        QString error;
        try {
            NvHTTP http(m_Address, m_Port, m_Certificate, true);
            body = http.companionRequest(m_Verb, m_Path, m_Json, m_TimeoutMs);
        } catch (const std::exception& e) {
            error = QString::fromUtf8(e.what());
        }
        emit completed(body, error);
    }

signals:
    void completed(QByteArray body, QString error);

private:
    NvAddress m_Address;
    uint16_t m_Port;
    QSslCertificate m_Certificate;
    QByteArray m_Verb;
    QString m_Path;
    QByteArray m_Json;
    int m_TimeoutMs;
};

// Things that are happening or need the user come first.
int stateOrder(const QString& state)
{
    if (state == "needs-attention") return 0;
    if (state == "downloading" || state == "installing") return 1;
    if (state == "paused") return 2;
    if (state == "queued") return 3;
    return 4;
}
}

void CompanionLibrary::initialize(ComputerManager* computerManager, const QString& hostUuid)
{
    m_ComputerManager = computerManager;
    m_HostUuid = hostUuid;
    connect(computerManager, &ComputerManager::computerStateChanged, this, &CompanionLibrary::updateSupport);
    updateSupport();
}

void CompanionLibrary::updateSupport()
{
    CompanionApi::Support support;
    if (m_ComputerManager) {
        const auto computers = m_ComputerManager->getComputers();
        for (auto* computer : computers) {
            QReadLocker lock(&computer->lock);
            if (computer->uuid != m_HostUuid) continue;
            if (computer->state == NvComputer::CS_ONLINE && computer->pairState == NvComputer::PS_PAIRED)
                support = computer->companion;
            break;
        }
    }
    if (support == m_Support) return;
    const bool becameAvailable = support.library && !m_Support.library;
    m_Support = support;
    emit supportChanged();
    if (becameAvailable) refresh();
}

void CompanionLibrary::request(const QByteArray& verb, const QString& path, const QByteArray& json, int timeoutMs,
                               std::function<void(QByteArray, QString)> completed)
{
    const auto computers = m_ComputerManager ? m_ComputerManager->getComputers() : QVector<NvComputer*>();
    for (auto* computer : computers) {
        QReadLocker lock(&computer->lock);
        if (computer->uuid != m_HostUuid) continue;
        auto* task = new CompanionTask(computer->activeAddress, computer->activeHttpsPort,
                                       computer->serverCert, verb, path, json, timeoutMs);
        connect(task, &CompanionTask::completed, this, completed);
        QThreadPool::globalInstance()->start(task);
        return;
    }
    completed({}, tr("This PC is no longer available."));
}

void CompanionLibrary::refresh()
{
    if (m_LibraryLoading || !m_Support.library) return;
    m_LibraryLoading = true;
    request("GET", CompanionApi::LibraryPath, {}, 15000, [this](const QByteArray& body, const QString& requestError) {
        QString error = requestError;
        m_LibraryLoading = false;
        m_HomeIdle = false;
        if (error.isEmpty()) {
            try {
                applyLibrary(CompanionApi::parseLibrary(body));
            } catch (const std::exception& e) {
                error = QString::fromUtf8(e.what());
            }
        }
        // The page keeps what it has, and the next refresh is seconds away.
        if (!error.isEmpty()) qWarning() << "Could not refresh the GameServer library:" << error;
        emit libraryChanged();
    });
}

void CompanionLibrary::applyLibrary(const QVariantMap& library)
{
    m_Collections = library.value("collections").toList();
    m_HomeIdle = library.value("homeIdle").toBool();
    m_RunningGame = library.value("runningGame").toString();
    const auto providers = library.value("installProviders").toStringList();
    if (providers == m_InstallProviders) return;
    m_InstallProviders = providers;
    emit supportChanged();
}

void CompanionLibrary::refreshStore()
{
    if (m_Loading || !installAvailable()) return;
    m_Loading = true;
    emit loadingChanged();
    request("GET", CompanionApi::InstallsPath, {}, 15000, [this](const QByteArray& body, const QString& requestError) {
        if (!requestError.isEmpty()) return finishStore(requestError);
        try {
            applyInstalls(CompanionApi::parseInstalls(body));
        } catch (const std::exception& e) {
            return finishStore(QString::fromUtf8(e.what()));
        }
        if (m_InstallableAge.isValid() && m_InstallableAge.elapsed() < 60000) return finishStore({});
        request("GET", CompanionApi::InstallablePath, {}, 45000, [this](const QByteArray& body, const QString& requestError) {
            if (!requestError.isEmpty()) return finishStore(requestError);
            try {
                m_Installable = CompanionApi::parseInstallable(body);
            } catch (const std::exception& e) {
                return finishStore(QString::fromUtf8(e.what()));
            }
            m_InstallableAge.start();
            m_Loaded = true;
            finishStore({});
        });
    });
}

void CompanionLibrary::applyInstalls(const QVariantList& installs)
{
    QSet<QString> ids;
    for (const auto& value : installs) ids.insert(value.toMap().value("id").toString());
    for (const auto& value : std::as_const(m_Installs)) {
        if (ids.contains(value.toMap().value("id").toString())) continue;
        // It finished or was cancelled, so both lists have changed.
        m_InstallableAge.invalidate();
        refresh();
        break;
    }
    // A download the host can see no longer needs confirming.
    m_AskedInstalls.subtract(ids);
    m_Installs = installs;
}

void CompanionLibrary::finishStore(const QString& error)
{
    m_Loading = false;
    m_Error = error;
    updateGames();
    emit loadingChanged();
    emit libraryChanged();
}

void CompanionLibrary::install(const QString& gameId)
{
    if (!installAvailable() || m_PendingInstalls.contains(gameId)) return;
    const auto game = std::find_if(m_Games.cbegin(), m_Games.cend(),
                                   [&](const QVariantMap& map) { return map.value("id") == gameId; });
    if (game == m_Games.cend()) return;
    const auto name = game->value("name").toString();
    const auto json = CompanionApi::installRequest(game->value("source").toString(), game->value("providerId").toString());
    m_PendingInstalls.insert(gameId);
    updateRows();
    request("POST", CompanionApi::InstallPath, json, 15000, [this, gameId, name](const QByteArray& body, const QString& error) {
        m_PendingInstalls.remove(gameId);
        // Both stores ask on the PC where to install before they download.
        const bool confirm = QJsonDocument::fromJson(body).object().value("confirm_on_host").toBool();
        if (error.isEmpty() && confirm) m_AskedInstalls.insert(gameId);
        updateGames();
        emit installAnswered(name, confirm ? "needs-attention" : "queued", {}, error);
        refreshStore();
    });
}

void CompanionLibrary::updateGames()
{
    m_Games.clear();
    m_Sources.clear();
    QSet<QString> ids;
    const auto all = m_Installs + m_Installable;
    for (const auto& value : all) {
        auto game = value.toMap();
        const auto id = game.value("id").toString();
        if (ids.contains(id)) continue;
        ids.insert(id);
        if (m_AskedInstalls.contains(id)) game["state"] = "needs-attention";
        m_Games.append(game);
        const auto source = game.value("source").toString();
        if (!m_Sources.contains(source)) m_Sources.append(source);
    }
    m_Sources.sort();
    std::stable_sort(m_Games.begin(), m_Games.end(), [](const QVariantMap& a, const QVariantMap& b) {
        const int left = stateOrder(a.value("state").toString()), right = stateOrder(b.value("state").toString());
        if (left != right) return left < right;
        return a.value("name").toString().compare(b.value("name").toString(), Qt::CaseInsensitive) < 0;
    });
    if (!m_Source.isEmpty() && !m_Sources.contains(m_Source)) {
        m_Source.clear();
        emit filterChanged();
    }
    updateRows();
}

void CompanionLibrary::updateRows()
{
    QList<QVariantMap> rows;
    for (auto game : std::as_const(m_Games)) {
        if (!m_Source.isEmpty() && game.value("source") != m_Source) continue;
        if (!m_Search.isEmpty() && !game.value("name").toString().contains(m_Search, Qt::CaseInsensitive)) continue;
        if (m_PendingInstalls.contains(game.value("id").toString())) game["state"] = "requesting";
        rows.append(game);
    }

    // Progress arrives every few seconds. Update rows in place when the list
    // itself is unchanged so the user keeps their place in it.
    const bool sameGames = rows.size() == m_Rows.size() &&
        std::equal(rows.cbegin(), rows.cend(), m_Rows.cbegin(), [](const QVariantMap& a, const QVariantMap& b) {
            return a.value("id") == b.value("id");
        });
    if (sameGames) {
        for (int i = 0; i < rows.size(); ++i) {
            if (rows[i] == m_Rows[i]) continue;
            m_Rows[i] = rows[i];
            emit dataChanged(index(i), index(i));
        }
        return;
    }
    beginResetModel();
    m_Rows = rows;
    endResetModel();
    emit countChanged();
}

void CompanionLibrary::setSource(const QString& source)
{
    if (source == m_Source) return;
    m_Source = source;
    emit filterChanged();
    updateRows();
}

void CompanionLibrary::setSearch(const QString& search)
{
    const auto text = search.trimmed();
    if (text == m_Search) return;
    m_Search = text;
    emit filterChanged();
    updateRows();
}

QVariantMap CompanionLibrary::get(int row) const { return m_Rows.value(row); }

int CompanionLibrary::indexOfGame(const QString& gameId) const
{
    for (int i = 0; i < m_Rows.size(); ++i) if (m_Rows[i].value("id") == gameId) return i;
    return -1;
}

int CompanionLibrary::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : m_Rows.size(); }

QHash<int, QByteArray> CompanionLibrary::roleNames() const
{
    return {{IdRole, "gameId"}, {NameRole, "name"}, {SourceRole, "source"}, {StateRole, "state"},
            {ProgressRole, "progress"}, {SizeRole, "sizeBytes"}, {MessageRole, "message"}};
}

QVariant CompanionLibrary::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_Rows.size()) return {};
    const auto& game = m_Rows[index.row()];
    return role == IdRole ? game.value("id") : game.value(QString::fromUtf8(roleNames().value(role)));
}

#include "companionlibrary.moc"
