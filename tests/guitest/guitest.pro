# The app's own classes with a test driver in place of main.cpp (see guitest.py)
include(../../ApolloExplorerPC/ApolloExplorerPC.pro)
TARGET = guitest
CONFIG -= app_bundle
AE = $$PWD/../../ApolloExplorerPC
S = $$SOURCES
SOURCES =
for(f, S): !equals(f, main.cpp): SOURCES += $$absolute_path($$f, $$AE)
SOURCES += $$PWD/guitest.cpp
for(v, $$list(HEADERS FORMS RESOURCES)) {
  T = $$eval($$v)
  O =
  for(f, T): O += $$absolute_path($$f, $$AE)
  eval($$v = $$O)
}
INCLUDEPATH += $$AE $$AE/..
TRANSLATIONS =
RC_ICONS =
CONFIG -= lrelease embed_translations
