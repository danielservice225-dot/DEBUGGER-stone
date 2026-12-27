#include "main_window.hpp"
#include "debugger/binary_inspector.hpp"
#include "debugger/disassembler.hpp"
#include "debugger/hex_view.hpp"
#ifdef Q_OS_ANDROID
#include "android_local_debugger.hpp"
#endif
#ifndef Q_OS_ANDROID
#include "debug_adapter_client.hpp"
#include "debugger_panels.hpp"
#endif

#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QMenu>
#include <QToolButton>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent),
    architecture_(new QComboBox(this)),
    sections_(new QComboBox(this)),
    output_(new QPlainTextEdit(this)),
    status_(new QLabel("Prêt", this)) {
    setWindowTitle("DEBUGGER stone");
    resize(1000, 700);
    output_->setReadOnly(true);
    output_->setLineWrapMode(QPlainTextEdit::NoWrap);

    architecture_->addItem("x86 (32 bits)", "x86");
    architecture_->addItem("x64 (64 bits)", "x64");
    architecture_->addItem("ARM64", "arm64");
    sections_->setMinimumWidth(180);
    sections_->setEnabled(false);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    auto* tools = new QHBoxLayout();
    auto* disassembleButton = new QPushButton("Désassembler la section", central);
    auto* hexButton = new QPushButton("Vue hexadécimale", central);
    tools->addWidget(new QLabel("Architecture :", central));
    tools->addWidget(architecture_);
    tools->addWidget(new QLabel("Section :", central));
    tools->addWidget(sections_);
    tools->addWidget(disassembleButton);
    tools->addWidget(hexButton);
    auto* analysisButton = new QToolButton(central);
    analysisButton->setText("Analyse");
    analysisButton->setPopupMode(QToolButton::InstantPopup);
    auto* analysisMenu = new QMenu(analysisButton);
    analysisMenu->addAction("Extraire les chaînes", this, &MainWindow::showStrings);
    analysisMenu->addAction("Repérer les fonctions", this, &MainWindow::showFunctions);
    analysisMenu->addAction("Rechercher un motif d'octets", this, &MainWindow::searchPattern);
    analysisButton->setMenu(analysisMenu);
    tools->addWidget(analysisButton);
    layout->addLayout(tools);
    layout->addWidget(output_);
    setCentralWidget(central);

    auto* fileMenu = menuBar()->addMenu("&Fichier");
    auto* openAction = fileMenu->addAction("&Ouvrir...");
    auto* debugMenu = menuBar()->addMenu("&Débogage");
    auto* nativeDebuggerAction = debugMenu->addAction("Ouvrir x64dbg officiel (application externe)");
#ifdef Q_OS_ANDROID
    auto* localStart = debugMenu->addAction("Démarrer un processus de test local (ARM64)");
    connect(localStart, &QAction::triggered, this, [this] {
        QString error;
        if (!androidDebugger_.startProbe(error)) {
            QMessageBox::critical(this, "Démarrage du moteur local impossible", error);
            return;
        }
        std::uint64_t value = 0;
        if (!androidDebugger_.readProbeValue(value, error)) {
            QMessageBox::warning(this, "Lecture mémoire", error);
            return;
        }
        output_->appendPlainText(QString("Moteur ptrace ARM64 actif. PID=%1\\nAdresse de test=0x%2\\nValeur initiale=0x%3")
            .arg(androidDebugger_.pid())
            .arg(static_cast<qulonglong>(androidDebugger_.probeAddress()), 0, 16)
            .arg(static_cast<qulonglong>(value), 16, 16, QLatin1Char('0')));
        status_->setText("Processus local arrêté et contrôlé par ptrace");
    });
    auto* localRegisters = debugMenu->addAction("Lire les registres ARM64");
    connect(localRegisters, &QAction::triggered, this, [this] {
        QString error;
        const QString result = androidDebugger_.registers(error);
        if (!error.isEmpty()) QMessageBox::warning(this, "Registres indisponibles", error);
        else output_->setPlainText(result);
    });
    auto* localRead = debugMenu->addAction("Lire la mémoire de test");
    connect(localRead, &QAction::triggered, this, [this] {
        QString error;
        std::uint64_t value = 0;
        if (!androidDebugger_.readProbeValue(value, error)) QMessageBox::warning(this, "Lecture mémoire impossible", error);
        else output_->appendPlainText(QString("Mémoire [0x%1] = 0x%2")
            .arg(static_cast<qulonglong>(androidDebugger_.probeAddress()), 0, 16)
            .arg(static_cast<qulonglong>(value), 16, 16, QLatin1Char('0')));
    });
    auto* localWrite = debugMenu->addAction("Écrire la mémoire de test (avec vérification)");
    connect(localWrite, &QAction::triggered, this, [this] {
        bool ok = false;
        const QString text = QInputDialog::getText(this, "Écriture mémoire",
            "Nouvelle valeur 64 bits (hexadécimale, préfixe 0x facultatif) :",
            QLineEdit::Normal, "0xAABBCCDDEEFF0011", &ok).trimmed();
        if (!ok) return;
        bool parsed = false;
        QString digits = text;
        if (digits.startsWith("0x", Qt::CaseInsensitive)) digits.remove(0, 2);
        const auto value = digits.toULongLong(&parsed, 16);
        if (!parsed) {
            QMessageBox::warning(this, "Valeur invalide", "Saisissez un entier 64 bits valide.");
            return;
        }
        QString error;
        if (!androidDebugger_.writeProbeValue(value, error))
            QMessageBox::critical(this, "Écriture mémoire échouée", error);
        else
            output_->appendPlainText(QString("Écriture confirmée après relecture : 0x%1")
                .arg(value, 16, 16, QLatin1Char('0')));
    });
    auto* localStep = debugMenu->addAction("Pas à pas ARM64");
    connect(localStep, &QAction::triggered, this, [this] {
        QString error;
        if (!androidDebugger_.singleStep(error)) QMessageBox::warning(this, "Pas à pas impossible", error);
        else status_->setText("Processus arrêté après une instruction");
    });
    auto* localContinue = debugMenu->addAction("Continuer le processus local");
    connect(localContinue, &QAction::triggered, this, [this] {
        QString error;
        if (!androidDebugger_.continueExecution(error)) QMessageBox::warning(this, "Reprise impossible", error);
        else status_->setText("Processus local en exécution");
    });
    auto* localPause = debugMenu->addAction("Interrompre le processus local");
    connect(localPause, &QAction::triggered, this, [this] {
        QString error;
        if (!androidDebugger_.stop(error)) QMessageBox::warning(this, "Interruption impossible", error);
        else status_->setText("Processus local arrêté");
    });
    auto* localDetach = debugMenu->addAction("Détacher le processus local");
    connect(localDetach, &QAction::triggered, this, [this] {
        QString error;
        if (!androidDebugger_.detach(error)) QMessageBox::warning(this, "Détachement impossible", error);
        else status_->setText("Processus local détaché");
    });
#endif
#ifndef Q_OS_ANDROID
    debugAdapter_ = new DebugAdapterClient(this);
    new DebuggerPanels(debugAdapter_, this);
    connect(debugAdapter_, &DebugAdapterClient::outputLine, this, [this](const QString& line) {
        output_->appendPlainText(line);
    });
    connect(debugAdapter_, &DebugAdapterClient::stateChanged, status_, &QLabel::setText);
    auto* refreshRegistersAction = debugMenu->addAction("Actualiser les registres");
    connect(refreshRegistersAction, &QAction::triggered, debugAdapter_, &DebugAdapterClient::refreshRegisters);
    auto* androidAttachAction = debugMenu->addAction("Connecter un Android via ADB + LLDB...");
    connect(androidAttachAction, &QAction::triggered, this, [this] {
        const QString package = QInputDialog::getText(this, "Cible Android", "Nom du package (application debuggable) :").trimmed();
        if (package.isEmpty()) return;
        bool pidOk = false;
        const QString pid = QInputDialog::getText(this, "Processus Android", "PID (laisser vide pour détection automatique) :",
            QLineEdit::Normal, QString(), &pidOk).trimmed();
        if (!pidOk) return;
        bool portOk = false;
        const int port = QInputDialog::getInt(this, "Port ADB", "Port local / distant :", 5039, 1024, 65535, 1, &portOk);
        if (!portOk) return;
        const QString ndk = QFileDialog::getExistingDirectory(this, "Sélectionner le dossier racine du NDK (facultatif si l'archive inclut lldb-server)");
        const QString serial = QInputDialog::getText(this, "Appareil ADB", "Identifiant adb devices (laisser vide si un seul appareil) :").trimmed();
        bool pythonOk = false;
        const QString python = QInputDialog::getText(this, "Python 3", "Commande Python 3 (python, python3 ou chemin complet) :",
            QLineEdit::Normal, "python", &pythonOk).trimmed();
        if (!pythonOk || python.isEmpty()) return;
        const QString adapter = QInputDialog::getText(this, "LLDB-DAP", "Chemin ou commande lldb-dap de l'ordinateur :",
            QLineEdit::Normal, "lldb-dap").trimmed();
        if (adapter.isEmpty()) return;
        const QString symbols = QFileDialog::getOpenFileName(this, "Binaire ELF local pour les symboles (facultatif)");
        const QString script = QFileDialog::getOpenFileName(this, "Sélectionner android_lldb_attach.py",
            QDir::currentPath(), "Script Python (*.py);;Tous les fichiers (*)");
        if (script.isEmpty()) return;

        QStringList helperArguments{script, package, pid, QString::number(port)};
        if (!ndk.isEmpty()) helperArguments << "--ndk" << QDir::toNativeSeparators(ndk);
        if (!serial.isEmpty()) helperArguments << "--serial" << serial;

        QProcess helper;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        helper.setProcessEnvironment(environment);
        helper.setProcessChannelMode(QProcess::MergedChannels);
        helper.start(python, helperArguments);
        if (!helper.waitForStarted(5000) || !helper.waitForFinished(30000)) {
            helper.kill();
            helper.waitForFinished(3000);
            QMessageBox::critical(this, "Connexion Android impossible",
                "Le script ADB/LLDB n'a pas terminé dans le délai prévu. Vérifiez Bash, adb, le NDK et l'autorisation USB.");
            return;
        }
        const QString helperOutput = QString::fromUtf8(helper.readAll()).trimmed();
        output_->appendPlainText(helperOutput);
        if (helper.exitStatus() != QProcess::NormalExit || helper.exitCode() != 0) {
            QMessageBox::critical(this, "Connexion Android impossible",
                QString("Le démarrage ADB/LLDB a échoué (code %1).\n%2").arg(helper.exitCode()).arg(helperOutput));
            return;
        }
        if (!debugAdapter_->startRemote(adapter, "127.0.0.1", static_cast<quint16>(port), symbols))
            QMessageBox::critical(this, "Connexion LLDB impossible",
                "LLDB-DAP n'a pas pu démarrer la session distante. Vérifiez que lldb-dap de l'ordinateur est installé.");
    });
    auto* lldbLaunchAction = debugMenu->addAction("Démarrer un programme avec LLDB-DAP...");
    connect(lldbLaunchAction, &QAction::triggered, this, [this] {
        const QString adapter = QInputDialog::getText(this, "Adaptateur LLDB-DAP",
            "Chemin ou commande de l'adaptateur (ex. lldb-dap) :", QLineEdit::Normal,
            "lldb-dap");
        if (adapter.isEmpty()) return;
        QString target = currentPath_;
        if (target.isEmpty())
            target = QFileDialog::getOpenFileName(this, "Choisir le programme à déboguer");
        if (target.isEmpty()) return;
        output_->appendPlainText(QString("Démarrage LLDB-DAP : %1").arg(target));
        debugAdapter_->start(adapter, target);
    });
    auto addDebugAction = [debugMenu, this](const QString& label, auto callback) {
        auto* action = debugMenu->addAction(label);
        connect(action, &QAction::triggered, this, callback);
    };
    addDebugAction("Continuer (F5)", [this] { debugAdapter_->continueExecution(); });
    addDebugAction("Pause", [this] { debugAdapter_->pauseExecution(); });
    addDebugAction("Pas à pas principal (F10)", [this] { debugAdapter_->stepOver(); });
    addDebugAction("Pas à pas détaillé (F11)", [this] { debugAdapter_->stepInto(); });
    addDebugAction("Sortir de la fonction (Shift+F11)", [this] { debugAdapter_->stepOut(); });
    addDebugAction("Arrêter la session", [this] { debugAdapter_->stop(); });
#endif
    connect(nativeDebuggerAction, &QAction::triggered, this, &MainWindow::launchNativeDebugger);
    connect(openAction, &QAction::triggered, this, &MainWindow::openFile);
    connect(disassembleButton, &QPushButton::clicked, this, &MainWindow::disassembleFile);
    connect(hexButton, &QPushButton::clicked, this, &MainWindow::showHexView);
    statusBar()->addWidget(status_);
#ifdef Q_OS_ANDROID
    output_->setPlainText(
        "ÉTAT DU DÉBOGAGE ANDROID — NON VALIDÉ\n\n"
        "Compilation Android de ces modifications : NON TESTÉE.\n"
        "Lecture et écriture mémoire sur le téléphone : NON TESTÉES sur un appareil physique.\n"
        "Intégration Shizuku et débogage d'autres applications autorisées : À DÉVELOPPER.\n\n"
        "Le moteur ptrace local du menu Débogage est un prototype de test sur un processus enfant. "
        "Sa présence dans l'interface ne confirme ni sa compilation Android ni son fonctionnement sur le téléphone. "
        "Le débogage d'une autre application n'est pas disponible actuellement.\n\n"
        "Ouvrez un exécutable PE, ELF ou Mach-O pour afficher ses sections et son point d'entrée."
    );
    status_->setText("Android : fonctionnalités de débogage non validées");
#else
    output_->setPlainText("Ouvrez un exécutable PE, ELF ou Mach-O pour afficher ses sections et son point d'entrée.");
#endif
}

void MainWindow::openFile() {
    const auto path = QFileDialog::getOpenFileName(this, "Ouvrir un exécutable");
    if (path.isEmpty()) return;
    try {
        QFile input(path);
        if (!input.open(QIODevice::ReadOnly))
            throw std::runtime_error("Impossible d'ouvrir le fichier.");
        constexpr qint64 maxFileSize = 256LL * 1024LL * 1024LL;
        if (input.size() < 0 || input.size() > maxFileSize)
            throw std::runtime_error("Fichier trop volumineux pour cette version (limite : 256 Mio).");
        const QByteArray raw = input.readAll();
        if (input.error() != QFileDevice::NoError)
            throw std::runtime_error("Erreur pendant la lecture du fichier.");

        currentBytes_.assign(raw.begin(), raw.end());
        currentPath_ = path;
        parsed_ = debugger::ParsedBinary{};
        sections_->clear();
        sections_->setEnabled(false);

        QString details;
        try {
            parsed_ = debugger::parse_binary(currentBytes_);
            details += QString("Format : %1\nArchitecture : %2\n")
                .arg(QString::fromStdString(debugger::to_string(parsed_.format)))
                .arg(QString::fromStdString(debugger::to_string(parsed_.architecture)));
            details += parsed_.entry_point
                ? QString("Point d'entrée : 0x%1\n").arg(parsed_.entry_point, 0, 16)
                : QString("Point d'entrée : non défini\n");
            details += parsed_.entry_point_mapped
                ? QString("Position du point d'entrée dans le fichier : 0x%1\n").arg(parsed_.entry_file_offset, 0, 16)
                : QString("Point d'entrée : non associé à une section exécutable\n");
            details += QString("Sections exécutables : %1\n\n").arg(static_cast<qulonglong>(parsed_.sections.size()));

            for (std::size_t i = 0; i < parsed_.sections.size(); ++i) {
                const auto& section = parsed_.sections[i];
                sections_->addItem(QString("%1  (0x%2, %3 octets)")
                    .arg(QString::fromStdString(section.name))
                    .arg(section.virtual_address, 0, 16)
                    .arg(static_cast<qulonglong>(section.file_size)),
                    static_cast<int>(i));
                details += QString("%1 | offset fichier=0x%2 | adresse=0x%3 | taille=%4 octets\n")
                    .arg(QString::fromStdString(section.name))
                    .arg(section.file_offset, 0, 16)
                    .arg(section.virtual_address, 0, 16)
                    .arg(static_cast<qulonglong>(section.file_size));
            }
            sections_->setEnabled(!parsed_.sections.empty());
            if (parsed_.architecture_known) {
                const QString arch = parsed_.architecture == debugger::Architecture::x86 ? "x86" :
                    parsed_.architecture == debugger::Architecture::arm64 ? "arm64" : "x64";
                const int index = architecture_->findData(arch);
                if (index >= 0) architecture_->setCurrentIndex(index);
            }
        } catch (const std::exception& e) {
            details = QString("Analyse structurelle indisponible : %1\n").arg(e.what());
            details += "Le fichier est conservé pour la vue hexadécimale, mais aucun désassemblage de section ne sera proposé.\n";
        }

        output_->setPlainText(QString("Fichier : %1\nTaille : %2 octets\n\n%3")
            .arg(path).arg(static_cast<qulonglong>(currentBytes_.size())).arg(details));
        status_->setText("Fichier ouvert : " + path);
    } catch (const std::exception& e) {
        QMessageBox::critical(this, "Ouverture impossible", e.what());
    }
}

void MainWindow::showHexView() {
    if (currentBytes_.empty()) {
        QMessageBox::information(this, "Aucun fichier", "Ouvrez d'abord un fichier.");
        return;
    }
    QString result;
    constexpr std::size_t bytesPerLine = 16;
    const auto count = std::min<std::size_t>(currentBytes_.size(), 4096);
    for (std::size_t offset = 0; offset < count; offset += bytesPerLine) {
        result += QString("%1  ").arg(static_cast<qulonglong>(offset), 8, 16, QLatin1Char('0'));
        const auto end = std::min(count, offset + bytesPerLine);
        for (std::size_t i = offset; i < end; ++i)
            result += QString("%1 ").arg(currentBytes_[i], 2, 16, QLatin1Char('0'));
        result += '\n';
    }
    output_->setPlainText(result);
    status_->setText("Vue hexadécimale : " + currentPath_);
}

void MainWindow::disassembleFile() {
    if (currentBytes_.empty()) {
        QMessageBox::information(this, "Aucun fichier", "Ouvrez d'abord un fichier.");
        return;
    }
    const int selectedIndex = sections_->currentData().toInt();
    if (selectedIndex < 0 || static_cast<std::size_t>(selectedIndex) >= parsed_.sections.size()) {
        QMessageBox::information(this, "Aucune section", "Le fichier ne contient aucune section exécutable reconnue.");
        return;
    }
    try {
        const auto& section = parsed_.sections[static_cast<std::size_t>(selectedIndex)];
        if (section.file_offset > currentBytes_.size() ||
            section.file_size > currentBytes_.size() - section.file_offset)
            throw std::runtime_error("La section dépasse les limites du fichier.");
        constexpr std::uint64_t maxSectionBytes = 4ULL * 1024ULL * 1024ULL;
        const auto length = static_cast<std::size_t>(std::min(section.file_size, maxSectionBytes));
        const auto bytes = std::span<const std::uint8_t>(currentBytes_)
            .subspan(static_cast<std::size_t>(section.file_offset), length);
        debugger::Architecture arch = debugger::Architecture::x86_64;
        const auto selected = architecture_->currentData().toString();
        if (selected == "x86") arch = debugger::Architecture::x86;
        else if (selected == "arm64") arch = debugger::Architecture::arm64;

        const auto instructions = debugger::disassemble(bytes, arch, section.virtual_address, 4096);
        QString result = QString("Section : %1\nArchitecture : %2\nAdresse virtuelle : 0x%3\nOctets analysés : %4\nInstructions : %5\n\n")
            .arg(QString::fromStdString(section.name))
            .arg(QString::fromStdString(debugger::to_string(arch)))
            .arg(section.virtual_address, 0, 16)
            .arg(static_cast<qulonglong>(length))
            .arg(static_cast<qulonglong>(instructions.size()));
        for (const auto& instruction : instructions) {
            result += QString("%1  %2  %3 %4\n")
                .arg(instruction.address, 8, 16, QLatin1Char('0'))
                .arg(QString::fromStdString(instruction.bytes))
                .arg(QString::fromStdString(instruction.mnemonic))
                .arg(QString::fromStdString(instruction.operands));
        }
        if (instructions.empty())
            result += "Aucune instruction décodée pour cette architecture.";
        if (section.file_size > maxSectionBytes)
            result += "\nAffichage limité aux 4 premiers Mio de la section.";
        output_->setPlainText(result);
        status_->setText(QString("%1 instruction(s) décodée(s)").arg(static_cast<qulonglong>(instructions.size())));
    } catch (const std::exception& e) {
        QMessageBox::critical(this, "Désassemblage impossible", e.what());
    }
}

void MainWindow::showStrings() {
    if (currentBytes_.empty()) {
        QMessageBox::information(this, "Aucun fichier", "Ouvrez d'abord un fichier.");
        return;
    }
    const auto matches = debugger::find_strings(std::span<const std::uint8_t>(currentBytes_));
    QString result = QString("Chaînes ASCII trouvées : %1\\n\\n").arg(static_cast<qulonglong>(matches.size()));
    for (const auto& match : matches)
        result += QString("Offset 0x%1  %2\\n")
            .arg(match.where, 8, 16, QLatin1Char('0'))
            .arg(QString::fromStdString(match.text));
    output_->setPlainText(result);
    status_->setText(QString("%1 chaîne(s) trouvée(s)").arg(static_cast<qulonglong>(matches.size())));
}

void MainWindow::showFunctions() {
    if (currentBytes_.empty() || parsed_.sections.empty()) {
        QMessageBox::information(this, "Analyse indisponible", "Ouvrez un exécutable contenant une section reconnue.");
        return;
    }
    try {
        auto arch = parsed_.architecture;
        if (!parsed_.architecture_known) {
            const auto selected = architecture_->currentData().toString();
            arch = selected == "x86" ? debugger::Architecture::x86 :
                selected == "arm64" ? debugger::Architecture::arm64 : debugger::Architecture::x86_64;
        }
        const auto matches = debugger::find_functions(std::span<const std::uint8_t>(currentBytes_), parsed_, arch);
        QString result = QString("Cibles de fonctions détectées : %1\\n\\n").arg(static_cast<qulonglong>(matches.size()));
        for (const auto& match : matches)
            result += QString("Adresse virtuelle 0x%1  %2\\n")
                .arg(match.where, 8, 16, QLatin1Char('0'))
                .arg(QString::fromStdString(match.text));
        output_->setPlainText(result);
        status_->setText(QString("%1 cible(s) détectée(s)").arg(static_cast<qulonglong>(matches.size())));
    } catch (const std::exception& e) {
        QMessageBox::critical(this, "Analyse impossible", e.what());
    }
}

void MainWindow::searchPattern() {
    if (currentBytes_.empty()) {
        QMessageBox::information(this, "Aucun fichier", "Ouvrez d'abord un fichier.");
        return;
    }
    bool ok = false;
    const auto pattern = QInputDialog::getText(this, "Motif d'octets",
        "Saisissez des octets hexadécimaux (?? = octet quelconque) :",
        QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok) return;
    try {
        const auto matches = debugger::find_pattern(std::span<const std::uint8_t>(currentBytes_), pattern.toStdString());
        QString result = QString("Occurrences : %1\\nMotif : %2\\n\\n")
            .arg(static_cast<qulonglong>(matches.size())).arg(pattern);
        for (const auto& match : matches)
            result += QString("Offset fichier 0x%1\\n").arg(match.where, 8, 16, QLatin1Char('0'));
        output_->setPlainText(result);
        status_->setText(QString("%1 occurrence(s)").arg(static_cast<qulonglong>(matches.size())));
    } catch (const std::exception& e) {
        QMessageBox::warning(this, "Motif invalide", QString::fromUtf8(e.what()));
    }
}

void MainWindow::launchNativeDebugger() {
#ifdef Q_OS_WIN
    const QString appDirectory = QCoreApplication::applicationDirPath();
    const QString debuggerRoot = QDir(appDirectory).filePath("tools/x64dbg");
    QString debuggerPath;
    QDirIterator it(debuggerRoot, QStringList{"x64dbg.exe"}, QDir::Files, QDirIterator::Subdirectories);
    if (it.hasNext()) debuggerPath = it.next();
    if (debuggerPath.isEmpty()) {
        QMessageBox::warning(this, "x64dbg indisponible",
            "Le binaire x64dbg.exe est introuvable dans tools/x64dbg. "
            "Vérifiez que l'archive Windows contient l'artefact officiel complet.");
        return;
    }

    QStringList arguments;
    if (!currentPath_.isEmpty())
        arguments.push_back(QDir::toNativeSeparators(currentPath_));
    if (!QProcess::startDetached(debuggerPath, arguments, QFileInfo(debuggerPath).absolutePath())) {
        QMessageBox::critical(this, "Démarrage impossible",
            "Windows n'a pas pu démarrer le moteur x64dbg.");
        return;
    }
    status_->setText("x64dbg officiel lancé dans un processus séparé");
#else
    QMessageBox::information(this, "Moteur x64dbg",
        "x64dbg officiel est réservé à Windows. Utilisez LLDB-DAP pour le débogage natif sur cette plateforme.");
#endif
}
