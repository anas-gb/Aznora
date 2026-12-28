#include <QApplication>
#include <QClipboard>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QPalette>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSplitter>
#include <QStringList>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QWidget>

#include <utility>

namespace {

struct CommandResult {
    bool ok = false;
    QString output;
};

class StudioWindow final : public QMainWindow {
public:
    explicit StudioWindow(QString project_directory)
        : project_directory_(QFileInfo(std::move(project_directory)).canonicalFilePath()) {
        setWindowTitle(QStringLiteral("Aznora Studio"));
        resize(1280, 820);

        auto* root = new QWidget(this);
        auto* layout = new QVBoxLayout(root);
        auto* toolbar = new QHBoxLayout();
        auto* reload_button = new QPushButton(QStringLiteral("Reload documents"), root);
        auto* validate_button = new QPushButton(QStringLiteral("Validate project"), root);
        auto* save_button = new QPushButton(QStringLiteral("Apply validated JSON"), root);
        toolbar->addWidget(reload_button);
        toolbar->addWidget(validate_button);
        toolbar->addStretch();
        toolbar->addWidget(save_button);
        layout->addLayout(toolbar);

        auto* splitter = new QSplitter(root);
        documents_ = new QTreeWidget(splitter);
        documents_->setHeaderLabel(QStringLiteral("Project documents"));
        editor_ = new QPlainTextEdit(splitter);
        editor_->setPlaceholderText(QStringLiteral("Select a schema-registered JSON document."));
        splitter->addWidget(documents_);
        splitter->addWidget(editor_);
        splitter->setStretchFactor(1, 1);
        layout->addWidget(splitter, 3);

        auto* forge_title = new QLabel(QStringLiteral("Forge prompt and reviewed suggestion"), root);
        layout->addWidget(forge_title);
        auto* forge_splitter = new QSplitter(root);
        prompt_ = new QPlainTextEdit(forge_splitter);
        prompt_->setPlaceholderText(QStringLiteral("Describe the change you want to propose."));
        prompt_->setMaximumHeight(120);
        suggestion_ = new QPlainTextEdit(forge_splitter);
        suggestion_->setPlaceholderText(
            QStringLiteral("Paste a complete JSON document suggested by your AI provider."));
        suggestion_->setMaximumHeight(160);
        forge_splitter->addWidget(prompt_);
        forge_splitter->addWidget(suggestion_);
        layout->addWidget(forge_splitter);

        auto* forge_toolbar = new QHBoxLayout();
        auto* compose_button = new QPushButton(QStringLiteral("Compose constrained prompt"), root);
        auto* copy_button = new QPushButton(QStringLiteral("Copy prompt"), root);
        auto* apply_suggestion_button = new QPushButton(QStringLiteral("Validate and apply suggestion"), root);
        forge_toolbar->addWidget(compose_button);
        forge_toolbar->addWidget(copy_button);
        forge_toolbar->addStretch();
        forge_toolbar->addWidget(apply_suggestion_button);
        layout->addLayout(forge_toolbar);

        diagnostics_ = new QPlainTextEdit(root);
        diagnostics_->setReadOnly(true);
        diagnostics_->setMaximumHeight(140);
        diagnostics_->setPlaceholderText(QStringLiteral("Validation results and operation status."));
        layout->addWidget(diagnostics_);
        setCentralWidget(root);

        connect(reload_button, &QPushButton::clicked, this, [this] { reload_documents(); });
        connect(validate_button, &QPushButton::clicked, this, [this] { validate_project(); });
        connect(save_button, &QPushButton::clicked, this, [this] { apply_document(editor_->toPlainText()); });
        connect(compose_button, &QPushButton::clicked, this, [this] { compose_prompt(); });
        connect(copy_button, &QPushButton::clicked, this, [this] {
            QApplication::clipboard()->setText(prompt_->toPlainText());
            diagnostics_->setPlainText(QStringLiteral("Prompt copied. Review all AI output before applying it."));
        });
        connect(apply_suggestion_button, &QPushButton::clicked, this, [this] {
            apply_document(suggestion_->toPlainText());
        });
        connect(documents_, &QTreeWidget::currentItemChanged, this,
                [this](QTreeWidgetItem* item) { load_document(item); });

        if (project_directory_.isEmpty() || !QFileInfo(project_directory_).isDir()) {
            diagnostics_->setPlainText(QStringLiteral("Choose an existing project directory containing project.json."));
            return;
        }
        reload_documents();
        validate_project();
    }

private:
    CommandResult run_cli(const QStringList& arguments) const {
        QProcess process;
        process.setProgram(QStringLiteral(AZNORA_PYTHON_EXECUTABLE));
        process.setWorkingDirectory(project_directory_);
        QStringList command{QStringLiteral("-m"), QStringLiteral("tools.studio"),
                            project_directory_};
        command.append(arguments);
        process.start(QString::fromLocal8Bit(AZNORA_PYTHON_EXECUTABLE), command);
        if (!process.waitForStarted(5000) || !process.waitForFinished(30000)) {
            process.kill();
            process.waitForFinished();
            return {false, QStringLiteral("Could not run the Aznora authoring CLI.")};
        }
        const QString standard_output = QString::fromUtf8(process.readAllStandardOutput());
        const QString standard_error = QString::fromUtf8(process.readAllStandardError());
        const QString output = standard_output + standard_error;
        return {process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
                output.trimmed()};
    }

    void reload_documents() {
        const auto result = run_cli({QStringLiteral("list")});
        if (!result.ok) {
            diagnostics_->setPlainText(result.output);
            return;
        }
        documents_->clear();
        const auto names = result.output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const auto& name : names) {
            auto* item = new QTreeWidgetItem(QStringList{name});
            documents_->addTopLevelItem(item);
            item->setData(0, Qt::UserRole, name);
        }
        if (documents_->topLevelItemCount() > 0) {
            documents_->setCurrentItem(documents_->topLevelItem(0));
        }
    }

    void load_document(QTreeWidgetItem* item) {
        if (item == nullptr) {
            selected_document_.clear();
            editor_->clear();
            return;
        }
        const QString relative = item->data(0, Qt::UserRole).toString();
        const QFileInfo file(QDir(project_directory_).filePath(relative));
        const QString root = QDir::cleanPath(project_directory_);
        const QString absolute = file.canonicalFilePath();
        if (file.isSymLink() || absolute.isEmpty() || !file.isFile() ||
            !(absolute == root || absolute.startsWith(root + QDir::separator()))) {
            diagnostics_->setPlainText(QStringLiteral("Document path is invalid or escapes the project root."));
            return;
        }
        QFile input(absolute);
        if (!input.open(QIODevice::ReadOnly)) {
            diagnostics_->setPlainText(input.errorString());
            return;
        }
        selected_document_ = relative;
        editor_->setPlainText(QString::fromUtf8(input.readAll()));
    }

    void validate_project() {
        const auto result = run_cli({QStringLiteral("validate")});
        diagnostics_->setPlainText(result.output.isEmpty()
                                       ? (result.ok ? QStringLiteral("Project is valid.")
                                                    : QStringLiteral("Project validation failed."))
                                       : result.output);
    }

    void apply_document(const QString& json_document) {
        if (selected_document_.isEmpty()) {
            diagnostics_->setPlainText(QStringLiteral("Select a project document first."));
            return;
        }
        const auto result = run_cli({QStringLiteral("set"), selected_document_, QString{},
                                     QString::fromUtf8(json_document.toUtf8())});
        diagnostics_->setPlainText(result.output);
        if (result.ok) {
            editor_->setPlainText(json_document);
            validate_project();
        }
    }

    void compose_prompt() {
        if (selected_document_.isEmpty()) {
            diagnostics_->setPlainText(QStringLiteral("Select a project document first."));
            return;
        }
        const QString request = prompt_->toPlainText().trimmed();
        if (request.isEmpty()) {
            diagnostics_->setPlainText(QStringLiteral("Enter a requested change first."));
            return;
        }
        prompt_->setPlainText(
            QStringLiteral("Propose a complete replacement JSON object for %1. Treat the current "
                           "document as context. Request: %2\n\nCurrent document:\n%3\n\nReturn "
                           "only JSON. The Aznora schema validator is authoritative; do not claim "
                           "the result is valid.")
                .arg(selected_document_, request, editor_->toPlainText()));
        diagnostics_->setPlainText(
            QStringLiteral("Prompt composed for an external AI provider. Output remains untrusted "
                           "until schema and project validation pass."));
    }

    QString project_directory_;
    QString selected_document_;
    QTreeWidget* documents_ = nullptr;
    QPlainTextEdit* editor_ = nullptr;
    QPlainTextEdit* prompt_ = nullptr;
    QPlainTextEdit* suggestion_ = nullptr;
    QPlainTextEdit* diagnostics_ = nullptr;
};

void apply_dark_palette(QApplication& application) {
    QPalette palette;
    palette.setColor(QPalette::Window, QColor(35, 38, 43));
    palette.setColor(QPalette::WindowText, QColor(232, 234, 237));
    palette.setColor(QPalette::Base, QColor(24, 26, 30));
    palette.setColor(QPalette::AlternateBase, QColor(40, 43, 48));
    palette.setColor(QPalette::Text, QColor(232, 234, 237));
    palette.setColor(QPalette::Button, QColor(47, 51, 58));
    palette.setColor(QPalette::ButtonText, QColor(232, 234, 237));
    palette.setColor(QPalette::Highlight, QColor(46, 125, 190));
    palette.setColor(QPalette::HighlightedText, QColor(255, 255, 255));
    application.setPalette(palette);
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication application(argc, argv);
    apply_dark_palette(application);
    if (argc != 2) {
        QMessageBox::information(nullptr, QStringLiteral("Aznora Studio"),
                                 QStringLiteral("Usage: aznora_studio <project-directory>"));
        return 2;
    }
    StudioWindow window(QString::fromLocal8Bit(argv[1]));
    window.show();
    return application.exec();
}
