#include "debugger_panels.hpp"
#include "debug_adapter_client.hpp"
#include <QDockWidget>
#include <QFileDialog>
#include <QMainWindow>
#include <QStatusBar>
#include <QAbstractItemView>
#include <QTableWidgetItem>
#include <QTableWidget>
#include <QHeaderView>
#include <QLineEdit>
#include <QPushButton>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QFileInfo>
#include <QInputDialog>
#include <QMessageBox>
#include <QRegularExpression>
#include <QJsonObject>
#include <QJsonArray>

DebuggerPanels::DebuggerPanels(DebugAdapterClient* client, QMainWindow* window)
    : QObject(window), client_(client), window_(window) {
    auto makeDock = [window](const QString& title, Qt::DockWidgetArea area) {
        auto* dock = new QDockWidget(title, window);
        dock->setAllowedAreas(Qt::AllDockWidgetAreas);
        window->addDockWidget(area, dock);
        return dock;
    };
    auto* regsDock = makeDock("Registres CPU", Qt::RightDockWidgetArea);
    registers_ = new QTableWidget(0, 3, regsDock);
    registers_->setHorizontalHeaderLabels({"Registre", "Valeur", "Type"});
    registers_->horizontalHeader()->setStretchLastSection(true);
    registers_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    regsDock->setWidget(registers_);
    auto* modulesDock = makeDock("Modules et bibliothèques", Qt::RightDockWidgetArea);
    modules_ = new QTableWidget(0, 4, modulesDock);
    modules_->setHorizontalHeaderLabels({"Nom", "Adresse", "Taille", "Symboles"});
    modules_->horizontalHeader()->setStretchLastSection(true);
    modules_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    modulesDock->setWidget(modules_);

    auto* disassemblyDock = makeDock("Désassemblage du processus", Qt::BottomDockWidgetArea);
    auto* disassemblyPanel = new QWidget(disassemblyDock);
    auto* disassemblyLayout = new QVBoxLayout(disassemblyPanel);
    auto* disassemblyButton = new QPushButton("Désassembler depuis le pointeur d'instruction", disassemblyPanel);
    auto* liveDisassembly = new QPlainTextEdit(disassemblyPanel);
    liveDisassembly->setReadOnly(true);
    liveDisassembly->setLineWrapMode(QPlainTextEdit::NoWrap);
    disassemblyLayout->addWidget(disassemblyButton);
    disassemblyLayout->addWidget(liveDisassembly);
    disassemblyDock->setWidget(disassemblyPanel);
    connect(disassemblyButton, &QPushButton::clicked, client_, &DebugAdapterClient::requestLiveDisassembly);
    connect(client_, &DebugAdapterClient::liveDisassemblyUpdated, liveDisassembly, [liveDisassembly](const QJsonArray& instructions) {
        QString output;
        for (const auto& value : instructions) {
            const QJsonObject instruction = value.toObject();
            const QString address = instruction.value("address").toString();
            const QString bytes = instruction.value("instructionBytes").toString();
            const QString text = instruction.value("instruction").toString();
            const QString symbol = instruction.value("symbol").toString();
            output += QString("%1  %-24 %2").arg(address, -18).arg(bytes, -24).arg(text);
            if (!symbol.isEmpty()) output += QString("  ; %1").arg(symbol);
            output += "\\n";
        }
        liveDisassembly->setPlainText(output.isEmpty()
            ? "Aucune instruction retournée. Vérifier la pause du processus et la capacité DAP supportsDisassembleRequest."
            : output);
    });

    auto* memoryDock = makeDock("Mémoire du processus", Qt::BottomDockWidgetArea);
    auto* memoryPanel = new QWidget(memoryDock);
    auto* memoryLayout = new QVBoxLayout(memoryPanel);
    auto* memoryTools = new QHBoxLayout;
    memoryAddress_ = new QLineEdit("0x0", memoryPanel);
    auto* readButton = new QPushButton("Lire 256 octets", memoryPanel);
    memoryWriteData_ = new QLineEdit(memoryPanel);
    memoryWriteData_->setPlaceholderText("Hex à écrire : 90 90");
    auto* writeButton = new QPushButton("Écrire", memoryPanel);
    auto* watchButton = new QPushButton("Watchpoint", memoryPanel);
    memoryTools->addWidget(new QLabel("Adresse :", memoryPanel));
    memoryTools->addWidget(memoryAddress_);
    memoryTools->addWidget(readButton);
    memoryTools->addWidget(memoryWriteData_);
    memoryTools->addWidget(writeButton);
    memoryTools->addWidget(watchButton);
    memory_ = new QPlainTextEdit(memoryPanel);
    memory_->setReadOnly(true);
    memoryLayout->addLayout(memoryTools);
    memoryLayout->addWidget(memory_);
    memoryDock->setWidget(memoryPanel);
    auto* bpDock = makeDock("Points d'arrêt source", Qt::BottomDockWidgetArea);
    auto* bpPanel = new QWidget(bpDock);
    auto* bpLayout = new QHBoxLayout(bpPanel);
    auto* toggleButton = new QPushButton("Ajouter / retirer", bpPanel);
    bpLayout->addWidget(toggleButton);
    bpDock->setWidget(bpPanel);

    connect(readButton, &QPushButton::clicked, this, [this] {
        client_->readMemory(memoryAddress_->text().trimmed(), 256);
    });
    connect(writeButton, &QPushButton::clicked, this, [this] {
        QString hex = memoryWriteData_->text();
        hex.remove(QRegularExpression(QStringLiteral("[^0-9A-Fa-f]")));
        if (hex.isEmpty() || (hex.size() % 2) != 0) { QMessageBox::warning(window_, "Écriture mémoire", "Saisir un nombre pair de chiffres hexadécimaux."); return; }
        const QByteArray bytes = QByteArray::fromHex(hex.toLatin1());
        if (bytes.isEmpty() || bytes.size() > 4096) { QMessageBox::warning(window_, "Écriture mémoire", "Taille autorisée : 1 à 4096 octets."); return; }
        if (QMessageBox::question(window_, "Confirmer", QString("Écrire %1 octet(s) à %2 ?").arg(bytes.size()).arg(memoryAddress_->text())) != QMessageBox::Yes) return;
        client_->writeMemory(memoryAddress_->text().trimmed(), bytes);
    });
    connect(watchButton, &QPushButton::clicked, this, [this] { client_->addHardwareWatchpoint(memoryAddress_->text().trimmed()); });
    connect(registers_, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        const QString name = registers_->item(row, 0) ? registers_->item(row, 0)->text() : QString();
        const QString current = registers_->item(row, 1) ? registers_->item(row, 1)->text() : QString();
        if (name.isEmpty()) return;
        bool ok = false;
        const QString value = QInputDialog::getText(window_, "Modifier registre", "Nouvelle valeur :", QLineEdit::Normal, current, &ok);
        if (ok && !value.trimmed().isEmpty()) client_->setRegisterValue(name, value.trimmed());
    });
    connect(client_, &DebugAdapterClient::memoryWriteCompleted, this, [this](const QString& address, bool success, const QString& message) {
        QMessageBox::information(window_, success ? "Écriture confirmée" : "Écriture refusée", QString("%1\n%2").arg(address, message));
        if (success) client_->readMemory(address, 256);
    });
    connect(client_, &DebugAdapterClient::registerWriteCompleted, window, [window](const QString& name, bool success, const QString& message) {
        window->statusBar()->showMessage(QString("%1 : %2").arg(name, message), 5000);
    });
    connect(toggleButton, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const int line = QInputDialog::getInt(window_, "Point d'arrêt", "Numéro de ligne source :", 1, 1, 1000000, 1, &ok);
        if (!ok) return;
        const QString path = QFileDialog::getOpenFileName(window_, "Choisir le fichier source");
        if (!path.isEmpty()) client_->toggleSourceBreakpoint(path, line);
    });
    connect(client_, &DebugAdapterClient::modulesUpdated, this, [this](const QJsonArray& values) {
        modules_->setRowCount(0);
        for (const auto& item : values) {
            const auto module = item.toObject();
            const int row = modules_->rowCount();
            modules_->insertRow(row);
            const QString name = module.value("name").toString();
            const QString address = module.value("addressRange").toString();
            const QString size = module.value("size").toVariant().toString();
            const QString symbols = module.value("symbolStatus").toString();
            modules_->setItem(row, 0, new QTableWidgetItem(name));
            modules_->setItem(row, 1, new QTableWidgetItem(address));
            modules_->setItem(row, 2, new QTableWidgetItem(size));
            modules_->setItem(row, 3, new QTableWidgetItem(symbols));
            modules_->item(row, 0)->setToolTip(module.value("path").toString());
        }
        modules_->setToolTip(QString("%1 module(s) signalé(s) par LLDB-DAP.").arg(values.size()));
    });
    connect(client_, &DebugAdapterClient::registersUpdated, this, [this](const QJsonArray& values) {
        registers_->setRowCount(0);
        for (const auto& item : values) {
            const auto v = item.toObject();
            const int row = registers_->rowCount();
            registers_->insertRow(row);
            registers_->setItem(row, 0, new QTableWidgetItem(v.value("name").toString()));
            registers_->setItem(row, 1, new QTableWidgetItem(v.value("value").toString()));
            registers_->setItem(row, 2, new QTableWidgetItem(v.value("type").toString()));
        }
        if (registers_->rowCount() == 0) registers_->setToolTip("Le moteur n'a pas fourni de variables de registre.");
    });
    connect(client_, &DebugAdapterClient::memoryUpdated, this, [this](const QString& address, const QByteArray& bytes, bool success) {
        if (!success) { memory_->setPlainText("Lecture mémoire indisponible : processus non arrêté ou adresse refusée."); return; }
        QString out = QString("Adresse %1 — %2 octets lus\n").arg(address).arg(bytes.size());
        for (int i = 0; i < bytes.size(); i += 16) {
            out += QString("%1  ").arg(i, 4, 16, QLatin1Char('0'));
            const int end = qMin(i + 16, bytes.size());
            for (int j = i; j < end; ++j) out += QString("%1 ").arg(static_cast<unsigned char>(bytes[j]), 2, 16, QLatin1Char('0'));
            out += " |";
            for (int j = i; j < end; ++j) { const unsigned char c = static_cast<unsigned char>(bytes[j]); out += (c >= 32 && c < 127) ? QChar(c) : QChar('.'); }
            out += "|\n";
        }
        memory_->setPlainText(out);
    });
    connect(client_, &DebugAdapterClient::breakpointUpdated, window_, [window](const QString& text) {
        window->statusBar()->showMessage(text, 5000);
    });
}
