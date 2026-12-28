#include "wanxiang-scheme-import.h"
#include "wanxiang-data-pages.h"
#include <QTextStream>

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QPromise>
#include <QColor>
#include <QComboBox>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <QScrollBar>
#include <QUrl>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMap>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyleHints>
#include <QStyleOptionComboBox>
#include <QTabBar>
#include <QSvgRenderer>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <memory>
#include <optional>
#include <utility>

struct SettingsSchema {
    QString id;
    QString label;
    bool enabled = false;
    bool deployed = false;
    bool operator==(const SettingsSchema &) const = default;
};

struct SettingChoice {
    QString value;
    QString label;
    bool selected = false;
};

enum SettingMode : qint32 { Boolean, Single, Multiple };

struct SettingGroup {
    QString id;
    QString label;
    qint32 mode = Single;
    bool fixed = false;
    QList<SettingChoice> choices;
};

struct FcitxConfigOption {
    QString id;
    QString type;
    QString label;
    QDBusVariant defaultValue;
    QVariantMap attributes;
};

struct FcitxConfigSection {
    QString name;
    QList<FcitxConfigOption> options;
};

Q_DECLARE_METATYPE(FcitxConfigOption)
Q_DECLARE_METATYPE(FcitxConfigSection)
Q_DECLARE_METATYPE(SettingsSchema)
Q_DECLARE_METATYPE(SettingChoice)
Q_DECLARE_METATYPE(SettingGroup)

QDBusArgument &operator<<(QDBusArgument &arg, const SettingsSchema &schema) {
    arg.beginStructure();
    arg << schema.id << schema.label << schema.enabled << schema.deployed;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg,
                                SettingsSchema &schema) {
    arg.beginStructure();
    arg >> schema.id >> schema.label >> schema.enabled >> schema.deployed;
    arg.endStructure();
    return arg;
}

QDBusArgument &operator<<(QDBusArgument &arg, const SettingChoice &choice) {
    arg.beginStructure();
    arg << choice.value << choice.label << choice.selected;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, SettingChoice &choice) {
    arg.beginStructure();
    arg >> choice.value >> choice.label >> choice.selected;
    arg.endStructure();
    return arg;
}

QDBusArgument &operator<<(QDBusArgument &arg, const SettingGroup &group) {
    arg.beginStructure();
    arg << group.id << group.label << group.mode << group.fixed << group.choices;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, SettingGroup &group) {
    arg.beginStructure();
    arg >> group.id >> group.label >> group.mode >> group.fixed >> group.choices;
    arg.endStructure();
    return arg;
}

QDBusArgument &operator<<(QDBusArgument &arg, const FcitxConfigOption &option) {
    arg.beginStructure();
    arg << option.id << option.type << option.label << option.defaultValue << option.attributes;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, FcitxConfigOption &option) {
    arg.beginStructure();
    arg >> option.id >> option.type >> option.label >> option.defaultValue >> option.attributes;
    arg.endStructure();
    return arg;
}

QDBusArgument &operator<<(QDBusArgument &arg, const FcitxConfigSection &section) {
    arg.beginStructure();
    arg << section.name << section.options;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, FcitxConfigSection &section) {
    arg.beginStructure();
    arg >> section.name >> section.options;
    arg.endStructure();
    return arg;
}

namespace {

const auto FcitxService = QStringLiteral("org.fcitx.Fcitx5");
const auto EnginePath = QStringLiteral("/wanxiang_ime");
const auto EngineInterface = QStringLiteral("org.fcitx.Fcitx.WanxiangIme1");
const auto SettingsService = QStringLiteral("org.wanxiang.IME.Settings");
const auto SettingsPath = QStringLiteral("/Settings");
const auto AddonConfigUri = QStringLiteral("fcitx://config/addon/wanxiang-ime");

constexpr std::array CommonSettings{
    QStringView(u"input_types"), QStringView(u"aux_types"),
    QStringView(u"direct_aux_mode"), QStringView(u"page_size"),
    QStringView(u"enable_correction"), QStringView(u"user_dict_mode"),
    QStringView(u"english_user_dict_mode"), QStringView(u"fuzzy_types")
};

int displayOrder(const QString &id) {
    return std::distance(CommonSettings.begin(),
                         std::find(CommonSettings.begin(), CommonSettings.end(), id));
}

struct SwitchColors {
    QColor offTrack;
    QColor onTrack;
    QColor offThumb;
    QColor onThumb;
    QColor focus;
};

class SettingSwitch final : public QCheckBox {
public:
    explicit SettingSwitch(const SwitchColors &colors) : colors_(colors) {
        setFixedSize(45, 28);
    }

protected:
    bool hitButton(const QPoint &position) const override {
        return rect().contains(position);
    }

    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool checked = isChecked();
        const QRectF track(2, 3, 41, 22);
        if (hasFocus() && isEnabled()) {
            painter.setPen(QPen(colors_.focus, 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(track.adjusted(-1.5, -1.5, 1.5, 1.5),
                                    12.5, 12.5);
        }
        painter.setPen(Qt::NoPen);
        if (!isEnabled()) {
            painter.setOpacity(0.55);
        }
        painter.setBrush(checked ? colors_.onTrack : colors_.offTrack);
        painter.drawRoundedRect(track, 11, 11);
        painter.setBrush(checked ? colors_.onThumb : colors_.offThumb);
        const auto x = checked ? track.right() - 11 : track.left() + 11;
        painter.drawEllipse(QPointF(x, track.center().y()), 7.5, 7.5);
    }

private:
    const SwitchColors &colors_;
};

bool sameControls(const SettingGroup &left, const SettingGroup &right) {
    return left.id == right.id && left.label == right.label &&
           left.mode == right.mode && left.fixed == right.fixed &&
           std::equal(left.choices.begin(), left.choices.end(),
                      right.choices.begin(), right.choices.end(),
                      [](const SettingChoice &a, const SettingChoice &b) {
                          return a.value == b.value && a.label == b.label;
                      });
}

// The timer and the two manual entry points launch the same short-lived
// worker. No network request runs on Fcitx's event loop.
class SyncWorker final : public QObject {
    Q_OBJECT
    QDBusConnection bus = QDBusConnection::sessionBus();
    QByteArray user;
    bool automatic, remote = false, merging = false;
    QString message;
    QDBusMessage call(const QString &method, const QVariantList &args = {}) {
        auto m = QDBusMessage::createMethodCall(FcitxService, EnginePath, EngineInterface, method);
        m.setArguments(args);
        return bus.call(m);
    }
    void finish(const QString &text, bool ok = false) {
        QTextStream(stdout) << text << Qt::endl;
        QCoreApplication::exit(ok ? 0 : 1);
    }
    void merge() {
        auto reply =
            call("ManageUserDictionary", {automatic ? "scheduled-sync" : "sync", QString(), QString()});
        if (reply.type() == QDBusMessage::ErrorMessage)
            finish(reply.errorMessage());
    }

  public:
    explicit SyncWorker(bool scheduled) : automatic(scheduled) {}
    void start() {
        if (!bus.registerService("org.wanxiang.IME.Sync"))
            return finish(tr("已有同步任务正在运行"));
        if (!bus.connect(FcitxService, EnginePath, EngineInterface, "MaintenanceFinished", this,
                         SLOT(done(bool))))
            return finish(tr("无法连接万象输入法"));
        QDBusReply<QStringList> paths = call("UserDataPaths");
        if (!paths.isValid() || paths.value().size() != 3)
            return finish(tr("请先启用万象输入法"));
        user = paths.value().first().toUtf8();
        auto value = davCall(user, "load");
        if (value.contains("error"))
            return finish(value["error"].toString());
        remote = value["enabled"].toBool();
        if (automatic && (!remote || !value["mode"].toInt()))
            return finish({}, true);
        QTimer::singleShot(600000, this, [this] { finish(tr("等待同步完成超时")); });
        merge();
    }
  private slots:
    void done(bool ok) {
        if (!ok)
            return finish(tr("本地同步失败"));
        if (!remote || merging)
            return finish(message.isEmpty() ? tr("本地同步完成") : message, true);
        const auto response = davCall(user, "sync");
        if (response.contains("error"))
            return finish(response["error"].toString());
        const int count = response["downloaded"].toInt();
        message = tr("同步完成，上传 %1 份，下载 %2 份").arg(response["uploaded"].toInt()).arg(count);
        if (!count)
            return finish(message, true);
        merging = true;
        merge();
    }
};

class SettingsWindow final : public QWidget {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.wanxiang.IME.Settings")

  public:
    explicit SettingsWindow(const QDBusConnection &bus) : bus_(bus) {
        setWindowTitle(tr("万象设置"));
        setObjectName(QStringLiteral("settingsWindow"));
        setWindowIcon(QIcon(QStringLiteral(":/settings/wanxiang.svg")));
        setMinimumSize(500, 460);
        resize(810, 686);

        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(25, 21, 25, 15);
        layout->setSpacing(14);

        auto *header = new QHBoxLayout;
        header->setSpacing(12);
        auto *brandTile = new QFrame;
        brandTile->setObjectName(QStringLiteral("brandTile"));
        auto *brandLayout = new QHBoxLayout(brandTile);
        brandLayout->setContentsMargins(7, 7, 7, 7);
        brand_ = new QLabel;
        brand_->setFixedSize(29, 29);
        brand_->setAlignment(Qt::AlignCenter);
        brandLayout->addWidget(brand_);
        header->addWidget(brandTile);
        auto *title = new QLabel(tr("万象设置"));
        title->setObjectName(QStringLiteral("settingsTitle"));
        header->addWidget(title, 1);
        reload_ = new QPushButton(tr("刷新"));
        reload_->setToolTip(tr("重新读取当前页面的设置"));
        header->addWidget(reload_);
        layout->addLayout(header);

        tabs_ = new QTabBar;
        tabs_->setObjectName(QStringLiteral("settingsTabs"));
        tabs_->setExpanding(false);
        tabs_->setDrawBase(false);
        tabs_->setAccessibleName(tr("设置页面"));
        tabs_->addTab(tr("输入方案"));
        tabs_->addTab(tr("通用设置"));
        tabs_->addTab(tr("用户词管理"));
        tabs_->addTab(tr("词库管理"));
        layout->addWidget(tabs_);

        auto *pages = new QStackedWidget;
        layout->addWidget(pages, 1);
        auto *schemaPage = new QWidget;
        auto *schemaLayout = new QVBoxLayout(schemaPage);
        schemaLayout->setContentsMargins(0, 0, 0, 0);
        schemaLayout->setSpacing(14);
        pages->addWidget(schemaPage);

        auto *tip = new QLabel(tr("勾选方案后点击部署。展开已部署的方案，可即时调整该方案的设置。"));
        tip->setProperty("secondaryText", true);
        tip->setWordWrap(true);
        auto *intro = new QHBoxLayout;
        intro->addWidget(tip, 1);
        model_ = new QPushButton(tr("下载语言模型"));
        intro->addWidget(model_);
        schemaLayout->addLayout(intro);
        connect(model_, &QPushButton::clicked, this, &SettingsWindow::downloadModel);
        scroll_ = makeScroll(QStringLiteral("settingsScroll"));
        schemaLayout->addWidget(scroll_, 1);

        auto *actions = new QHBoxLayout;
        openData_ = new QPushButton(tr("打开方案目录"));
        actions->addWidget(openData_);
        import_ = new QPushButton(tr("导入方案"));
        actions->addWidget(import_);
        connect(import_, &QPushButton::clicked, this, &SettingsWindow::importScheme);
        actions->addStretch(1);
        discard_ = new QPushButton(tr("取消修改"));
        actions->addWidget(discard_);
        deploy_ = new QPushButton(tr("部署"));
        deploy_->setObjectName(QStringLiteral("deploySchemas"));
        deploy_->setProperty("settingsPrimary", true);
        actions->addWidget(deploy_);
        schemaLayout->addLayout(actions);
        connect(openData_, &QPushButton::clicked, this, [this] {
            receive(engineCall(QStringLiteral("UserDataPaths")), [this](const QDBusPendingCall &call) {
                QDBusPendingReply<QStringList> paths(call);
                if (paths.isError() || paths.value().isEmpty() ||
                    !QDesktopServices::openUrl(QUrl::fromLocalFile(paths.value().first()))) {
                    notice(tr("无法打开方案目录。"));
                }
            });
        });
        connect(discard_, &QPushButton::clicked, this, [this] {
            enabled_ = applied_;
            notice({});
            renderCatalog();
        });
        connect(deploy_, &QPushButton::clicked, this, [this] {
            startMaintenance(QStringLiteral("DeploySchemas"), {enabled_}, tr("部署"));
        });
        pages->addWidget(createGeneralPage());
        pages->addWidget(createDictionaryPage());
        auto resources = makeScroll(QStringLiteral("resources"));
        resources_ = new ResourcePage([this](QJsonObject request) {
            startMaintenance("ApplyResource", {QString::fromUtf8(QJsonDocument(request).toJson(QJsonDocument::Compact))}, tr("更新挂载"));
        });
        resources->setWidget(resources_);
        pages->addWidget(resources);

        status_ = new QLabel;
        status_->setObjectName(QStringLiteral("settingsStatus"));
        status_->setWordWrap(true);
        status_->setMinimumHeight(19);
        layout->addWidget(status_);

        updateAppearance();
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
                this, &SettingsWindow::updateAppearance);
#endif

        connect(reload_, &QPushButton::clicked, this, &SettingsWindow::queueRefresh);
        connect(tabs_, &QTabBar::currentChanged, this, [this, pages](int page) {
            pages->setCurrentIndex(page);
            notice({});
            refreshTimer_.stop();
            refresh();
        });
        refreshTimer_.setSingleShot(true);
        refreshTimer_.setInterval(70);
        connect(&refreshTimer_, &QTimer::timeout, this,
                &SettingsWindow::refresh);
        auto *manager = new QDBusServiceWatcher(
            FcitxService, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(manager, &QDBusServiceWatcher::serviceOwnerChanged, this, [this] {
            if (!operation_.isEmpty()) {
                operation_.clear();
                setBusy(false);
                notice(tr("输入服务已重启，请检查操作结果。"));
            }
            queueRefresh();
        });
        bus_.connect(FcitxService, EnginePath, EngineInterface,
                     QStringLiteral("MaintenanceFinished"), this,
                     SLOT(maintenanceFinished(bool)));
        bus_.connect(FcitxService, EnginePath, EngineInterface,
                     QStringLiteral("RuntimeSettingsChanged"), this,
                     SLOT(onSchemaSettingsChanged()));

        placeholder(tr("正在读取输入方案…"));
        queueRefresh();
    }

public slots:
    Q_SCRIPTABLE void Activate() {
        if (isMinimized()) {
            showNormal();
        } else {
            show();
        }
        raise();
        activateWindow();
    }

protected:
    void closeEvent(QCloseEvent *event) override {
        if (downloadingModel_) {
            event->ignore();
            showMinimized();
        } else {
            QWidget::closeEvent(event);
        }
    }

    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        updateColumns();
    }

    bool event(QEvent *event) override {
        const bool handled = QWidget::event(event);
        if (brand_ && event->type() == QEvent::ApplicationPaletteChange) {
            updateAppearance();
        }
        return handled;
    }

private slots:
    void maintenanceFinished(bool success) {
        if (operation_.isEmpty()) {
            if (tabs_->currentIndex() != GeneralPage) {
                queueRefresh();
            }
            return;
        }
        const auto action = std::exchange(operation_, {});
        if (!success && action == tr("更新挂载")) {
            receive(engineCall("LastResourceResult"), [this](const QDBusPendingCall &call) {
                QDBusPendingReply<QString> reply(call);
                if (!reply.isError() && !reply.value().isEmpty())
                    notice(desktopReply(reply.value().toUtf8())["error"].toString());
            });
        }
        notice(success ? tr("%1完成").arg(action) : tr("%1失败，请检查文件与输入法日志。").arg(action));
        setBusy(false);
        queueRefresh();
    }

    void onSchemaSettingsChanged() {
        // A menu toggle only changes values in the open card. Discovery
        // scans the schema directories and is reserved for full refreshes.
        if (tabs_->currentIndex() == SchemePage && !expanded_.isEmpty() &&
            operation_.isEmpty() && !refreshTimer_.isActive() && !refreshPending_) {
            refreshOptionsOnly_ = true;
            refreshTimer_.start();
        }
    }

    void queueRefresh() {
        refreshOptionsOnly_ = false;
        if (busy_) {
            refreshPending_ = true;
        } else {
            refreshTimer_.start();
        }
    }

private:
    enum Page { SchemePage, GeneralPage, DictionaryPage, ResourcesPage };

    struct Control {
        SettingGroup setting;
        QWidget *field = nullptr;
        QComboBox *select = nullptr;
        QList<QAbstractButton *> checks;
    };

    struct GeneralControl {
        Control control;
        QString saved;
        QString defaultValue;
    };

    static QScrollArea *makeScroll(const QString &name) {
        auto *scroll = new QScrollArea;
        scroll->setObjectName(name);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->viewport()->setAutoFillBackground(false);
        return scroll;
    }

    void downloadModel() {
        if (busy_ || downloadingModel_ ||
            QMessageBox::question(this, tr("下载语言模型"),
                tr("下载官方 DLM 到用户目录，替换同名模型并自动部署？")) != QMessageBox::Yes)
            return;
        downloadingModel_ = true;
        model_->setEnabled(false);
        model_->setText(tr("正在连接…"));
        receive(engineCall("UserDataPaths"), [this](const QDBusPendingCall &call) {
            QDBusPendingReply<QStringList> paths(call);
            if (paths.isError() || paths.value().value(0).isEmpty())
                return finishModel(tr("未能读取输入法用户目录。"));
            auto *watcher = new QFutureWatcher<QJsonObject>(this);
            connect(watcher, &QFutureWatcherBase::progressValueChanged, this, [this](int value) {
                model_->setText(tr("下载中 %1%").arg(value));
            });
            connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
                const auto result = watcher->result();
                watcher->deleteLater();
                if (!result["downloaded"].toBool())
                    return finishModel(result["error"].toString(tr("模型下载失败。")));
                deployModel();
            });
            watcher->setFuture(QtConcurrent::run([user = paths.value().first().toUtf8()](QPromise<QJsonObject> &promise) {
                promise.setProgressRange(0, 100);
                auto report = [](int value, void *ctx) {
                    static_cast<QPromise<QJsonObject> *>(ctx)->setProgressValue(value);
                };
                char *response = WXDownloadModel(user.constData(), report, &promise);
                promise.addResult(desktopReply(response));
                std::free(response);
            }));
        });
    }

    void deployModel() {
        model_->setText(tr("等待部署…"));
        if (busy_ || QApplication::activeModalWidget()) {
            QTimer::singleShot(750, this, &SettingsWindow::deployModel);
            return;
        }
        startMaintenance("Redeploy", {}, tr("部署语言模型"));
    }

    void finishModel(const QString &error = {}) {
        downloadingModel_ = false;
        model_->setText(tr("下载语言模型"));
        model_->setEnabled(!busy_);
        if (!error.isEmpty()) notice(error);
    }

    void importScheme() {
        const auto folder = QFileDialog::getExistingDirectory(this, tr("选择含 .schema.yaml 的方案目录"));
        if (folder.isEmpty() ||
            QMessageBox::question(this, tr("导入方案"), tr("方案可能包含 Lua 脚本，请确认来源可信。只补充缺少的文件，已有文件保持原样。"),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            return;
        }
        setBusy(true);
        notice(tr("正在导入方案…"));
        receive(engineCall(QStringLiteral("UserDataPaths")), [this, folder](const QDBusPendingCall &call) {
            QDBusPendingReply<QStringList> paths(call);
            if (paths.isError() || paths.value().isEmpty()) {
                showReadError(paths.error());
                return;
            }
            auto count = std::make_shared<int>(-1);
            auto *worker = QThread::create([folder, destination = paths.value().first(), count] {
                *count = wanxiang::importScheme(folder, destination);
            });
            connect(worker, &QThread::finished, worker, &QObject::deleteLater);
            connect(worker, &QThread::finished, this, [this, count] {
                notice(*count < 0 ? tr("导入未完成，请检查方案目录、文件权限和符号链接。")
                                  : tr("已补充 %1 个文件，请勾选需要启用的方案。").arg(*count));
                readSchemas(true);
            });
            worker->start();
        });
    }

    void startMaintenance(const QString &method, const QVariantList &args, const QString &label) {
        if (busy_) {
            return;
        }
        operation_ = label;
        setBusy(true);
        notice(tr("正在%1…").arg(label));
        receive(engineCall(method, args), [this, label, method](const QDBusPendingCall &call) {
            if (method == "Redeploy") {
                if (call.error().name().endsWith(".Busy")) {
                    operation_.clear();
                    setBusy(false);
                    notice(tr("模型已下载，等待空闲后部署…"));
                    QTimer::singleShot(750, this, &SettingsWindow::deployModel);
                    return;
                }
                finishModel();
            }
            // The D-Bus method only starts the task. EVO reports its actual
            // result via MaintenanceFinished, including very fast failures.
            if (call.isError() && operation_ == label) {
                operation_.clear();
                notice(tr("未能启动%1，请检查配置和文件路径。").arg(label), call.error().message());
                setBusy(false);
            }
        });
    }

    void runSync() {
        auto process = new QProcess(this);
        setBusy(true);
        dav_->report(tr("正在同步…"));
        auto complete = [this, process] {
            QString value = QString::fromUtf8(process->readAllStandardOutput()).trimmed();
            if (value.isEmpty()) value = tr("无法完成同步，请检查输入服务。");
            dav_->report(value);
            notice(value);
            process->deleteLater();
            setBusy(false);
            queueRefresh();
        };
        connect(process, &QProcess::finished, this, complete);
        connect(process, &QProcess::errorOccurred, this, [complete](QProcess::ProcessError error){
            if (error == QProcess::FailedToStart) complete();
        });
        process->start(QCoreApplication::applicationFilePath(), {"--sync"});
    }

    QWidget *createDictionaryPage() {
        auto *scroll = makeScroll(QStringLiteral("dictionaryScroll"));
        auto *pane = new QWidget;
        pane->setObjectName(QStringLiteral("settingsPane"));
        auto *stack = new QVBoxLayout(pane);
        stack->setContentsMargins(0, 0, 2, 0);
        stack->setSpacing(14);
        auto *body = addCard(stack, tr("用户词典"));
        dictionaries_ = new SettingCombo;
        dictionaries_->setObjectName(QStringLiteral("userDictionary"));
        dictionaries_->setAccessibleName(tr("用户词典"));
        dictionaries_->setPlaceholderText(tr("暂无本地用户词典"));
        body->addWidget(dictionaries_);
        dictionaryActions_ = new QWidget;
        auto *actions = new QHBoxLayout(dictionaryActions_);
        actions->setContentsMargins(0, 12, 0, 10);
        const auto addAction = [this, actions](const QString &action, const QString &label) {
            auto *button = new QPushButton(label);
            button->setObjectName(QStringLiteral("dict_") + action);
            actions->addWidget(button);
            connect(button, &QPushButton::clicked, this, [this, action, label] {
                runDictionaryAction(action, label);
            });
        };
        addAction(QStringLiteral("backup"), tr("备份"));
        addAction(QStringLiteral("restore"), tr("恢复"));
        addAction(QStringLiteral("export"), tr("导出"));
        addAction(QStringLiteral("import"), tr("导入"));
        body->addWidget(dictionaryActions_);
        auto *note = new QLabel(tr("备份保存在同步目录的本机文件夹。恢复和导入会合并同名 .userdb.tsv 快照，操作期间输入会短暂停止。"));
        note->setProperty("secondaryText", true);
        note->setWordWrap(true);
        body->addWidget(note);

        auto *sync = addCard(stack, tr("本地同步"));
        syncActions_ = new QWidget;
        auto *grid = new QGridLayout(syncActions_);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setSpacing(10);
        grid->setColumnStretch(1, 1);
        syncPath_ = new QLabel;
        syncId_ = new QLabel;
        for (auto *value : {syncPath_, syncId_}) {
            value->setTextFormat(Qt::PlainText);
            value->setWordWrap(true);
            value->setTextInteractionFlags(Qt::TextSelectableByMouse);
            value->setMinimumWidth(1);
        }
        grid->addWidget(new QLabel(tr("同步目录")), 0, 0);
        grid->addWidget(syncPath_, 0, 1);
        grid->addWidget(new QLabel(tr("同步 ID")), 1, 0);
        grid->addWidget(syncId_, 1, 1);
        auto *changePath = new QPushButton(tr("更改路径"));
        auto *changeId = new QPushButton(tr("修改 ID"));
        auto *open = new QPushButton(tr("打开同步目录"));
        auto *run = new QPushButton(tr("立即同步"));
        run->setProperty("settingsPrimary", true);
        grid->addWidget(changePath, 0, 2);
        grid->addWidget(changeId, 1, 2);
        auto *bottom = new QHBoxLayout;
        bottom->addWidget(open);
        bottom->addStretch();
        bottom->addWidget(run);
        grid->addLayout(bottom, 2, 0, 1, 3);
        sync->addWidget(syncActions_);
        connect(open, &QPushButton::clicked, this, [this] {
            const auto path = syncPath_->text();
            if (path.isEmpty() || !QDir().mkpath(path) ||
                !QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
                notice(tr("无法打开同步目录。"));
            }
        });
        connect(run, &QPushButton::clicked, this, [this] {
            runSync();
        });
        connect(changePath, &QPushButton::clicked, this, [this] {
            const auto directory = QFileDialog::getExistingDirectory(this, tr("选择同步目录"), syncPath_->text());
            if (!directory.isEmpty() && directory != syncPath_->text() &&
                QMessageBox::question(this, tr("更改同步目录"),
                    tr("改用 %1 作为同步目录？原有文件保留在原处。").arg(directory)) == QMessageBox::Yes) {
                changeSyncLocation(directory, syncId_->text());
            }
        });
        connect(changeId, &QPushButton::clicked, this, [this] {
            bool ok = false;
            const auto id = QInputDialog::getText(this, tr("修改同步 ID"),
                tr("同步 ID 对应本机文件夹名。修改时一并重命名该文件夹。"),
                QLineEdit::Normal, syncId_->text(), &ok).trimmed();
            if (ok && id != syncId_->text()) {
                changeSyncLocation(syncPath_->text(), id);
            }
        });
        dav_ = new WebDavForm([this] { engineCall("ReloadSchedule"); }, [this] { runSync(); });
        addCard(stack, tr("WebDAV"))->addWidget(dav_);
        stack->addStretch(1);
        scroll->setWidget(pane);
        dictionaryPage_ = scroll;
        return scroll;
    }

    void readDictionaries(bool mayLoadAddon) {
        receive(engineCall(QStringLiteral("UserDataPaths")), [this, mayLoadAddon](const QDBusPendingCall &call) {
            const QDBusPendingReply<QStringList> reply(call);
            if (mayLoadAddon && reply.isError() && reply.error().type() == QDBusError::UnknownObject) {
                loadAddon();
                return;
            }
            const auto previous = dictionaries_->currentText();
            dictionaries_->clear();
            const bool valid = !reply.isError() && reply.value().size() == 3;
            syncActions_->setEnabled(valid);
            dav_->setEnabled(valid);
            if (valid) {
                const auto paths = reply.value();
                dav_->load(paths[0]);
                syncPath_->setText(paths[1]);
                syncId_->setText(paths[2]);
                const QDir user(paths[0]);
                const auto names = user.entryList({QStringLiteral("*.userdb")},
                    QDir::Dirs | QDir::NoSymLinks | QDir::NoDotAndDotDot | QDir::CaseSensitive, QDir::Name);
                for (const auto &name : names) {
                    dictionaries_->addItem(name.chopped(7));
                }
                const auto selected = dictionaries_->findText(previous);
                if (dictionaries_->count()) {
                    dictionaries_->setCurrentIndex(std::max(selected, 0));
                }
            } else {
                syncPath_->clear();
                syncId_->clear();
                notice(readError(reply.error()), reply.error().message());
            }
            dictionaryActions_->setEnabled(dictionaries_->count() > 0);
            dictionaries_->setEnabled(dictionaries_->count() > 0);
            setBusy(false);
        });
    }

    void changeSyncLocation(const QString &directory, const QString &id) {
        setBusy(true);
        receive(engineCall(QStringLiteral("ChangeSyncLocation"), {directory, id}),
                [this](const QDBusPendingCall &call) {
            notice(call.isError() ? tr("修改失败，请检查路径、ID 或同名目录。") : tr("已应用"),
                   call.error().message());
            readDictionaries(false);
        });
    }

    void runDictionaryAction(const QString &action, const QString &label) {
        const auto name = dictionaries_->currentText();
        const auto filename = name + QStringLiteral(".userdb.tsv");
        QString file;
        if (action == QStringLiteral("export")) {
            const auto dir = QFileDialog::getExistingDirectory(this, tr("导出 %1 到文件夹").arg(filename));
            if (dir.isEmpty()) {
                return;
            }
            file = QDir(dir).filePath(filename);
            if (QFile::exists(file)) {
                notice(tr("目标文件已存在，请选择其他文件夹。"));
                return;
            }
        } else if (action != QStringLiteral("backup")) {
            const bool restore = action == QStringLiteral("restore");
            file = QFileDialog::getOpenFileName(this, tr("选择 %1").arg(filename),
                restore ? syncPath_->text() : QString(), tr("用户词快照 (*.userdb.tsv)"));
            if (file.isEmpty()) {
                return;
            }
            if (QFileInfo(file).fileName() != filename) {
                notice(tr("请选择与当前词典同名的 %1。").arg(filename));
                return;
            }
            if (QMessageBox::question(this, label, tr("将 %1 合并到用户词典「%2」？").arg(file, name),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
                return;
            }
        }
        startMaintenance(QStringLiteral("ManageUserDictionary"), {action, name, file}, label);
    }

    QWidget *createGeneralPage() {
        auto *page = new QWidget;
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(14);
        generalScroll_ = makeScroll(QStringLiteral("generalSettingsScroll"));
        layout->addWidget(generalScroll_, 1);

        auto *actions = new QHBoxLayout;
        restoreGeneral_ = new QPushButton(tr("恢复默认"));
        restoreGeneral_->setObjectName(QStringLiteral("restoreGeneralSettings"));
        restoreGeneral_->setToolTip(tr("将本页设置恢复为默认值，点击应用后生效"));
        actions->addWidget(restoreGeneral_);
        actions->addStretch(1);

        applyGeneral_ = new QPushButton(tr("应用"));
        applyGeneral_->setObjectName(QStringLiteral("applyGeneralSettings"));
        applyGeneral_->setProperty("settingsPrimary", true);
        actions->addWidget(applyGeneral_);
        layout->addLayout(actions);

        connect(restoreGeneral_, &QPushButton::clicked, this, [this] {
            for (qsizetype index = 0; index < generalControls_.size(); ++index) {
                stageGeneralValue(index, generalControls_[index].defaultValue);
            }
            updateGeneralDraftStatus();
        });
        connect(applyGeneral_, &QPushButton::clicked, this, &SettingsWindow::applyGeneralSettings);
        updateGeneralButtons();
        return page;
    }

    void updateAppearance() {
        const auto desktop = QApplication::palette();
        bool dark = desktop.color(QPalette::Window).lightness() < 128;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        const auto scheme = QGuiApplication::styleHints()->colorScheme();
        dark = dark || scheme == Qt::ColorScheme::Dark;
#endif
        if (dark_ == dark) {
            return;
        }
        dark_ = dark;
        const QMap<QByteArray, QByteArray> colors{
            {"canvas", dark ? "#181818" : "#f5f5f5"},
            {"surface", dark ? "#232323" : "#ffffff"},
            {"field", dark ? "#292929" : "#fafafa"},
            {"ink", dark ? "#efefef" : "#202020"},
            {"muted", dark ? "#acacac" : "#646464"},
            {"border", dark ? "#454545" : "#dedede"},
            {"divider", dark ? "#3a3a3a" : "#eaeaea"},
            {"outline", dark ? "#777777" : "#999999"},
            {"hover", dark ? "#353535" : "#eeeeee"},
            {"disabled", dark ? "#262626" : "#f1f1f1"},
            {"focus", dark ? "#a3bdf7" : "#325b9a"},
            {"accent", dark ? "#eaeaea" : "#242424"},
            {"onAccent", dark ? "#202020" : "#ffffff"},
            {"success", dark ? "#83c6a8" : "#286649"},
        };

        const auto shade = [&](const QByteArray &role) {
            return QColor(QString::fromLatin1(colors.value(role)));
        };
        switchColors_ = {
            .offTrack = shade("muted"),
            .onTrack = shade("accent"),
            .offThumb = shade("surface"),
            .onThumb = shade("onAccent"),
            .focus = shade("focus"),
        };

        auto colorsForWidgets = desktop;
        colorsForWidgets.setColor(QPalette::Text, shade("ink"));
        colorsForWidgets.setColor(QPalette::ButtonText, shade("muted"));
        colorsForWidgets.setColor(QPalette::Base, shade("surface"));
        colorsForWidgets.setColor(QPalette::Mid, shade("outline"));
        colorsForWidgets.setColor(QPalette::Highlight, shade("accent"));
        colorsForWidgets.setColor(QPalette::HighlightedText, shade("onAccent"));
        colorsForWidgets.setColor(QPalette::Disabled, QPalette::ButtonText, shade("outline"));
        setPalette(colorsForWidgets);

        QFile sheet(QStringLiteral(":/settings/wanxiang-settings.qss"));
        if (sheet.open(QIODevice::ReadOnly)) {
            auto css = sheet.readAll();
            for (auto [name, value] : colors.asKeyValueRange()) {
                css.replace("@" + name + "@", value);
            }
            setStyleSheet(QString::fromUtf8(css));
        }

        const auto scale = brand_->devicePixelRatioF();
        QPixmap logo(brand_->size() * scale);
        logo.setDevicePixelRatio(scale);
        logo.fill(Qt::transparent);
        QSvgRenderer renderer(QStringLiteral(":/settings/wanxiang.svg"));
        QPainter painter(&logo);
        const QRect bounds(QPoint(0, 0), brand_->size());
        renderer.render(&painter, bounds);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(bounds, shade("ink"));
        painter.end();
        brand_->setPixmap(logo);
    }

    void updateColumns() {
        if (!overview_) {
            return;
        }
        const auto direction = width() >= 724 ? QBoxLayout::LeftToRight
                                               : QBoxLayout::TopToBottom;
        if (overview_->direction() != direction) {
            overview_->setDirection(direction);
        }
    }

    template <class Handler>
    void receive(const QDBusPendingCall &call, Handler handler) {
        auto *watch = new QDBusPendingCallWatcher(call, this);
        connect(watch, &QDBusPendingCallWatcher::finished, this,
                [handler = std::move(handler)](QDBusPendingCallWatcher *reply) {
                    handler(*reply);
                    reply->deleteLater();
                });
    }

    QDBusPendingCall engineCall(const QString &method,
                                const QVariantList &arguments = {}) {
        auto message = QDBusMessage::createMethodCall(
            FcitxService, EnginePath, EngineInterface, method);
        message.setArguments(arguments);
        return bus_.asyncCall(message);
    }

    QDBusPendingCall addonConfigCall(const QString &method,
                                    const QVariantList &arguments = {}) {
        auto message = QDBusMessage::createMethodCall(
            FcitxService, QStringLiteral("/controller"),
            QStringLiteral("org.fcitx.Fcitx.Controller1"), method);
        message.setArguments(QVariantList{AddonConfigUri} + arguments);
        return bus_.asyncCall(message);
    }

    void setBusy(bool busy) {
        busy_ = busy;
        tabs_->setEnabled(!busy);
        reload_->setEnabled(!busy);
        updateSchemaButtons();
        dictionaryPage_->setEnabled(!busy);
        resources_->setEnabled(!busy);
        for (auto *scroll : {scroll_, generalScroll_}) {
            if (auto *pane = scroll->widget()) {
                pane->setEnabled(!busy);
            }
        }
        updateGeneralButtons();
        if (!busy && std::exchange(refreshPending_, false)) {
            refreshTimer_.start();
        }
    }

    void notice(const QString &text, const QString &detail = {}) {
        status_->setText(text);
        status_->setToolTip(detail);
        const bool success = text == tr("已应用");
        if (status_->property("success").toBool() != success) {
            status_->setProperty("success", success);
            status_->style()->unpolish(status_);
            status_->style()->polish(status_);
        }
    }

    static QLabel *centeredMessage(const QString &text) {
        auto *label = new QLabel(text);
        label->setAlignment(Qt::AlignCenter);
        label->setWordWrap(true);
        return label;
    }

    void placeholder(const QString &text) {
        overview_ = nullptr;
        options_ = nullptr;
        catalog_.clear();
        scroll_->setWidget(centeredMessage(text));
        controls_.clear();
        shownSchema_.clear();
    }

    QString readError(const QDBusError &error) {
        if (error.name().endsWith(QStringLiteral(".Busy"))) {
            return tr("正在部署方案，请稍候。");
        }
        if (error.type() == QDBusError::ServiceUnknown || !bus_.isConnected()) {
            return tr("请启动 Fcitx5，再点击刷新。");
        }
        return tr("无法读取万象方案，请点击刷新重试。");
    }

    void showReadError(const QDBusError &error) {
        placeholder(readError(error));
        scroll_->widget()->setToolTip(error.message());
        notice({});
        setBusy(false);
    }

    void refresh() {
        if (busy_) {
            refreshPending_ = true;
            return;
        }
        setBusy(true);
        const bool optionsOnly = std::exchange(refreshOptionsOnly_, false);
        if (tabs_->currentIndex() == DictionaryPage) {
            readDictionaries(true);
        } else if (tabs_->currentIndex() == ResourcesPage) {
            receive(engineCall("ResourceCatalog"), [this](const QDBusPendingCall &call) {
                QDBusPendingReply<QString> reply(call);
                auto value = reply.isError() ? QJsonObject{} : desktopReply(reply.value().toUtf8());
                resources_->load(value);
                if (reply.isError() || value.contains("error"))
                    notice(reply.isError() ? reply.error().message() : value["error"].toString());
                setBusy(false);
            });
        } else if (tabs_->currentIndex() == GeneralPage) {
            readGeneralSettings();
        } else if (optionsOnly && options_) {
            readCurrentSchema();
        } else {
            readSchemas(true);
        }
    }

    void readSchemas(bool mayLoadAddon) {
        receive(engineCall(QStringLiteral("ListSchemaCatalog")),
                [this, mayLoadAddon](const QDBusPendingCall &call) {
            const QDBusPendingReply<QList<SettingsSchema>> reply(call);
            if (reply.isError()) {
                const auto error = reply.error();
                if (mayLoadAddon && (error.type() == QDBusError::UnknownObject ||
                                     error.type() == QDBusError::UnknownMethod)) {
                    loadAddon();
                } else {
                    showReadError(error);
                }
                return;
            }
            const auto items = reply.value();
            if (items.isEmpty()) {
                placeholder(tr("未发现可用方案。请将方案文件放入方案目录，再刷新列表。"));
                setBusy(false);
                return;
            }
            if (items == catalog_) {
                readCurrentSchema();
                return;
            }
            const bool dirty = enabled_ != applied_;
            catalog_ = items;
            applied_.clear();
            QStringList available;
            for (const auto &item : catalog_) {
                available.append(item.id);
                if (item.enabled) {
                    applied_.append(item.id);
                }
            }
            if (dirty) {
                enabled_.removeIf([&](const QString &id) { return !available.contains(id); });
            } else {
                enabled_ = applied_;
            }
            renderCatalog();
        });
    }

    void updateSchemaButtons() {
        discard_->setEnabled(!busy_ && enabled_ != applied_);
        deploy_->setEnabled(!busy_ && !catalog_.isEmpty() && !enabled_.isEmpty());
        openData_->setEnabled(!busy_);
        import_->setEnabled(!busy_);
        model_->setEnabled(!busy_ && !downloadingModel_);
    }

    void renderCatalog() {
        overview_ = nullptr;
        options_ = nullptr;
        controls_.clear();
        shownSchema_.clear();
        auto *pane = new QWidget;
        pane->setObjectName(QStringLiteral("settingsPane"));
        auto *stack = new QVBoxLayout(pane);
        stack->setContentsMargins(0, 0, 2, 0);
        stack->setSpacing(10);
        auto items = catalog_;
        std::stable_sort(items.begin(), items.end(), [this](const auto &a, const auto &b) {
            auto rank = [this](const QString &id) {
                const auto index = enabled_.indexOf(id);
                return index < 0 ? enabled_.size() : index;
            };
            return rank(a.id) < rank(b.id);
        });
        for (const auto &item : items) {
            const auto id = item.id;
            auto *card = new QFrame;
            card->setProperty("settingCard", true);
            auto *row = new QHBoxLayout(card);
            row->setContentsMargins(16, 12, 16, 12);
            auto *info = new QVBoxLayout;
            auto *check = new QCheckBox(item.label);
            check->setObjectName(QStringLiteral("enable_") + id);
            check->setProperty("schemaCheck", true);
            check->setChecked(enabled_.contains(id));
            info->addWidget(check);
            auto *detail = new QLabel(id);
            detail->setTextFormat(Qt::PlainText);
            detail->setProperty("secondaryText", true);
            detail->setWordWrap(true);
            info->addWidget(detail);
            row->addLayout(info, 1);
            connect(check, &QCheckBox::toggled, this, [this, id](bool on) {
                enabled_.removeAll(id);
                if (on) {
                    enabled_.append(id);
                }
                notice(enabled_.isEmpty() ? tr("至少启用一个输入方案。") : tr("点击部署使方案列表生效。"));
                renderCatalog();
            });
            stack->addWidget(card);
            if (!check->isChecked()) {
                continue;
            }
            check->setEnabled(enabled_.size() > 1);
            if (enabled_.first() == id) {
                auto *first = new QLabel(tr("首选方案"));
                first->setProperty("secondaryText", true);
                row->addWidget(first);
            } else {
                auto *first = new QPushButton(tr("设为首选"));
                first->setObjectName(QStringLiteral("first_") + id);
                row->addWidget(first);
                connect(first, &QPushButton::clicked, this, [this, id] {
                    enabled_.move(enabled_.indexOf(id), 0);
                    notice(tr("点击部署使排序生效。"));
                    renderCatalog();
                });
            }
            if (!item.deployed) {
                row->addWidget(new QLabel(tr("待部署")));
                continue;
            }
            const bool expanded = expanded_ == id;
            auto *more = new QPushButton(expanded ? tr("收起设置  ▴") : tr("更多设置  ▾"));
            more->setObjectName(QStringLiteral("expand_") + id);
            row->addWidget(more);
            connect(more, &QPushButton::clicked, this, [this, id, expanded] {
                expanded_ = expanded ? QString() : id;
                renderCatalog();
            });
            if (expanded) {
                options_ = new QVBoxLayout;
                stack->addLayout(options_);
            }
        }
        if (!options_) {
            expanded_.clear();
        }
        stack->addStretch(1);
        const int y = scroll_->verticalScrollBar()->value();
        if (auto *old = scroll_->takeWidget()) {
            old->deleteLater();
        }
        scroll_->setWidget(pane);
        scroll_->verticalScrollBar()->setValue(y);
        readCurrentSchema();
    }

    void showOptions(QWidget *widget) {
        if (options_->count() > 0) {
            auto *item = options_->takeAt(0);
            delete item->widget();
            delete item;
        }
        options_->addWidget(widget);
    }

    void loadAddon() {
        receive(addonConfigCall(QStringLiteral("GetConfig")), [this](const QDBusPendingCall &call) {
            if (call.isError()) {
                showReadError(call.error());
            } else {
                if (tabs_->currentIndex() == DictionaryPage) {
                    readDictionaries(false);
                } else {
                    readSchemas(false);
                }
            }
        });
    }

    void readCurrentSchema() {
        const auto schema = expanded_;
        if (!options_ || schema.isEmpty()) {
            setBusy(false);
            return;
        }
        setBusy(true);
        receive(engineCall(QStringLiteral("GetRuntimeSettings"), {schema}),
                [this, schema](const QDBusPendingCall &call) {
            const QDBusPendingReply<QList<SettingGroup>> reply(call);
            if (reply.isError()) {
                overview_ = nullptr;
                controls_.clear();
                shownSchema_.clear();
                showOptions(centeredMessage(readError(reply.error())));
                notice(tr("无法读取该方案的运行时设置。"), reply.error().message());
                setBusy(false);
                return;
            }
            auto groups = reply.value();
            std::stable_sort(groups.begin(), groups.end(),
                             [](const SettingGroup &a, const SettingGroup &b) {
                                 return displayOrder(a.id) < displayOrder(b.id);
                             });
            showGroups(schema, groups);
            setBusy(false);
        });
    }

    void readGeneralSettings(const QVariantMap &expected = {}) {
        receive(addonConfigCall(QStringLiteral("GetConfig")),
                [this, expected](const QDBusPendingCall &call) {
            const QDBusPendingReply<QDBusVariant, QList<FcitxConfigSection>> reply(call);
            if (reply.isError()) {
                generalControls_.clear();
                generalScroll_->setWidget(centeredMessage(
                    tr("无法读取万象通用设置。请确认 Fcitx5 已启动，再点击刷新。")));
                generalScroll_->widget()->setToolTip(reply.error().message());
                notice(expected.isEmpty() ? QString{} : tr("设置已提交，暂时无法确认结果。"));
            } else {
                const auto values = qdbus_cast<QVariantMap>(reply.argumentAt<0>().variant());
                showGeneralSettings(reply.argumentAt<1>(), values);
                if (expected.isEmpty()) {
                    updateGeneralDraftStatus();
                } else {
                    bool applied = true;
                    for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
                        if (values.value(it.key()).toString() != it.value().toString()) {
                            applied = false;
                            break;
                        }
                    }
                    notice(applied ? tr("已应用") : tr("部分设置与提交值不一致。"));
                }
            }
            setBusy(false);
        });
    }

    QString generalChoiceLabel(const QString &value, const QString &fallback) const {
        static const QMap<QString, QString> labels{
            {QStringLiteral("Do not show"), tr("关闭")},
            {QStringLiteral("Composing text"), tr("显示编辑文本")},
            {QStringLiteral("Commit preview"), tr("显示上屏预览")},
            {QStringLiteral("Follow Global Configuration"), tr("跟随 Fcitx5 设置")},
            {QStringLiteral("All"), tr("所有应用共享")},
            {QStringLiteral("Program"), tr("同一应用共享")},
            {QStringLiteral("No"), tr("每个输入框独立")},
            {QStringLiteral("Clear"), tr("清除输入")},
            {QStringLiteral("Commit raw input"), tr("上屏原始编码")},
            {QStringLiteral("Commit composing text"), tr("上屏编辑文本")},
            {QStringLiteral("Commit commit preview"), tr("上屏预览结果")},
        };
        return labels.value(value, fallback);
    }

    void showGeneralSettings(const QList<FcitxConfigSection> &sections, const QVariantMap &values) {
        QMap<QString, const FcitxConfigOption *> options;
        for (const auto &section : sections) {
            for (const auto &option : section.options) {
                options.insert(option.id, &option);
            }
        }

        auto *pane = new QWidget;
        pane->setObjectName(QStringLiteral("settingsPane"));
        auto *stack = new QVBoxLayout(pane);
        stack->setContentsMargins(0, 0, 2, 0);
        stack->setSpacing(14);
        generalControls_.clear();
        const auto staged = std::exchange(generalDraft_, {});

        const auto addSettings = [&](const QString &title,
                                     std::initializer_list<std::pair<QString, QString>> fields) {
            QVBoxLayout *body = nullptr;
            for (const auto &[id, label] : fields) {
                const auto *option = options.value(id);
                if (!option) {
                    continue;
                }

                GeneralControl entry;
                auto &setting = entry.control.setting;
                setting.id = id;
                setting.label = label;
                const auto initial = option->defaultValue.variant();
                entry.saved = values.value(id, initial).toString();
                entry.defaultValue = initial.toString();
                if (option->type == QStringLiteral("Boolean")) {
                    setting.mode = Boolean;
                    setting.choices = {{QStringLiteral("false"), {}}, {QStringLiteral("true"), {}}};
                    entry.saved = entry.saved.toLower();
                    entry.defaultValue = entry.defaultValue.toLower();
                } else if (option->type == QStringLiteral("Enum")) {
                    const auto items = qdbus_cast<QVariantMap>(option->attributes.value(QStringLiteral("Enum")));
                    const auto labels = qdbus_cast<QVariantMap>(option->attributes.value(QStringLiteral("EnumI18n")));
                    for (qsizetype row = 0; row < items.size(); ++row) {
                        const auto key = QString::number(row);
                        const auto value = items.value(key).toString();
                        if (!value.isEmpty()) {
                            setting.choices.append({value,
                                generalChoiceLabel(value, labels.value(key, value).toString())});
                        }
                    }
                }
                if (setting.choices.isEmpty()) {
                    continue;
                }

                if (!body) {
                    body = addCard(stack, title);
                }
                const auto index = generalControls_.size();
                generalControls_.append(std::move(entry));
                auto &saved = generalControls_.last();
                createScalarControl(saved.control, [this, index](const QString &value) {
                    stageGeneralValue(index, value);
                    updateGeneralDraftStatus();
                });
                addRow(body, saved.control);
                stageGeneralValue(index, staged.value(id, saved.saved).toString());
            }
        };

        addSettings(tr("预编辑"), {
            {QStringLiteral("PreeditMode"), tr("输入框内的预编辑")},
            {QStringLiteral("PreeditCursorPositionAtBeginning"), tr("预编辑光标固定在开头")},
        });
        addSettings(tr("输入状态"), {
            {QStringLiteral("InputState"), tr("共享中英文状态")},
            {QStringLiteral("SwitchInputMethodBehavior"), tr("切换输入法时")},
            {QStringLiteral("LatinModeNameFromSchema"), tr("使用方案的英文模式名称")},
        });
        if (generalControls_.isEmpty()) {
            stack->addWidget(centeredMessage(tr("当前版本暂无可修改的通用设置。")), 1);
        } else {
            stack->addStretch(1);
        }
        generalScroll_->setWidget(pane);
    }

    void stageGeneralValue(qsizetype index, const QString &value) {
        auto &entry = generalControls_[index];
        auto &setting = entry.control.setting;
        const auto available = std::any_of(setting.choices.begin(), setting.choices.end(),
                                           [&](const auto &choice) { return choice.value == value; });
        const auto &selected = available ? value : entry.saved;
        if (selected == entry.saved) {
            generalDraft_.remove(setting.id);
        } else {
            generalDraft_.insert(setting.id, selected);
        }
        for (auto &choice : setting.choices) {
            choice.selected = choice.value == selected;
        }
        updateControl(entry.control);
    }

    void updateGeneralButtons() {
        applyGeneral_->setEnabled(!busy_ && !generalControls_.isEmpty() && !generalDraft_.isEmpty());
        restoreGeneral_->setEnabled(!busy_ && std::any_of(
            generalControls_.begin(), generalControls_.end(), [this](const auto &entry) {
                return generalDraft_.value(entry.control.setting.id, entry.saved).toString() != entry.defaultValue;
            }));
    }

    void updateGeneralDraftStatus() {
        updateGeneralButtons();
        notice(generalDraft_.isEmpty() ? QString{} : tr("有未应用的更改"));
    }

    void applyGeneralSettings() {
        if (!applyGeneral_->isEnabled()) {
            return;
        }
        auto changes = generalDraft_;
        for (const auto &entry : generalControls_) {
            const auto &setting = entry.control.setting;
            if (setting.mode == Boolean && changes.contains(setting.id)) {
                changes[setting.id] = changes.value(setting.id).toString() == QStringLiteral("true")
                    ? QStringLiteral("True") : QStringLiteral("False");
            }
        }

        setBusy(true);
        notice(tr("正在应用…"));
        receive(addonConfigCall(QStringLiteral("SetConfig"), {QVariant::fromValue(QDBusVariant(changes))}),
                [this, changes](const QDBusPendingCall &call) {
            if (call.isError()) {
                notice(tr("通用设置未应用。"), call.error().message());
                setBusy(false);
                return;
            }
            readGeneralSettings(changes);
        });
    }

    void showGroups(const QString &schema, const QList<SettingGroup> &groups) {
        if (groups.isEmpty()) {
            overview_ = nullptr;
            controls_.clear();
            shownSchema_.clear();
            showOptions(centeredMessage(tr("此方案没有声明运行时设置。")));
            return;
        }
        if (schema == shownSchema_ &&
            std::equal(controls_.begin(), controls_.end(),
                       groups.begin(), groups.end(),
                       [](const Control &control, const SettingGroup &group) {
                           return sameControls(control.setting, group);
                       })) {
            for (qsizetype index = 0; index < groups.size(); ++index) {
                controls_[index].setting = groups[index];
                updateControl(controls_[index]);
            }
            return;
        }

        auto *pane = new QWidget;
        pane->setObjectName(QStringLiteral("settingsPane"));
        auto *stack = new QVBoxLayout(pane);
        stack->setContentsMargins(0, 0, 2, 0);
        stack->setSpacing(14);

        overview_ = new QBoxLayout(QBoxLayout::TopToBottom);
        overview_->setSpacing(14);
        stack->addLayout(overview_);
        updateColumns();

        QVBoxLayout *inputCard = nullptr;
        QVBoxLayout *candidateCard = nullptr;
        QVBoxLayout *otherCard = nullptr;
        controls_.clear();
        for (const auto &group : groups) {
            const auto index = controls_.size();
            controls_.append(Control{.setting = group});
            auto &control = controls_.last();
            createControl(control, index);

            const int order = displayOrder(group.id);
            if (group.mode == Multiple) {
                auto *card = addCard(stack, group.fixed
                    ? tr("%1（方案固定）").arg(group.label) : group.label);
                card->addWidget(control.field);
            } else if (order < 3) {
                if (!inputCard) {
                    inputCard = addCard(overview_, tr("拼音与辅助码"), 1);
                }
                addRow(inputCard, control);
            } else if (order < 7) {
                if (!candidateCard) {
                    candidateCard = addCard(overview_, tr("候选与学习"), 1);
                }
                addRow(candidateCard, control);
            } else {
                if (!otherCard) {
                    otherCard = addCard(stack, tr("其他设置"));
                }
                addRow(otherCard, control);
            }
            updateControl(control);
        }

        if (overview_->count() == 0) {
            stack->removeItem(overview_);
            delete overview_;
            overview_ = nullptr;
        }
        stack->addStretch(1);
        showOptions(pane);
        shownSchema_ = schema;
    }

    QVBoxLayout *addCard(QBoxLayout *parent, const QString &name, int stretch = 0) {
        auto *card = new QFrame;
        card->setProperty("settingCard", true);
        auto *layout = new QVBoxLayout(card);
        layout->setContentsMargins(16, 13, 16, 12);
        layout->setSpacing(9);
        auto *title = new QLabel(name);
        title->setProperty("sectionTitle", true);
        layout->addWidget(title);
        auto *body = new QVBoxLayout;
        body->setSpacing(0);
        layout->addLayout(body);
        layout->addStretch(1);
        parent->addWidget(card, stretch);
        return body;
    }

    void addRow(QVBoxLayout *body, const Control &control) {
        if (body->count() > 0) {
            auto *divider = new QFrame;
            divider->setProperty("settingDivider", true);
            divider->setFixedHeight(1);
            body->addWidget(divider);
        }

        auto *row = new QHBoxLayout;
        row->setSpacing(10);
        row->setContentsMargins(0, 6, 0, 6);
        auto *label = new QLabel(control.setting.label);
        label->setWordWrap(true);
        label->setBuddy(control.field);
        if (control.setting.fixed) {
            auto *description = new QVBoxLayout;
            description->setSpacing(2);
            description->addWidget(label);
            auto *fixed = new QLabel(tr("方案固定"));
            fixed->setProperty("secondaryText", true);
            description->addWidget(fixed);
            row->addLayout(description, 1);
        } else {
            row->addWidget(label, 1);
        }
        row->addWidget(control.field);
        body->addLayout(row);
    }

    void createControl(Control &control, qsizetype index) {
        const auto &group = control.setting;
        if (group.mode == Multiple) {
            if (group.choices.isEmpty()) {
                control.field = centeredMessage(tr("暂无可选项"));
                prepareField(control);
                return;
            }
            auto *box = new QWidget;
            auto *grid = new QGridLayout(box);
            grid->setContentsMargins(0, 2, 0, 1);
            grid->setSpacing(8);
            const QFontMetrics metrics(font());
            const bool longLabels = std::any_of(
                group.choices.begin(), group.choices.end(), [&](const auto &item) {
                    return metrics.horizontalAdvance(item.label) > 84;
                });
            const int columns = longLabels ? 2 : 4;
            for (const auto &item : group.choices) {
                auto *chip = new QPushButton(item.label);
                chip->setCheckable(true);
                chip->setProperty("settingChoice", true);
                const auto cell = control.checks.size();
                grid->addWidget(chip, cell / columns, cell % columns);
                control.checks.append(chip);
                connect(chip, &QPushButton::toggled, this, [this, index] {
                    QStringList values;
                    const auto &control = controls_[index];
                    for (qsizetype i = 0; i < control.checks.size(); ++i) {
                        if (control.checks[i]->isChecked()) {
                            values.append(control.setting.choices[i].value);
                        }
                    }
                    apply(index, values);
                });
            }
            for (int column = 0; column < columns; ++column) {
                grid->setColumnStretch(column, 1);
            }
            control.field = box;
        } else {
            createScalarControl(control, [this, index](const QString &value) {
                apply(index, {value});
            });
            return;
        }
        prepareField(control);
    }

    template <class Change>
    void createScalarControl(Control &control, Change change) {
        const auto &group = control.setting;
        if (group.mode == Boolean) {
            auto *toggle = new SettingSwitch(switchColors_);
            control.checks.append(toggle);
            control.field = toggle;
            connect(toggle, &QCheckBox::toggled, this, [change](bool value) {
                change(value ? QStringLiteral("true") : QStringLiteral("false"));
            });
        } else {
            auto *select = new SettingCombo;
            select->setMinimumWidth(142);
            select->setMaximumWidth(200);
            select->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            select->setMinimumContentsLength(9);
            select->setPlaceholderText(group.choices.isEmpty()
                ? tr("暂无可选项") : tr("未选择"));
            for (const auto &item : group.choices) {
                select->addItem(item.label, item.value);
            }
            control.select = select;
            control.field = select;
            connect(select, &QComboBox::activated, this, [change, select](int row) {
                change(select->itemData(row).toString());
            });
        }
        prepareField(control);
    }

    static void prepareField(const Control &control) {
        control.field->setObjectName(control.setting.id);
        control.field->setAccessibleName(control.setting.label);
        control.field->setEnabled(!control.setting.fixed && !control.setting.choices.isEmpty());
    }

    void updateControl(const Control &control) {
        const auto &group = control.setting;
        if (group.mode == Multiple) {
            for (qsizetype i = 0; i < control.checks.size(); ++i) {
                const QSignalBlocker blocker(control.checks[i]);
                control.checks[i]->setChecked(group.choices[i].selected);
            }
            return;
        }

        const auto selected = std::find_if(group.choices.begin(), group.choices.end(),
                                           [](const SettingChoice &item) { return item.selected; });
        if (control.select) {
            const QSignalBlocker blocker(control.select);
            control.select->setCurrentIndex(selected == group.choices.end()
                ? -1 : std::distance(group.choices.begin(), selected));
            return;
        }

        auto *toggle = control.checks.front();
        const QSignalBlocker blocker(toggle);
        const bool on = selected != group.choices.end() && selected->value == QStringLiteral("true");
        const bool valid = on || (selected != group.choices.end() && selected->value == QStringLiteral("false"));
        toggle->setChecked(on);
        toggle->setEnabled(valid && !group.fixed);
    }

    void apply(qsizetype index, const QStringList &values) {
        auto &control = controls_[index];
        QStringList previous;
        for (const auto &choice : control.setting.choices) {
            if (choice.selected) {
                previous.append(choice.value);
            }
        }
        if (busy_ || control.setting.fixed || shownSchema_.isEmpty() ||
            shownSchema_ != expanded_ || !enabled_.contains(shownSchema_) || previous == values) {
            return;
        }

        setBusy(true);
        notice(tr("正在应用…"));
        receive(engineCall(QStringLiteral("SetRuntimeSetting"),
                           {shownSchema_, control.setting.id, values}),
                [this, index](const QDBusPendingCall &call) {
            const QDBusPendingReply<SettingGroup> reply(call);
            auto &control = controls_[index];
            if (reply.isError()) {
                const auto error = reply.error();
                const bool partial = error.name().endsWith(QStringLiteral(".PartialUpdate"));
                notice(partial ? tr("部分会话未恢复，正在重新读取设置。")
                               : tr("这项设置未应用。"), error.message());
                refreshPending_ = refreshPending_ || partial;
            } else {
                notice(tr("已应用"));
                auto group = reply.value();
                if (!sameControls(control.setting, group)) {
                    readCurrentSchema();
                    return;
                }
                control.setting = std::move(group);
            }
            updateControl(control);
            setBusy(false);
        });
    }

    QDBusConnection bus_;
    QTimer refreshTimer_;
    QTabBar *tabs_ = nullptr;
    QList<SettingsSchema> catalog_;
    QStringList applied_;
    QStringList enabled_;
    QString expanded_;
    QVBoxLayout *options_ = nullptr;
    QPushButton *deploy_ = nullptr;
    QPushButton *discard_ = nullptr;
    QPushButton *openData_ = nullptr;
    QPushButton *import_ = nullptr;
    QPushButton *model_ = nullptr;
    bool downloadingModel_ = false;
    QString operation_;
    QWidget *dictionaryPage_ = nullptr;
    QComboBox *dictionaries_ = nullptr;
    ResourcePage *resources_ = nullptr;
    WebDavForm *dav_ = nullptr;
    QLabel *syncPath_ = nullptr;
    QLabel *syncId_ = nullptr;
    QWidget *dictionaryActions_ = nullptr;
    QWidget *syncActions_ = nullptr;
    QScrollArea *scroll_ = nullptr;
    QScrollArea *generalScroll_ = nullptr;
    QPushButton *reload_ = nullptr;
    QPushButton *restoreGeneral_ = nullptr;
    QPushButton *applyGeneral_ = nullptr;
    QLabel *brand_ = nullptr;
    QLabel *status_ = nullptr;
    QBoxLayout *overview_ = nullptr;
    std::optional<bool> dark_;
    SwitchColors switchColors_;
    QList<Control> controls_;
    QList<GeneralControl> generalControls_;
    QVariantMap generalDraft_;
    QString shownSchema_;
    bool busy_ = false;
    bool refreshPending_ = false;
    bool refreshOptionsOnly_ = false;
};

} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && (QByteArray(argv[1]) == "--sync" || QByteArray(argv[1]) == "--scheduled-sync")) {
        QCoreApplication app(argc, argv);
        SyncWorker worker(QByteArray(argv[1]) == "--scheduled-sync");
        QTimer::singleShot(0, &worker, &SyncWorker::start);
        return app.exec();
    }
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("wanxiang-settings"));
    app.setDesktopFileName(QStringLiteral("org.wanxiang.IME.Settings"));

    qDBusRegisterMetaType<SettingsSchema>();
    qDBusRegisterMetaType<SettingChoice>();
    qDBusRegisterMetaType<QList<SettingChoice>>();
    qDBusRegisterMetaType<SettingGroup>();
    qDBusRegisterMetaType<QList<SettingGroup>>();
    qDBusRegisterMetaType<QList<SettingsSchema>>();
    qDBusRegisterMetaType<FcitxConfigOption>();
    qDBusRegisterMetaType<QList<FcitxConfigOption>>();
    qDBusRegisterMetaType<FcitxConfigSection>();
    qDBusRegisterMetaType<QList<FcitxConfigSection>>();

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && !bus.registerService(SettingsService)) {
        const auto activate = QDBusMessage::createMethodCall(
            SettingsService, SettingsPath, SettingsService,
            QStringLiteral("Activate"));
        if (bus.call(activate, QDBus::Block, 2000).type() == QDBusMessage::ReplyMessage) {
            return 0;
        }
        if (!bus.registerService(SettingsService)) {
            return 1;
        }
    }

    SettingsWindow window(bus);
    if (bus.isConnected()) {
        bus.registerObject(SettingsPath, &window, QDBusConnection::ExportScriptableSlots);
    }
    window.Activate();
    return app.exec();
}

#include "wanxiang-settings.moc"
