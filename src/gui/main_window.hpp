#pragma once
#include <QMainWindow>

class QPlainTextEdit;
class QLabel;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
private slots:
    void openFile();
private:
    QPlainTextEdit* output_;
    QLabel* status_;
};
