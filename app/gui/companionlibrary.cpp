#include "companionlibrary.h"
#include "backend/computermanager.h"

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
                  QByteArray verb, QString path, QByteArray json)
        : m_Address(address), m_Port(port), m_Certificate(certificate),
          m_Verb(verb), m_Path(path), m_Json(json) {}

    void run() override
    {
        QByteArray body;
        QString error;
        try {
            NvHTTP http(m_Address, m_Port, m_Certificate, true);
            body = http.companionRequest(m_Verb, m_Path, m_Json, 15000);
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
};

// Things that are happening or need the user come first.
int stateOrder(const QString& state)
{
    if (state == "needs-attention") return 0;
    if (state == "downloading") return 1;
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

void CompanionLibrary::request(const QByteArray& verb, const QString& path, const QByteArray& json,
                               std::function<void(QByteArray, QString)> completed)
{
    const auto computers = m_ComputerManager ? m_ComputerManager->getComputers() : QVector<NvComputer*>();
    for (auto* computer : computers) {
        QReadLocker lock(&computer->lock);
        if (computer->uuid != m_HostUuid) continue;
        auto* task = new CompanionTask(computer->activeAddress, computer->activeHttpsPort,
                                       computer->serverCert, verb, path, json);
        connect(task, &CompanionTask::completed, this, completed);
        QThreadPool::globalInstance()->start(task);
        return;
    }
    completed({}, tr("This PC is no longer available."));
}

void CompanionLibrary::refresh()
{
    if (m_Loading || !m_Support.library) return;
    m_Loading = true;
    emit loadingChanged();
    request("GET", CompanionApi::LibraryPath, {}, [this](const QByteArray& body, const QString& requestError) {
        QString error = requestError;
        if (error.isEmpty()) {
            try {
                applyLibrary(CompanionApi::parseLibrary(body));
            } catch (const std::exception& e) {
                error = QString::fromUtf8(e.what());
            }
        }
        m_Loading = false;
        m_Error = error;
        emit loadingChanged();
    });
}

void CompanionLibrary::install(const QString& gameId)
{
    if (!m_Support.install || m_PendingInstalls.contains(gameId)) return;
    const auto game = std::find_if(m_Games.cbegin(), m_Games.cend(),
                                   [&](const QVariantMap& map) { return map.value("id") == gameId; });
    if (game == m_Games.cend()) return;
    const auto name = game->value("name").toString();
    m_PendingInstalls.insert(gameId);
    updateRows();
    request("POST", CompanionApi::InstallPath, CompanionApi::installRequest(gameId),
            [this, gameId, name](const QByteArray& body, const QString& error) {
        m_PendingInstalls.remove(gameId);
        const auto answer = QJsonDocument::fromJson(body).object();
        const auto state = answer.value("state").toString();
        const auto message = CompanionApi::displayText(answer.value("message"));
        if (error.isEmpty() && !state.isEmpty()) {
            for (auto& map : m_Games) {
                if (map.value("id") != gameId) continue;
                map["state"] = state;
                map["message"] = message;
            }
        }
        updateRows();
        emit installAnswered(name, state, message, error);
        refresh();
    });
}

void CompanionLibrary::applyLibrary(const QVariantMap& library)
{
    m_Games.clear();
    m_Sources.clear();
    const auto games = library.value("games").toList();
    for (const auto& value : games) {
        const auto game = value.toMap();
        const auto state = game.value("state").toString();
        // Unavailable games cannot be acted on, and installed ones are playable.
        if (state == "installed" || state == "unavailable") continue;
        m_Games.append(game);
        const auto source = game.value("source").toString();
        if (!source.isEmpty() && !m_Sources.contains(source)) m_Sources.append(source);
    }
    m_Sources.sort();
    std::stable_sort(m_Games.begin(), m_Games.end(), [](const QVariantMap& a, const QVariantMap& b) {
        const int left = stateOrder(a.value("state").toString()), right = stateOrder(b.value("state").toString());
        if (left != right) return left < right;
        return a.value("name").toString().compare(b.value("name").toString(), Qt::CaseInsensitive) < 0;
    });
    m_Collections = library.value("collections").toList();
    if (!m_Source.isEmpty() && !m_Sources.contains(m_Source)) {
        m_Source.clear();
        emit filterChanged();
    }
    m_Loaded = true;
    updateRows();
    emit libraryChanged();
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
