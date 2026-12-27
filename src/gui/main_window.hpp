#pragma once

#include "debugger/binary_parser.hpp"
#include "debugger/analysis.hpp"
#include <QMainWindow>
#ifdef Q_OS_ANDROID
#include "android_local_debugger.hpp"
#endif
#include <QString>
#include <cstdint>
#include <vector>

class QComboBox;
class QPlainTextEdit;
class QLabel;
#ifndef Q_OS_ANDROID
class DebugAdapterClient;
#endif

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
private slots:
    void openFile();
    void disassembleFile();
    void showHexView();
    void showStrings();
    void showFunctions();
    void searchPattern();
    void launchNativeDebugger();
private:
    QString currentPath_;
#ifdef Q_OS_ANDROID
    AndroidLocalDebugger androidDebugger_;
#endif
#ifndef Q_OS_ANDROID
    DebugAdapterClient* debugAdapter_{nullptr};
#endif
    QComboBox* architecture_;
    QComboBox* sections_;
    QPlainTextEdit* output_;
    QLabel* status_;
    std::vector<std::uint8_t> currentBytes_;
    debugger::ParsedBinary parsed_;
};
