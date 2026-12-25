#include "main_window.hpp"
#include "debugger/binary_inspector.hpp"
#include "debugger/disassembler.hpp"
#include "debugger/hex_view.hpp"

#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdint>
#include <stdexcept>
#include <vector>

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent),
    architecture_(new QComboBox(this)),
    output_(new QPlainTextEdit(this)),
    status_(new QLabel("Ready", this)) {
    setWindowTitle("DEBUGGER stone");
    resize(1000, 700);
    output_->setReadOnly(true);
    output_->setLineWrapMode(QPlainTextEdit::NoWrap);

    architecture_->addItem("x86 (32-bit)", "x86");
    architecture_->addItem("x64 (64-bit)", "x64");
    architecture_->addItem("ARM64", "arm64");

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    auto* tools = new QHBoxLayout();
    auto* disassembleButton = new QPushButton("Désassembler", central);
    auto* hexButton = new QPushButton("Vue hexadécimale", central);
    tools->addWidget(new QLabel("Architecture :", central));
    tools->addWidget(architecture_);
    tools->addWidget(disassembleButton);
    tools->addWidget(hexButton);
    tools->addStretch();
    layout->addLayout(tools);
    layout->addWidget(output_);
    setCentralWidget(central);

    auto* fileMenu = menuBar()->addMenu("&File");
    auto* openAction = fileMenu->addAction("&Open...");
    connect(openAction, &QAction::triggered, this, &MainWindow::openFile);
    connect(disassembleButton, &QPushButton::clicked, this, &MainWindow::disassembleFile);
    connect(hexButton, &QPushButton::clicked, this, &MainWindow::showHexView);
    statusBar()->addWidget(status_);
    output_->setPlainText("Ouvrez un fichier pour afficher ses informations, son contenu hexadécimal ou son désassemblage.");
}

void MainWindow::openFile() {
    const auto path = QFileDialog::getOpenFileName(this, "Open binary");
    if (path.isEmpty()) return;
    try {
        const auto info = debugger::inspect_binary(path.toStdString());
        currentPath_ = path;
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

void MainWindow::showHexView() {
    if (currentPath_.isEmpty()) {
        QMessageBox::information(this, "No file", "Ouvrez d'abord un fichier.");
        return;
    }
    try {
        output_->setPlainText(QString::fromStdString(debugger::make_hex_dump(currentPath_.toStdString(), 4096)));
        status_->setText("Vue hexadécimale : " + currentPath_);
    } catch (const std::exception& e) {
        QMessageBox::critical(this, "Hex view failed", e.what());
    }
}

void MainWindow::disassembleFile() {
    if (currentPath_.isEmpty()) {
        QMessageBox::information(this, "No file", "Ouvrez d'abord un fichier.");
        return;
    }
    try {
        constexpr std::size_t maxBytes = 4096;
        QFile input(currentPath_);
        if (!input.open(QIODevice::ReadOnly))
            throw std::runtime_error("Impossible d'ouvrir le fichier.");
        const QByteArray raw = input.read(static_cast<qint64>(maxBytes));
        std::vector<std::uint8_t> bytes(raw.begin(), raw.end());

        const auto selected = architecture_->currentData().toString();
        debugger::Architecture arch = debugger::Architecture::x86_64;
        if (selected == "x86") arch = debugger::Architecture::x86;
        else if (selected == "arm64") arch = debugger::Architecture::arm64;

        const auto instructions = debugger::disassemble(bytes, arch, 0, 256);
        QString result = QString("Désassemblage %1 — %2\nMaximum : %3 octets, %4 instructions\n\n")
            .arg(QString::fromStdString(debugger::to_string(arch)))
            .arg(currentPath_).arg(static_cast<qulonglong>(maxBytes))
            .arg(static_cast<qulonglong>(256));
        for (const auto& instruction : instructions) {
            result += QString("%1  %2  %3 %4\n")
                .arg(static_cast<qulonglong>(instruction.address), 8, 16, QLatin1Char('0'))
                .arg(QString::fromStdString(instruction.bytes))
                .arg(QString::fromStdString(instruction.mnemonic))
                .arg(QString::fromStdString(instruction.operands));
        }
        if (instructions.empty())
            result += "Aucune instruction décodée. Vérifiez l'architecture sélectionnée et le début du fichier.";
        output_->setPlainText(result);
        status_->setText(QString("%1 instruction(s) décodée(s)").arg(static_cast<qulonglong>(instructions.size())));
    } catch (const std::exception& e) {
        QMessageBox::critical(this, "Disassembly failed", e.what());
    }
}
