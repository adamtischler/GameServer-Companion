#include <QtTest>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include "backend/companionapi.h"
#include "backend/computermanager.h"
#include "backend/nvhttp.h"
#include "gui/companionlibrary.h"
#include "../power/tlsfixture.h"

// Nothing here may start a stream.
extern "C" const char* LiGetLaunchUrlQueryParameters(void) { qFatal("Companion request entered stream launch"); return ""; }

class CompanionApiTest : public QObject {
    Q_OBJECT
    QTemporaryDir settings;
    TlsCredentials paired, wrong;

    static QString serverInfo(const QString& version, const QString& features, const QString& home) {
        return QString("<root status_code=\"200\"><hostname>PC</hostname><CompanionApiVersion>%1</CompanionApiVersion>"
            "<CompanionFeatures>%2</CompanionFeatures><CompanionHomeAppId>%3</CompanionHomeAppId></root>").arg(version, features, home);
    }
    static QByteArray library() {
        return R"({"revision":"r1","collections":[
            {"id":"steam:coop","name":"Co-op","source":"steam"},{"id":"local:couch","name":"  Couch\n night ","source":"local"},
            {"id":"","name":"No ID"}],
          "games":[
            {"id":"steam:620","name":"Portal 2","source":"steam","appId":11,"state":"installed","collections":["steam:coop","local:couch"]},
            {"id":"xbox:halo","name":"Halo","source":"xbox","appId":22,"state":"installed","collections":["local:couch"]},
            {"id":"steam:504230","name":"Celeste","source":"steam","state":"available","sizeBytes":1200000000,"collections":["local:couch"]},
            {"id":"xbox:forza","name":"Forza","source":"xbox","state":"downloading","progress":0.42},
            {"id":"steam:1","name":"Future","source":"steam","state":"teleporting"},
            {"id":"steam:620","name":"Duplicate","source":"steam","state":"available"},
            {"id":"steam:2","name":"","source":"steam","state":"available"}]})";
    }
    NvComputer computerFor(TlsServer& server, bool pairedCert = true) const {
        NvComputer computer{};
        computer.uuid = "pc";
        computer.state = NvComputer::CS_ONLINE;
        computer.pairState = NvComputer::PS_PAIRED;
        computer.activeAddress = NvAddress("127.0.0.1", 47989);
        computer.activeHttpsPort = server.serverPort();
        computer.serverCert = pairedCert ? paired.certificate : wrong.certificate;
        computer.companion = CompanionApi::fromServerInfo(serverInfo("1", "library,install", ""));
        return computer;
    }
    QByteArray send(TlsServer& server, const QByteArray& verb, const QString& path, const QByteArray& body = {}, int timeout = 5000) {
        NvHTTP http(NvAddress("127.0.0.1", 47989), server.serverPort(), paired.certificate, true);
        return http.companionRequest(verb, path, body, timeout);
    }
private slots:
    void initTestCase() {
        QVERIFY(settings.isValid());
        QCoreApplication::setOrganizationName("MoonlightCompanionApiTest");
        QCoreApplication::setApplicationName("Isolated");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
        paired = TlsCredentials::generate(settings.path(), "paired");
        wrong = TlsCredentials::generate(settings.path(), "wrong");
    }
    void discoveryIsOptionalAndStrict() {
        QCOMPARE(CompanionApi::fromServerInfo("<root><hostname>Stock</hostname></root>"), CompanionApi::Support{});
        const auto all = CompanionApi::fromServerInfo(serverInfo("1", "home, switch,library,install,device,later", "77"));
        QVERIFY(all.home && all.library && all.install && all.device); QCOMPARE(all.homeAppId, 77);
        QCOMPARE(CompanionApi::fromServerInfo(serverInfo("2", "home,library", "77")), CompanionApi::Support{});
        // A start screen without a usable app, and installs without a library, cannot work.
        for (const QString home : {"", "0", "-4", "abc"})
            QVERIFY(!CompanionApi::fromServerInfo(serverInfo("1", "home", home)).home);
        QVERIFY(!CompanionApi::fromServerInfo(serverInfo("1", "install", "77")).install);
        QCOMPARE(CompanionApi::fromServerInfo(serverInfo("1", "home", "77").chopped(8)), CompanionApi::Support{});
    }
    void libraryKeepsOnlyUsableEntries() {
        const auto map = CompanionApi::parseLibrary(library());
        const auto games = map["games"].toList();
        QCOMPARE(games.size(), 5);
        QCOMPARE(games[3].toMap()["progress"].toDouble(), 0.42);
        QCOMPARE(games[2].toMap()["progress"].toDouble(), -1.0);
        QCOMPARE(games[4].toMap()["state"].toString(), QString("unavailable"));
        const auto collections = map["collections"].toList();
        QCOMPARE(collections.size(), 2);
        QCOMPARE(collections[0].toMap()["appIds"].toList(), QVariantList{11});
        // Steam and Xbox games share a collection, and names stay on one line.
        QCOMPARE(collections[1].toMap()["appIds"].toList(), (QVariantList{11, 22}));
        QCOMPARE(collections[1].toMap()["name"].toString(), QString("Couch night"));
        for (const QByteArray bad : {"", "[]", "{}", "{\"games\":{}}", "<root/>"})
            QVERIFY_EXCEPTION_THROWN(CompanionApi::parseLibrary(bad), std::exception);
    }
    void deviceProfileLeavesOutWhatIsUnknown() {
        CompanionApi::DeviceProfile profile;
        profile.name = "Deck"; profile.platform = "linux";
        profile.width = 1280; profile.height = 800; profile.fps = 90; profile.bitrateKbps = 30000; profile.hdr = true;
        auto json = QJsonDocument::fromJson(profile.toJson()).object();
        QVERIFY(!json.contains("display"));
        QCOMPARE(json["stream"].toObject()["fps"].toInt(), 90);
        profile.displayWidth = 1280; profile.displayHeight = 800; profile.displayRefreshHz = 90;
        json = QJsonDocument::fromJson(profile.toJson()).object();
        QCOMPARE(json["display"].toObject()["refreshMilliHz"].toInt(), 90000);
    }
    void requestsUseThePairedConnectionExactlyOnce() {
        TlsServer server(paired);
        server.results = {{"{\"games\":[]}"}, {"{}", 202}, {"{}"}};
        QCOMPARE(send(server, "GET", CompanionApi::LibraryPath), QByteArray("{\"games\":[]}"));
        send(server, "POST", CompanionApi::HomePath, "{}");
        send(server, "PUT", CompanionApi::DevicePath, "{\"name\":\"Deck\"}");
        QCOMPARE(server.requests.size(), 3);
        QCOMPARE(server.requests[0].line, QByteArray("GET /companion/v1/library HTTP/1.1"));
        QCOMPARE(server.requests[1].line, QByteArray("POST /companion/v1/home HTTP/1.1"));
        QCOMPARE(server.requests[1].body, QByteArray("{}"));
        QVERIFY(server.requests[1].headers.toLower().contains("content-type: application/json"));
        QCOMPARE(server.requests[2].line, QByteArray("PUT /companion/v1/device HTTP/1.1"));
        QCOMPARE(server.requests[2].body, QByteArray("{\"name\":\"Deck\"}"));
    }
    void aDifferentHostNeverSeesARequest() {
        TlsServer server(wrong); server.results = {{"{}"}};
        QVERIFY_EXCEPTION_THROWN(send(server, "POST", CompanionApi::InstallPath, "{}"), std::exception);
        QTest::qWait(20); QCOMPARE(server.requests.size(), 0);
        NvHTTP unpaired(NvAddress("127.0.0.1", 47989), server.serverPort(), QSslCertificate(), true);
        QVERIFY_EXCEPTION_THROWN(unpaired.companionRequest("POST", CompanionApi::InstallPath, "{}", 1000), std::exception);
        QCOMPARE(server.requests.size(), 0);
    }
    void failuresAreNeverReplayedAndUseTheHostsWords() {
        TlsServer server(paired);
        server.results = {{"{\"error\":\"Steam is not running.\"}", 409}, {"redirect", 307}, {{}, 0, true, true}};
        try { send(server, "POST", CompanionApi::InstallPath, "{}"); QFAIL("409 must fail"); }
        catch (const std::exception& e) { QVERIFY(QString::fromUtf8(e.what()).contains("Steam is not running.")); }
        QVERIFY_EXCEPTION_THROWN(send(server, "POST", CompanionApi::InstallPath, "{}"), std::exception);
        QVERIFY_EXCEPTION_THROWN(send(server, "POST", CompanionApi::InstallPath, "{}"), std::exception);
        QTest::qWait(30); QCOMPARE(server.posts(), 3);
    }
    void silentHostTimesOut() {
        QTcpServer silent; QVERIFY(silent.listen(QHostAddress::LocalHost, 0));
        NvHTTP http(NvAddress("127.0.0.1", 47989), silent.serverPort(), paired.certificate, true);
        QElapsedTimer timer; timer.start();
        QVERIFY_EXCEPTION_THROWN(http.companionRequest("PUT", CompanionApi::DevicePath, "{}", 200), std::exception);
        QVERIFY(timer.elapsed() < 2000);
    }
    void libraryModelListsWhatIsNotReadyAndInstalls() {
        TlsServer server(paired);
        auto computer = computerFor(server);
        ComputerManager manager; manager.computers = {&computer};
        server.results = {{library()}, {"{\"state\":\"queued\"}", 202}, {library().replace("\"available\",\"sizeBytes\"", "\"downloading\",\"progress\":0.1,\"sizeBytes\"")}};
        CompanionLibrary model;
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset), answers(&model, &CompanionLibrary::installAnswered);
        model.initialize(&manager, "pc");
        QVERIFY(model.available() && model.installAvailable());
        QTRY_VERIFY(model.loaded());
        QVERIFY(model.error().isEmpty());
        // Installed games are in the ordinary library. Downloads come first.
        QCOMPARE(model.count(), 2);
        QCOMPARE(model.get(0)["name"].toString(), QString("Forza"));
        QCOMPARE(model.collections().size(), 2);
        QCOMPARE(model.sources(), (QStringList{"steam", "xbox"}));
        model.setSource("steam"); QCOMPARE(model.count(), 1);
        model.setSearch("forza"); QCOMPARE(model.count(), 0);
        model.setSource(""); QCOMPARE(model.count(), 1);
        model.setSearch(""); QCOMPARE(model.count(), 2);
        QTRY_VERIFY(!model.loading());

        model.install("steam:504230");
        QCOMPARE(model.get(model.indexOfGame("steam:504230"))["state"].toString(), QString("requesting"));
        model.install("steam:504230");
        QTRY_COMPARE(answers.size(), 1);
        QCOMPARE(answers[0][0].toString(), QString("Celeste")); QVERIFY(answers[0][3].toString().isEmpty());
        QTRY_COMPARE(server.requests.size(), 3);
        QCOMPARE(server.posts(), 1);
        QCOMPARE(server.requests[1].body, QByteArray("{\"id\":\"steam:504230\"}"));
        QTRY_COMPARE(model.get(model.indexOfGame("steam:504230"))["state"].toString(), QString("downloading"));
    }
    void plainAndUnreachableHostsAreHandled() {
        TlsServer server(paired);
        auto computer = computerFor(server);
        computer.companion = {};
        ComputerManager manager; manager.computers = {&computer};
        CompanionLibrary model; model.initialize(&manager, "pc");
        model.refresh(); model.install("steam:620");
        QTest::qWait(30); QCOMPARE(server.requests.size(), 0);
        // Support appearing later, as after a host update, loads the library.
        server.results = {{"{\"error\":\"Steam is updating.\"}", 503}};
        computer.companion = CompanionApi::fromServerInfo(serverInfo("1", "library", ""));
        emit manager.computerStateChanged(&computer);
        QVERIFY(model.available() && !model.installAvailable());
        QTRY_VERIFY(model.error().contains("Steam is updating."));
        QVERIFY(!model.loaded());
    }
};
QTEST_GUILESS_MAIN(CompanionApiTest)
#include "tst_companionapi.moc"
