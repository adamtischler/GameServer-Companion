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

    static QByteArray json(QByteArray text) { return text.replace('\'', '"'); }
    static QString serverInfo(const QString& version, const QString& home) {
        return QString("<root status_code=\"200\"><hostname>PC</hostname><GameServerHomeVersion>%1</GameServerHomeVersion>"
            "<GameServerHomeAppId>%2</GameServerHomeAppId></root>").arg(version, home);
    }
    // Shaped like GameServer's home::api replies. IDs are strings there.
    static QByteArray library(const QByteArray& session = json("{'active':false,'yours':false,'home':false,'app':null}"),
                              const QByteArray& providers = json("['steam','xbox']")) {
        return json("{'version':1,'home':{'uuid':'home','available':true},'session':") + session + json(",'apps':["
            "{'uuid':'a','id':'11','name':'Portal 2','source':'steam','collections':['Co-op'],'cover_version':1,'needs_reconnect':false},"
            "{'uuid':'b','id':'22','name':'Halo','source':'xbox','collections':['Couch'],'needs_reconnect':true},"
            "{'uuid':'c','id':'0','name':'No ID'},{'uuid':'a','id':'33','name':'Duplicate'},{'uuid':'d','id':'44','name':''}],"
            "'collections':[{'name':'Co-op','apps':['a','gone']},{'name':'  Couch\\n night ','apps':['a','b']},{'name':'','apps':['a']}],"
            "'actions':[{'id':'game_bar','label':'Xbox Game Bar'}],'install_providers':") + providers + "}";
    }
    static QByteArray installable() {
        return json("{'games':["
            "{'provider':'steam','id':'504230','name':'Celeste','collections':['Couch'],'image_url':'https://example.invalid/a.jpg'},"
            "{'provider':'xbox','id':'9ABC','name':'Forza','collections':[],'image_url':''},"
            "{'provider':'steam','id':'570','name':'Dota 2','collections':[]},"
            "{'provider':'steam','id':'','name':'No ID'},{'provider':'steam','id':'5','name':''}]}");
    }
    static QByteArray installs(const QByteArray& items = json("{'provider':'steam','id':'570','name':'Dota 2','state':'downloading','percent':42.5,'bytes_done':425,'bytes_total':1000}")) {
        return json("{'installs':[") + items + "]}";
    }
    NvComputer computerFor(TlsServer& server, bool pairedCert = true) const {
        NvComputer computer{};
        computer.uuid = "pc";
        computer.state = NvComputer::CS_ONLINE;
        computer.pairState = NvComputer::PS_PAIRED;
        computer.activeAddress = NvAddress("127.0.0.1", 47989);
        computer.activeHttpsPort = server.serverPort();
        computer.serverCert = pairedCert ? paired.certificate : wrong.certificate;
        computer.companion = CompanionApi::fromServerInfo(serverInfo("1", "77"));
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
        const auto all = CompanionApi::fromServerInfo(serverInfo("1", "77"));
        QVERIFY(all.home() && all.library); QCOMPARE(all.homeAppId, 77);
        QCOMPARE(CompanionApi::fromServerInfo(serverInfo("2", "77")), CompanionApi::Support{});
        // The start screen can be off while the library still works.
        for (const QString home : {"", "0", "-4", "abc"}) {
            const auto support = CompanionApi::fromServerInfo(serverInfo("1", home));
            QVERIFY(!support.home() && support.library);
        }
        QCOMPARE(CompanionApi::fromServerInfo(serverInfo("1", "77").chopped(8)), CompanionApi::Support{});
    }
    void libraryKeepsOnlyUsableEntries() {
        const auto map = CompanionApi::parseLibrary(library());
        const auto apps = map["apps"].toList();
        QCOMPARE(apps.size(), 2);
        QCOMPARE(apps[1].toMap()["appId"].toInt(), 22);
        QCOMPARE(map["installProviders"].toStringList(), (QStringList{"steam", "xbox"}));
        const auto collections = map["collections"].toList();
        QCOMPARE(collections.size(), 2);
        QCOMPARE(collections[0].toMap()["appIds"].toList(), QVariantList{11});
        // Steam and Xbox games share a collection, and names stay on one line.
        QCOMPARE(collections[1].toMap()["appIds"].toList(), (QVariantList{11, 22}));
        QCOMPARE(collections[1].toMap()["name"].toString(), QString("Couch night"));
        for (const QByteArray bad : {"", "[]", "{}", "{\"apps\":{}}", "<root/>"}) {
            QVERIFY_EXCEPTION_THROWN(CompanionApi::parseLibrary(bad), std::exception);
            QVERIFY_EXCEPTION_THROWN(CompanionApi::parseInstallable(bad), std::exception);
            QVERIFY_EXCEPTION_THROWN(CompanionApi::parseInstalls(bad), std::exception);
        }
    }
    void onlyAnEmptyStartScreenCountsAsIdle() {
        const auto idle = [](const QByteArray& session) { return CompanionApi::parseLibrary(library(session)); };
        QVERIFY(!idle(json("{'active':false,'yours':false,'home':false,'app':null}"))["homeIdle"].toBool());
        QVERIFY(!idle(json("{'active':true,'yours':false,'home':false,'app':null}"))["homeIdle"].toBool());
        QVERIFY(idle(json("{'active':true,'yours':true,'home':true,'app':{'uuid':'home','name':'Home','is_home':true}}"))["homeIdle"].toBool());
        const auto playing = idle(json("{'active':true,'yours':true,'home':true,'app':{'uuid':'a','name':'Portal 2','is_home':false}}"));
        QVERIFY(!playing["homeIdle"].toBool());
        QCOMPARE(playing["runningGame"].toString(), QString("Portal 2"));
    }
    void gamesHiddenBehindTheStartScreenStayInTheAppList() {
        NvApp home, portal; home.id = 77; home.name = "Home"; portal.id = 11; portal.name = "Portal 2"; portal.hdrSupported = true;
        QVector<NvApp> apps{home, portal};
        CompanionApi::addLibraryApps(apps, CompanionApi::parseLibrary(library()), 77);
        QCOMPARE(apps.size(), 3);
        QCOMPARE(apps[0].name, QString("GameServer"));
        QVERIFY(apps[1].hdrSupported);
        QCOMPARE(apps[2].id, 22); QCOMPARE(apps[2].name, QString("Halo"));
        CompanionApi::addLibraryApps(apps, {}, 0);
        QCOMPARE(apps.size(), 3);
    }
    void downloadsReportProgressOnlyWhenKnown() {
        auto games = CompanionApi::parseInstalls(installs());
        QCOMPARE(games[0].toMap()["id"].toString(), QString("steam:570"));
        QCOMPARE(games[0].toMap()["progress"].toDouble(), 0.425);
        QCOMPARE(games[0].toMap()["sizeBytes"].toDouble(), 1000.0);
        games = CompanionApi::parseInstalls(installs(json("{'provider':'steam','id':'570','name':'Dota 2','state':'teleporting','percent':null}")));
        QCOMPARE(games[0].toMap()["progress"].toDouble(), -1.0);
        QCOMPARE(games[0].toMap()["state"].toString(), QString("queued"));
    }
    void requestsUseThePairedConnectionExactlyOnce() {
        TlsServer server(paired);
        server.results = {{library()}, {"{\"status\":true}"}};
        QCOMPARE(send(server, "GET", CompanionApi::LibraryPath), library());
        send(server, "POST", CompanionApi::HomePath, CompanionApi::ShowHomeRequest);
        QCOMPARE(server.requests.size(), 2);
        QCOMPARE(server.requests[0].line, QByteArray("GET /gameserver/v1/library HTTP/1.1"));
        QCOMPARE(server.requests[1].line, QByteArray("POST /gameserver/v1/home HTTP/1.1"));
        QCOMPARE(server.requests[1].body, QByteArray("{\"action\":\"show\"}"));
        QVERIFY(server.requests[1].headers.toLower().contains("content-type: application/json"));
        // The host refuses anything that looks like a web page's request.
        QVERIFY(!server.requests[1].headers.toLower().contains("origin:"));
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
        server.results = {{"{\"status\":false,\"code\":\"no_desktop\",\"error\":\"Steam is not running.\"}", 503}, {"redirect", 307}, {{}, 0, true, true}};
        try { send(server, "POST", CompanionApi::InstallPath, "{}"); QFAIL("503 must fail"); }
        catch (const std::exception& e) { QVERIFY(QString::fromUtf8(e.what()).contains("Steam is not running.")); }
        QVERIFY_EXCEPTION_THROWN(send(server, "POST", CompanionApi::InstallPath, "{}"), std::exception);
        QVERIFY_EXCEPTION_THROWN(send(server, "POST", CompanionApi::InstallPath, "{}"), std::exception);
        QTest::qWait(30); QCOMPARE(server.posts(), 3);
    }
    void silentHostTimesOut() {
        QTcpServer silent; QVERIFY(silent.listen(QHostAddress::LocalHost, 0));
        NvHTTP http(NvAddress("127.0.0.1", 47989), silent.serverPort(), paired.certificate, true);
        QElapsedTimer timer; timer.start();
        QVERIFY_EXCEPTION_THROWN(http.companionRequest("POST", CompanionApi::HomePath, "{}", 200), std::exception);
        QVERIFY(timer.elapsed() < 2000);
    }
    void storeListsWhatIsNotReadyAndInstalls() {
        TlsServer server(paired);
        auto computer = computerFor(server);
        ComputerManager manager; manager.computers = {&computer};
        server.results = {{library()}, {installs()}, {installable()}};
        CompanionLibrary model;
        QSignalSpy answers(&model, &CompanionLibrary::installAnswered);
        model.initialize(&manager, "pc");
        QVERIFY(model.available()); QCOMPARE(model.homeAppId(), 77);
        // Installing is offered once the host names a store it can use.
        QVERIFY(!model.installAvailable());
        model.refreshStore();
        QTRY_VERIFY(model.installAvailable());
        QCOMPARE(model.collections().size(), 2);
        QCOMPARE(server.requests.size(), 1);

        model.refreshStore();
        QTRY_VERIFY(model.loaded() && !model.loading());
        QVERIFY(model.error().isEmpty());
        // Downloads come first, and one game is one row.
        QCOMPARE(model.count(), 3);
        QCOMPARE(model.get(0)["name"].toString(), QString("Dota 2"));
        QCOMPARE(model.get(0)["state"].toString(), QString("downloading"));
        QCOMPARE(model.sources(), (QStringList{"steam", "xbox"}));
        model.setSource("xbox"); QCOMPARE(model.count(), 1);
        model.setSearch("celeste"); QCOMPARE(model.count(), 0);
        model.setSource(""); QCOMPARE(model.count(), 1);
        model.setSearch(""); QCOMPARE(model.count(), 3);

        server.results = {{"{\"status\":true,\"confirm_on_host\":true}", 202}, {installs()}};
        model.install("steam:504230");
        QCOMPARE(model.get(model.indexOfGame("steam:504230"))["state"].toString(), QString("requesting"));
        model.install("steam:504230");
        QTRY_COMPARE(answers.size(), 1);
        QCOMPARE(answers[0][0].toString(), QString("Celeste"));
        QCOMPARE(answers[0][1].toString(), QString("needs-attention"));
        QVERIFY(answers[0][3].toString().isEmpty());
        QTRY_VERIFY(!model.loading() && server.requests.size() == 5);
        QCOMPARE(server.posts(), 1);
        const auto sent = QJsonDocument::fromJson(server.requests[3].body).object();
        QCOMPARE(sent, (QJsonObject{{"provider", "steam"}, {"id", "504230"}}));
        // It stays marked until the store starts, and the long list is not reloaded.
        QCOMPARE(model.get(model.indexOfGame("steam:504230"))["state"].toString(), QString("needs-attention"));

        // Confirmed on the PC, while the other download finished: both lists are read again.
        server.results = {{installs(json("{'provider':'steam','id':'504230','name':'Celeste','state':'queued','percent':null}"))}};
        const QByteArray left = json("{'games':[{'provider':'xbox','id':'9ABC','name':'Forza'}]}");
        server.results.append({left}); server.results.append({left});
        model.refreshStore();
        QTRY_VERIFY(!model.loading() && server.requests.size() == 8);
        QCOMPARE(model.get(model.indexOfGame("steam:504230"))["state"].toString(), QString("queued"));
        QCOMPARE(model.indexOfGame("steam:570"), -1);
        QCOMPARE(model.count(), 2);
    }
    void startScreenIsIdleOnlyWhileTheAnswerIsFresh() {
        TlsServer server(paired);
        auto computer = computerFor(server);
        ComputerManager manager; manager.computers = {&computer};
        const auto idle = library(json("{'active':true,'yours':true,'home':true,'app':{'uuid':'home','name':'Home','is_home':true}}"));
        server.results = {{idle}, {"{}", 500}};
        CompanionLibrary model; model.initialize(&manager, "pc");
        QTRY_VERIFY(model.homeIdle());
        model.refresh();
        QVERIFY(!model.homeIdle());
        QTRY_COMPARE(server.requests.size(), 2); QTest::qWait(50);
        // An unknown state must ask before it closes anything.
        QVERIFY(!model.homeIdle());
        QCOMPARE(model.collections().size(), 2);
    }
    void plainAndUnreachableHostsAreHandled() {
        TlsServer server(paired);
        auto computer = computerFor(server);
        computer.companion = {};
        ComputerManager manager; manager.computers = {&computer};
        CompanionLibrary model; model.initialize(&manager, "pc");
        model.refresh(); model.refreshStore(); model.install("steam:620");
        QTest::qWait(30); QCOMPARE(server.requests.size(), 0);
        // Support appearing later, as after a host update, loads the library.
        server.results = {{library()}, {"{\"error\":\"Steam is updating.\"}", 503}};
        computer.companion = CompanionApi::fromServerInfo(serverInfo("1", "0"));
        emit manager.computerStateChanged(&computer);
        QVERIFY(model.available()); QCOMPARE(model.homeAppId(), 0);
        QTRY_VERIFY(model.installAvailable());
        model.refreshStore();
        QTRY_VERIFY(model.error().contains("Steam is updating."));
        QVERIFY(!model.loaded());
    }
};
QTEST_GUILESS_MAIN(CompanionApiTest)
#include "tst_companionapi.moc"
