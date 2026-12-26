#pragma once
#include <QObject>
#include <QMainWindow>
class DebugAdapterClient;
class QMainWindow;
class QTableWidget;
class QLineEdit;
class QPlainTextEdit;
class DebuggerPanels final : public QObject {
    Q_OBJECT
public:
    DebuggerPanels(DebugAdapterClient* client, QMainWindow* window);
private:
    DebugAdapterClient* client_;
    QTableWidget* registers_{nullptr};
    QLineEdit* memoryAddress_{nullptr};
    QPlainTextEdit* memory_{nullptr};
};
