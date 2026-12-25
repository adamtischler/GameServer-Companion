#pragma once

#include "nvapp.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QXmlStreamReader>
#include <stdexcept>

// GameServer's Home API as this client uses it, documented in
// docs/companion-api.md. Every wire name lives here. A host that advertises
// nothing is a plain Sunshine host.
namespace CompanionApi {

constexpr auto HomePath = "gameserver/v1/home";
constexpr auto ShowHomeRequest = "{\"action\":\"show\"}";
constexpr auto LibraryPath = "gameserver/v1/library";
constexpr auto InstallablePath = "gameserver/v1/installable";
constexpr auto InstallsPath = "gameserver/v1/installs";
constexpr auto InstallPath = "gameserver/v1/install";

constexpr int MaxResponseBytes = 16 * 1024 * 1024;
constexpr int MaxGames = 20000;
constexpr int MaxNameLength = 256;

struct Support {
    bool library = false;
    // GameServer's start screen. Zero when the host has it turned off.
    int homeAppId = 0;

    bool home() const { return homeAppId > 0; }
    bool operator==(const Support& other) const
    {
        return library == other.library && homeAppId == other.homeAppId;
    }
    bool operator!=(const Support& other) const { return !(*this == other); }
};

inline Support fromServerInfo(const QString& xml)
{
    QString version, homeAppId;
    QXmlStreamReader reader(xml);
    while (!reader.atEnd()) {
        if (reader.readNext() != QXmlStreamReader::StartElement) continue;
        if (reader.name() == QLatin1String("GameServerHomeVersion")) version = reader.readElementText();
        else if (reader.name() == QLatin1String("GameServerHomeAppId")) homeAppId = reader.readElementText();
    }
    Support support;
    if (reader.hasError() || version != QLatin1String("1")) return support;
    support.library = true;
    support.homeAppId = qMax(0, homeAppId.toInt());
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

inline QJsonObject object(const QByteArray& json, const char* list)
{
    const auto root = QJsonDocument::fromJson(json).object();
    if (!root.value(QLatin1String(list)).isArray())
        throw std::runtime_error("The PC sent a game library this version cannot read.");
    return root;
}

// Returns {apps:[{appId,name}], collections:[{id,name,appIds}], installProviders,
// homeIdle, runningGame}. Throws only when the response is not a library at all.
inline QVariantMap parseLibrary(const QByteArray& json)
{
    const auto root = object(json, "apps");
    QVariantList apps;
    QHash<QString, int> ids;
    const auto appArray = root.value("apps").toArray();
    for (const auto& value : appArray) {
        if (apps.size() == MaxGames) break;
        const auto app = value.toObject();
        const auto uuid = app.value("uuid").toString();
        const int id = app.value("id").toVariant().toInt();
        const auto name = displayText(app.value("name"));
        if (uuid.isEmpty() || id <= 0 || name.isEmpty() || ids.contains(uuid)) continue;
        ids.insert(uuid, id);
        apps.append(QVariantMap {{"appId", id}, {"name", name}});
    }

    QVariantList collections;
    const auto collectionArray = root.value("collections").toArray();
    for (const auto& value : collectionArray) {
        const auto collection = value.toObject();
        // The host keeps names unique, so the name is also the identity.
        const auto id = collection.value("name").toString();
        const auto name = displayText(collection.value("name"));
        if (name.isEmpty()) continue;
        QVariantList appIds;
        const auto members = stringList(collection.value("apps"));
        for (const auto& uuid : members) if (ids.contains(uuid)) appIds.append(ids.value(uuid));
        collections.append(QVariantMap {{"id", id}, {"name", name}, {"appIds", appIds}});
    }

    const auto session = root.value("session").toObject();
    const auto running = session.value("app").toObject();
    const bool isHome = running.value("is_home").toBool();
    return {{"apps", apps}, {"collections", collections},
            {"installProviders", stringList(root.value("install_providers"))},
            // Only true when the host says that nothing but the start screen is open.
            {"homeIdle", session.value("yours").toBool() && isHome},
            {"runningGame", isHome ? QString() : displayText(running.value("name"))}};
}

// The host leaves games out of the stock app list when its start screen shows
// them. They still launch by ID, so the library page needs them back.
inline void addLibraryApps(QVector<NvApp>& apps, const QVariantMap& library, int homeAppId)
{
    QSet<int> known;
    for (auto& app : apps) {
        known.insert(app.id);
        if (app.id == homeAppId) app.name = QStringLiteral("GameServer");
    }
    const auto entries = library.value("apps").toList();
    for (const auto& value : entries) {
        NvApp app;
        app.id = value.toMap().value("appId").toInt();
        app.name = value.toMap().value("name").toString();
        if (known.contains(app.id)) continue;
        known.insert(app.id);
        apps.append(app);
    }
}

inline QString gameId(const QString& provider, const QString& id) { return provider + ':' + id; }

inline QVariantMap parseGame(const QJsonObject& game)
{
    const auto provider = displayText(game.value("provider"));
    const auto id = game.value("id").toString();
    const auto name = displayText(game.value("name"));
    if (provider.isEmpty() || id.isEmpty() || name.isEmpty()) return {};
    return {{"id", gameId(provider, id)}, {"providerId", id}, {"source", provider}, {"name", name},
            {"state", "available"}, {"progress", -1.0}, {"sizeBytes", 0.0}, {"message", ""}};
}

// Games the user owns that are not on the PC.
inline QVariantList parseInstallable(const QByteArray& json)
{
    QVariantList result;
    const auto games = object(json, "games").value("games").toArray();
    for (const auto& value : games) {
        if (result.size() == MaxGames) break;
        const auto game = parseGame(value.toObject());
        if (!game.isEmpty()) result.append(game);
    }
    return result;
}

// Downloads in progress. The host reports these for Steam only.
inline QVariantList parseInstalls(const QByteArray& json)
{
    static const QSet<QString> states = {"queued", "downloading", "paused", "installing"};
    QVariantList result;
    const auto installs = object(json, "installs").value("installs").toArray();
    for (const auto& value : installs) {
        const auto install = value.toObject();
        auto game = parseGame(install);
        if (game.isEmpty()) continue;
        const auto state = install.value("state").toString();
        const auto percent = install.value("percent");
        game["state"] = states.contains(state) ? state : QStringLiteral("queued");
        // -1 means the store does not report progress.
        if (percent.isDouble()) game["progress"] = qBound(0.0, percent.toDouble() / 100, 1.0);
        game["sizeBytes"] = qMax(0.0, install.value("bytes_total").toDouble());
        result.append(game);
    }
    return result;
}

inline QByteArray installRequest(const QString& provider, const QString& id)
{
    return QJsonDocument(QJsonObject {{"provider", provider}, {"id", id}}).toJson(QJsonDocument::Compact);
}

// The host's own sentence when it sent one, otherwise a plain fallback.
inline QString errorSentence(int status, const QByteArray& body, const QString& fallback)
{
    const auto sentence = displayText(QJsonDocument::fromJson(body).object().value("error"));
    return sentence.isEmpty() ? QStringLiteral("%1 (%2)").arg(fallback).arg(status) : sentence;
}

}
