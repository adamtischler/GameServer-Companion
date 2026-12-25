TEMPLATE = app
TARGET = tst_companionapi
QT = core gui network testlib
CONFIG += console testcase c++17
CONFIG -= app_bundle
# The stub computer list must be found before the real one.
INCLUDEPATH += $$PWD/stubs $$PWD/../../app $$PWD/../../moonlight-common-c/moonlight-common-c/src
SOURCES += $$PWD/tst_companionapi.cpp $$PWD/../../app/gui/companionlibrary.cpp $$PWD/../../app/backend/nvhttp.cpp $$PWD/../../app/backend/nvaddress.cpp $$PWD/../../app/backend/nvapp.cpp $$PWD/../../app/backend/identitymanager.cpp
HEADERS += $$PWD/../../app/backend/nvhttp.h $$PWD/../../app/backend/companionapi.h $$PWD/../../app/gui/companionlibrary.h \
    $$PWD/stubs/backend/computermanager.h $$PWD/../power/tlsfixture.h
win32 {
    INCLUDEPATH += $$PWD/../../libs/windows/include
    # Match the architecture-specific OpenSSL layout used by app/app.pro.
    contains(QT_ARCH, x86_64) {
        INCLUDEPATH += $$PWD/../../libs/windows/include/x64
        LIBS += -L$$PWD/../../libs/windows/lib/x64
    }
    contains(QT_ARCH, arm64) {
        INCLUDEPATH += $$PWD/../../libs/windows/include/arm64
        LIBS += -L$$PWD/../../libs/windows/lib/arm64
    }
    LIBS += -llibssl -llibcrypto
}
macx:!disable-prebuilts {
    INCLUDEPATH += $$PWD/../../libs/mac/include
    LIBS += -L$$PWD/../../libs/mac/lib -lssl.3 -lcrypto.3
}
unix:if(!macx|disable-prebuilts) {
    CONFIG += link_pkgconfig
    PKGCONFIG += openssl
}
SOURCES += $$PWD/../../app/backend/pyrowaveudpprobe.cpp
