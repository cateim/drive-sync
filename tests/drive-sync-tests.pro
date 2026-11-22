QT += core gui quick quickcontrols2 testlib dbus
CONFIG += c++17 testcase
TARGET = drive-sync-tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += ../src/filterrules.h ../src/filtereditor.h ../src/localtree.h ../src/settingscontroller.h ../src/foldertree.h ../src/selectivesync.h ../src/settingscommand.h ../src/setupcontroller.h ../src/firstsetup.h ../src/oauthclient.h ../src/ownclient.h ../src/signin.h ../src/accountlist.h ../src/accountmove.h ../src/accountrecord.h ../src/accounts.h ../src/backend.h ../src/blockeddeletes.h ../src/clockformat.h ../src/conflictcache.h ../src/controlcommands.h ../src/fixcommand.h ../src/fixstate.h ../src/identity.h ../src/legacymigration.h ../src/listingdiff.h ../src/machineguard.h ../src/notifier.h ../src/pausestate.h ../src/pluginsetup.h ../src/snapshot.h ../src/statuscommand.h ../src/syncconfig.h ../src/synclog.h ../src/takeover.h ../src/takeoversetup.h ../src/theme.h ../src/translator.h
SOURCES += drive-sync-tests.cpp ../src/filterrules.cpp ../src/filtereditor.cpp ../src/localtree.cpp ../src/settingscontroller.cpp ../src/foldertree.cpp ../src/selectivesync.cpp ../src/settingscommand.cpp ../src/firstsetup.cpp ../src/setupcontroller.cpp ../src/oauthclient.cpp ../src/ownclient.cpp ../src/signin.cpp ../src/accountlist.cpp ../src/accountmove.cpp ../src/accountrecord.cpp ../src/accounts.cpp ../src/backend.cpp ../src/blockeddeletes.cpp ../src/clockformat.cpp ../src/conflictcache.cpp ../src/controlcommands.cpp ../src/fixcommand.cpp ../src/fixstate.cpp ../src/identity.cpp ../src/legacymigration.cpp ../src/listingdiff.cpp ../src/machineguard.cpp ../src/notifier.cpp ../src/pausestate.cpp ../src/pluginsetup.cpp ../src/snapshot.cpp ../src/statuscommand.cpp ../src/syncconfig.cpp ../src/synclog.cpp ../src/takeover.cpp ../src/takeoversetup.cpp ../src/theme.cpp ../src/translator.cpp

# The sign-in page is compiled in, as in the app.
RESOURCES += ../src/signin-page.qrc

# The tests read the shipped catalogs straight from the source tree.
DEFINES += SRCDIR=\\\"$$PWD\\\"

# The same switch as drive-sync.pro: the client is compiled in only when the
# git-ignored file exists.
exists($$PWD/../src/oauthclient.local.h): DEFINES += HAVE_LOCAL_OAUTH
