#include "main_window.hpp"
#include "debugger/binary_inspector.hpp"
#include "debugger/hex_view.hpp"

#include <QFileDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QStatusBar>
#include <QTextStream>
#include <QVBoxLayout>
#include <QWidget>

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent),
    output_(new QPlainTextEdit(this)), status_(new QLabel("Ready", this)) {
    setWindowTitle("DEBUGGER stone");
    resize(1000, 700);
    output_->setReadOnly(true);
    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->addWidget(output_);
    setCentralWidget(central);
    auto* fileMenu = menuBar()->addMenu("&File");
    auto* openAction = fileMenu->addAction("&Open...");
    connect(openAction, &QAction::triggered, this, &MainWindow::openFile);
    statusBar()->addWidget(status_);
}

void MainWindow::openFile() {
    const auto path = QFileDialog::getOpenFileName(this, "Open binary");
    if (path.isEmpty()) return;
    try {
        const auto info = debugger::inspect_binary(path.toStdString());
        output_->setPlainText(QString("File: %1\nSize: %2 bytes\nFormat: %3\nDetails: %4\n\n%5")
            .arg(path).arg(static_cast<qulonglong>(info.file_size))
            .arg(QString::fromStdString(debugger::to_string(info.format)))
            .arg(QString::fromStdString(info.description))
            .arg(QString::fromStdString(debugger::make_hex_dump(path.toStdString()))));
        status_->setText("Opened: " + path);
    } catch (const std::exception& e) {
        QMessageBox::critical(this, "Open failed", e.what());
    }
}
