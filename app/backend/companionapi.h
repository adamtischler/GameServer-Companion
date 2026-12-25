#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QXmlStreamReader>
#include <stdexcept>

// Optional GameServer extension, documented in docs/companion-api.md. Every
// wire name lives here. A host that advertises nothing is a plain Sunshine host.
namespace CompanionApi {

constexpr auto HomePath = "companion/v1/home";
constexpr auto LibraryPath = "companion/v1/library";
constexpr auto InstallPath = "companion/v1/install";
constexpr auto DevicePath = "companion/v1/device";

constexpr int MaxResponseBytes = 16 * 1024 * 1024;
constexpr int MaxGames = 20000;
constexpr int MaxNameLength = 256;

struct Support {
    bool home = false;
    bool library = false;
    bool install = false;
    bool device = false;
    int homeAppId = 0;

    bool operator==(const Support& other) const
    {
        return home == other.home && library == other.library && install == other.install &&
               device == other.device && homeAppId == other.homeAppId;
    }
    bool operator!=(const Support& other) const { return !(*this == other); }
};

inline Support fromServerInfo(const QString& xml)
{
    QString version, features, homeAppId;
    QXmlStreamReader reader(xml);
    while (!reader.atEnd()) {
        if (reader.readNext() != QXmlStreamReader::StartElement) continue;
        if (reader.name() == QLatin1String("CompanionApiVersion")) version = reader.readElementText();
        else if (reader.name() == QLatin1String("CompanionFeatures")) features = reader.readElementText();
        else if (reader.name() == QLatin1String("CompanionHomeAppId")) homeAppId = reader.readElementText();
    }
    Support support;
    if (reader.hasError() || version != QLatin1String("1")) return support;
    QSet<QString> names;
    const auto split = features.split(',');
    for (const auto& name : split) names.insert(name.trimmed());
    bool validId = false;
    const int id = homeAppId.toInt(&validId);
    // The start screen is an ordinary launchable app, so it is useless without an ID.
    support.home = names.contains("home") && validId && id > 0;
    support.homeAppId = support.home ? id : 0;
    support.library = names.contains("library");
    support.install = support.library && names.contains("install");
    support.device = names.contains("device");
    return support;
}

// Text from the host is shown to the user, so keep it to one bounded line.
inline QString displayText(const QJsonValue& value)
{
    return value.toString().simplified().left(MaxNameLength);
}

inline QStringList stringList(const QJsonValue& value)
{
    QStringList result;
    const auto array = value.toArray();
    for (const auto& item : array) {
        const auto text = item.toString();
        if (!text.isEmpty() && !result.contains(text)) result.append(text);
    }
    return result;
}

// Returns {revision, collections:[{id,name,source,appIds}], games:[{...}]} for QML.
// Throws only when the response is not a library at all.
inline QVariantMap parseLibrary(const QByteArray& json)
{
    const auto document = QJsonDocument::fromJson(json);
    const auto root = document.object();
    if (!document.isObject() || !root.value("games").isArray())
        throw std::runtime_error("The PC sent a game library this version cannot read.");

    static const QSet<QString> states = {"installed", "available", "queued", "downloading",
                                         "paused", "needs-attention", "unavailable"};
    QVariantList games;
    QSet<QString> gameIds;
    const auto gameArray = root.value("games").toArray();
    for (const auto& value : gameArray) {
        if (games.size() == MaxGames) break;
        const auto game = value.toObject();
        const auto id = game.value("id").toString();
        const auto name = displayText(game.value("name"));
        if (id.isEmpty() || name.isEmpty() || gameIds.contains(id)) continue;
        gameIds.insert(id);
        const auto state = game.value("state").toString();
        const auto progress = game.value("progress");
        games.append(QVariantMap {
            {"id", id},
            {"name", name},
            {"source", displayText(game.value("source"))},
            {"appId", qMax(0, game.value("appId").toInt())},
            {"state", states.contains(state) ? state : QStringLiteral("unavailable")},
            // -1 means the store does not report progress.
            {"progress", progress.isDouble() ? qBound(0.0, progress.toDouble(), 1.0) : -1.0},
            {"sizeBytes", qMax(0.0, game.value("sizeBytes").toDouble())},
            {"message", displayText(game.value("message"))},
            {"collections", stringList(game.value("collections"))},
        });
    }

    QVariantList collections;
    const auto collectionArray = root.value("collections").toArray();
    for (const auto& value : collectionArray) {
        const auto collection = value.toObject();
        const auto id = collection.value("id").toString();
        const auto name = displayText(collection.value("name"));
        if (id.isEmpty() || name.isEmpty()) continue;
        QVariantList appIds;
        for (const auto& game : std::as_const(games)) {
            const auto map = game.toMap();
            if (map.value("appId").toInt() > 0 && map.value("collections").toStringList().contains(id))
                appIds.append(map.value("appId"));
        }
        collections.append(QVariantMap {
            {"id", id}, {"name", name}, {"source", displayText(collection.value("source"))}, {"appIds", appIds},
        });
    }
    return {{"revision", root.value("revision").toString()}, {"collections", collections}, {"games", games}};
}

struct DeviceProfile {
    QString name;
    QString platform;
    int displayWidth = 0;
    int displayHeight = 0;
    int displayRefreshHz = 0;
    int width = 0;
    int height = 0;
    int fps = 0;
    int bitrateKbps = 0;
    bool hdr = false;

    QByteArray toJson() const
    {
        QJsonObject profile {
            {"name", name},
            {"platform", platform},
            {"stream", QJsonObject {{"width", width}, {"height", height}, {"fps", fps},
                                    {"bitrateKbps", bitrateKbps}, {"hdr", hdr}}},
        };
        // An unknown display is left out rather than reported as zero by zero.
        if (displayWidth > 0 && displayHeight > 0) {
            QJsonObject display {{"width", displayWidth}, {"height", displayHeight}};
            if (displayRefreshHz > 0) display.insert("refreshMilliHz", displayRefreshHz * 1000);
            profile.insert("display", display);
        }
        return QJsonDocument(profile).toJson(QJsonDocument::Compact);
    }
};

inline QByteArray installRequest(const QString& gameId)
{
    return QJsonDocument(QJsonObject {{"id", gameId}}).toJson(QJsonDocument::Compact);
}

// The host's own sentence when it sent one, otherwise a plain fallback.
inline QString errorSentence(int status, const QByteArray& body, const QString& fallback)
{
    const auto sentence = displayText(QJsonDocument::fromJson(body).object().value("error"));
    return sentence.isEmpty() ? QStringLiteral("%1 (%2)").arg(fallback).arg(status) : sentence;
}

}
