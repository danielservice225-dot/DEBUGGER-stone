#pragma once

#include "debugger/binary_parser.hpp"
#include <QMainWindow>
#include <QString>
#include <cstdint>
#include <vector>

class QComboBox;
class QPlainTextEdit;
class QLabel;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
private slots:
    void openFile();
    void disassembleFile();
    void showHexView();
    void launchNativeDebugger();
private:
    QString currentPath_;
    QComboBox* architecture_;
    QComboBox* sections_;
    QPlainTextEdit* output_;
    QLabel* status_;
    std::vector<std::uint8_t> currentBytes_;
    debugger::ParsedBinary parsed_;
};
