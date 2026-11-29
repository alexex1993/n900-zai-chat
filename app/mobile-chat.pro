TEMPLATE = app
TARGET = mobile-chat
QT += core gui script
CONFIG += release
CONFIG -= debug
SOURCES += main.cpp chat.cpp protocol.cpp
HEADERS += chat.h protocol.h
