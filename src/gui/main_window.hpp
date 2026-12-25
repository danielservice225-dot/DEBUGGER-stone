#pragma once

#include <QMainWindow>
#include <QString>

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
private:
    QString currentPath_;
    QComboBox* architecture_;
    QPlainTextEdit* output_;
    QLabel* status_;
};
