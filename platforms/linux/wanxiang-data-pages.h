// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "desktop.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusReply>
#include <QFileDialog>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionComboBox>
#include <QStyle>
#include <QVBoxLayout>
#include <QFileInfo>
#include <QSignalBlocker>
#include <QPushButton>
#include <QSpinBox>
#include <QTimeEdit>
#include <QtConcurrentRun>
#include <cstdlib>
#include <functional>

namespace {
class SettingCombo final : public QComboBox {
  public:
    using QComboBox::QComboBox;

  protected:
    void paintEvent(QPaintEvent *event) override {
        QComboBox::paintEvent(event);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        const auto area =
            style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxArrow, this);
        const auto center = QPointF(area.center());
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPen stroke(palette().color(QPalette::ButtonText), 1.5);
        stroke.setCapStyle(Qt::RoundCap);
        stroke.setJoinStyle(Qt::RoundJoin);
        painter.setPen(stroke);
        QPainterPath chevron;
        chevron.moveTo(center + QPointF(-4, -2));
        chevron.lineTo(center + QPointF(0, 2));
        chevron.lineTo(center + QPointF(4, -2));
        painter.drawPath(chevron);
    }
};

QJsonObject desktopReply(const QByteArray &bytes) {
    auto value = QJsonDocument::fromJson(bytes);
    if (!value.isObject())
        return {{"error", QObject::tr("无法读取输入法返回的数据")}};
    return value.object();
}
QJsonObject davCall(const QByteArray &root, const char *op, const QJsonObject &params = {}) {
    char *response = WXWebDAV(root.constData(), op,
                              QJsonDocument(params).toJson(QJsonDocument::Compact).constData());
    auto result = desktopReply(response);
    std::free(response);
    return result;
}

class ResourcePage final : public QWidget {
    QJsonObject catalog;
    QComboBox *target = new SettingCombo;
    QComboBox *library = new SettingCombo;
    QLabel *hint = new QLabel;
    QVBoxLayout *items = new QVBoxLayout;
    QPushButton *add = new QPushButton(tr("导入并挂载"));
    QPushButton *link = new QPushButton(tr("挂载"));
    QPushButton *erase = new QPushButton(tr("删除文件"));
    std::function<void(QJsonObject)> submit;
    QJsonObject selection() const { return target->currentData().toJsonObject(); }
    QJsonObject asset() const { return library->currentData().toJsonObject(); }
    bool auxiliary() const { return selection()["kind"] == "AUXILIARY"; }
    bool same(const QJsonObject &b) const {
        return selection()["kind"] == b["kind"] && selection()["symbol"] == b["symbol"];
    }
    void actions() {
        bool used = false, attached = false;
        auto a = asset();
        for (auto value : catalog["bindings"].toArray()) {
            auto b = value.toObject();
            if (b["kind"] == a["kind"] && b["file"] == a["file"]) {
                used = true;
                if (same(b))
                    attached = true;
            }
        }
        erase->setEnabled(!a.isEmpty() && !used);
        erase->setToolTip(used ? tr("请先移除所有挂载，包括已停用的挂载") : QString());
        link->setEnabled(!attached && !a.isEmpty() && a["kind"] == selection()["kind"]);
        add->setEnabled(!selection().isEmpty());
    }
    void apply(QString action, QString file = {}, QStringList paths = {}) {
        auto request = selection();
        if (action == "delete") {
            request = {{"scheme", ""}, {"symbol", ""}, {"kind", asset()["kind"]}};
        }
        request["action"] = action;
        request["file"] = file;
        request["paths"] = QJsonArray::fromStringList(paths);
        submit(request);
    }
    void choose(const QString &file = {}) {
        const auto kind = selection()["kind"].toString();
        const auto filter = kind == "DICTIONARY" ? tr("词库 (*.dict.yaml)")
                            : auxiliary()        ? tr("辅助码 (*.yaml)")
                                                 : tr("复写数据 (*.txt)");
        QStringList paths;
        if (auxiliary() || !file.isEmpty()) {
            auto path = QFileDialog::getOpenFileName(this, tr("选择资源"), {}, filter);
            if (!path.isEmpty())
                paths << path;
        } else
            paths = QFileDialog::getOpenFileNames(this, tr("选择资源"), {}, filter);
        if (paths.isEmpty())
            return;
        if (!file.isEmpty() && QFileInfo(paths.first()).fileName() != file) {
            QMessageBox::warning(this, tr("重新导入"), tr("请选择同名文件 %1").arg(file));
            return;
        }
        for (auto v : catalog["assets"].toArray()) {
            const auto a = v.toObject();
            if (a["kind"] != selection()["kind"])
                continue;
            for (const auto &p : paths)
                if (QFileInfo(p).fileName() == a["file"].toString()) {
                    if (QMessageBox::question(this, tr("重新导入"),
                                              tr("将更新同名文件和引用它的所有挂载，继续吗？")) !=
                        QMessageBox::Yes)
                        return;
                    apply(file.isEmpty() ? "import" : "replace", file, paths);
                    return;
                }
        }
        apply("import", {}, paths);
    }
    void render() {
        while (auto child = items->takeAt(0)) {
            if (auto w = child->widget())
                w->deleteLater();
            delete child;
        }
        QString message = selection()["warning"].toString();
        if (message.isEmpty())
            message = selection().isEmpty() ? tr("请先启用并部署含词库资源的方案。")
                      : auxiliary()
                          ? tr("辅助码每次挂载一份。停用或移除后使用方案原有的辅助码。")
                          : tr("同名资源由方案共用。取消勾选可暂时停用，移除挂载后仍保留文件。");
        hint->setText(message);
        for (auto value : catalog["bindings"].toArray()) {
            auto b = value.toObject();
            if (!same(b))
                continue;
            auto file = b["file"].toString();
            auto row = new QWidget;
            auto layout = new QHBoxLayout(row);
            layout->setContentsMargins(0, 0, 0, 0);
            auto enabled = new QCheckBox(file);
            enabled->setToolTip(file);
            enabled->setMinimumWidth(72);
            enabled->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            enabled->setChecked(b["enabled"].toBool());
            auto replace = new QPushButton(tr("重新导入"));
            auto remove = new QPushButton(tr("移除挂载"));
            layout->addWidget(enabled, 1);
            layout->addWidget(replace);
            layout->addWidget(remove);
            items->addWidget(row);
            connect(enabled, &QCheckBox::clicked, this, [this, file, enabled](bool on) {
                enabled->setChecked(!on);
                apply(on ? "enable" : "disable", file);
            });
            connect(replace, &QPushButton::clicked, this, [this, file] { choose(file); });
            connect(remove, &QPushButton::clicked, this, [this, file] { apply("remove", file); });
        }
        actions();
    }

  public:
    explicit ResourcePage(std::function<void(QJsonObject)> save) : submit(std::move(save)) {
        setObjectName("settingsPane");
        target->setObjectName("resourceTarget");
        for (auto combo : {target, library}) {
            combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            combo->setMinimumContentsLength(8);
        }
        auto stack = new QVBoxLayout(this);
        stack->setContentsMargins(0, 0, 2, 0);
        stack->setSpacing(12);
        auto card = [stack](const QString &title) {
            auto frame = new QFrame;
            frame->setProperty("settingCard", true);
            auto box = new QVBoxLayout(frame);
            auto label = new QLabel(title);
            label->setProperty("sectionTitle", true);
            box->setContentsMargins(16, 12, 16, 16);
            box->setSpacing(10);
            box->addWidget(label);
            stack->addWidget(frame);
            return box;
        };
        library->setPlaceholderText(tr("暂无导入的文件"));
        target->setPlaceholderText(tr("暂无挂载位置"));
        auto first = card(tr("方案与挂载位置"));
        auto top = new QHBoxLayout;
        top->addWidget(target, 1);
        top->addWidget(add);
        first->addLayout(top);
        hint->setWordWrap(true);
        first->addWidget(hint);
        first->addLayout(items);
        auto second = card(tr("已导入的资源"));
        auto footer = new QHBoxLayout;
        footer->addWidget(library, 1);
        footer->addWidget(link);
        footer->addWidget(erase);
        second->addLayout(footer);
        stack->addStretch();
        connect(add, &QPushButton::clicked, this, [this] { choose(); });
        connect(link, &QPushButton::clicked, this,
                [this] { apply("attach", asset()["file"].toString()); });
        connect(erase, &QPushButton::clicked, this, [this] {
            auto file = asset()["file"].toString();
            if (QMessageBox::question(this, tr("删除导入文件"),
                                      tr("永久删除已导入的 %1？").arg(file)) == QMessageBox::Yes)
                apply("delete", file);
        });
        connect(target, &QComboBox::currentIndexChanged, this, [this] { render(); });
        connect(library, &QComboBox::currentIndexChanged, this, [this] { actions(); });
    }
    void load(const QJsonObject &value) {
        QSignalBlocker a(target), b(library);
        auto prior = selection(), old = asset();
        catalog = value;
        target->clear();
        library->clear();
        for (auto item : catalog["targets"].toArray()) {
            auto t = item.toObject();
            auto label = t["label"].toString();
            target->addItem(
                t["title"].toString() + "  ·  " +
                    (label == t["symbol"].toString() ? label : label + "  " + t["symbol"].toString()),
                t);
            if (t["symbol"] == prior["symbol"] && t["scheme"] == prior["scheme"])
                target->setCurrentIndex(target->count() - 1);
        }
        for (auto item : catalog["assets"].toArray()) {
            auto t = item.toObject();
            library->addItem(t["file"].toString(), t);
            if (t == old)
                library->setCurrentIndex(library->count() - 1);
        }
        if (target->count() && target->currentIndex() < 0)
            target->setCurrentIndex(0);
        if (library->count() && library->currentIndex() < 0)
            library->setCurrentIndex(0);
        render();
    }
};

class WebDavForm final : public QWidget {
    QCheckBox *enabled = new QCheckBox(tr("同步时使用 WebDAV"));
    QComboBox *protocol = new SettingCombo, *mode = new SettingCombo;
    QLineEdit *host = new QLineEdit, *folder = new QLineEdit, *account = new QLineEdit,
              *password = new QLineEdit;
    QSpinBox *port = new QSpinBox, *interval = new QSpinBox;
    QTimeEdit *time = new QTimeEdit;
    QLabel *status = new QLabel;
    QByteArray root;
    std::function<void()> changed, run;
    void send(bool test, bool now = false) {
        auto op = test ? "test" : (!enabled->isChecked() ? "disable" : "save");
        QJsonObject options{{"scheme", protocol->currentText()},
                            {"host", host->text().trimmed()},
                            {"folder", folder->text().trimmed()},
                            {"port", port->value()},
                            {"account", account->text().trimmed()},
                            {"password", password->text()},
                            {"enabled", enabled->isChecked()},
                            {"mode", mode->currentIndex()},
                            {"minutes", mode->currentIndex() == 2
                                            ? time->time().msecsSinceStartOfDay() / 60000
                                        : mode->currentIndex() == 1 ? interval->value()
                                                                    : 0}};
        auto watcher = new QFutureWatcher<QJsonObject>(this);
        setEnabled(false);
        status->setText(test ? tr("正在测试…") : tr("正在保存…"));
        connect(watcher, &QFutureWatcher<QJsonObject>::finished, this, [this, watcher, test, now] {
            auto response = watcher->result();
            watcher->deleteLater();
            setEnabled(true);
            if (response.contains("error")) {
                status->setText(response["error"].toString());
                return;
            }
            status->setText(test ? tr("连接成功") : tr("设置已保存"));
            if (!test) {
                password->clear();
                changed();
                if (now)
                    run();
            }
        });
        watcher->setFuture(
            QtConcurrent::run([path = root, op, options] { return davCall(path, op, options); }));
    }

  public:
    WebDavForm(std::function<void()> refresh, std::function<void()> sync)
        : changed(std::move(refresh)), run(std::move(sync)) {
        auto box = new QVBoxLayout(this);
        box->setContentsMargins(0, 0, 0, 0);
        box->addWidget(enabled);
        auto form = new QFormLayout;
        protocol->addItems({"https", "http"});
        host->setPlaceholderText("example.com");
        port->setButtonSymbols(QAbstractSpinBox::NoButtons);
        interval->setButtonSymbols(QAbstractSpinBox::NoButtons);
        time->setButtonSymbols(QAbstractSpinBox::NoButtons);
        port->setRange(1, 65535);
        port->setValue(5006);
        folder->setPlaceholderText("home/rime-sync");
        password->setEchoMode(QLineEdit::Password);
        password->setPlaceholderText(tr("留空沿用已保存的密码"));
        auto site = new QHBoxLayout;
        site->addWidget(protocol);
        site->addWidget(host, 1);
        form->addRow(tr("服务器"), site);
        form->addRow(tr("端口"), port);
        form->addRow(tr("远端相对目录"), folder);
        form->addRow(tr("账号"), account);
        form->addRow(tr("密码"), password);
        box->addLayout(form);
        auto row = new QHBoxLayout;
        auto test = new QPushButton(tr("测试连接")), save = new QPushButton(tr("保存")),
             syncNow = new QPushButton(tr("立即同步"));
        row->addStretch();
        row->addWidget(test);
        row->addWidget(save);
        row->addWidget(syncNow);
        box->addLayout(row);
        status->setWordWrap(true);
        box->addWidget(status);
        auto schedule = new QHBoxLayout;
        schedule->addWidget(new QLabel(tr("定时同步")));
        schedule->addStretch();
        mode->setObjectName("remoteSchedule");
        mode->addItems({tr("关闭"), tr("按间隔"), tr("每天")});
        interval->setRange(15, 1440);
        interval->setValue(60);
        interval->setSuffix(tr(" 分钟"));
        time->setDisplayFormat("HH:mm");
        time->setTime(QTime(9, 0));
        schedule->addWidget(mode);
        schedule->addWidget(interval);
        schedule->addWidget(time);
        box->addLayout(schedule);
        auto update = [this, syncNow] {
            mode->setEnabled(enabled->isChecked());
            syncNow->setEnabled(enabled->isChecked());
            interval->setVisible(enabled->isChecked() && mode->currentIndex() == 1);
            time->setVisible(enabled->isChecked() && mode->currentIndex() == 2);
        };
        connect(mode, &QComboBox::currentIndexChanged, this, update);
        connect(enabled, &QCheckBox::toggled, this, update);
        connect(test, &QPushButton::clicked, this, [this] { send(true); });
        connect(save, &QPushButton::clicked, this, [this] { send(false); });
        connect(syncNow, &QPushButton::clicked, this, [this] { send(false, true); });
        update();
    }
    void report(const QString &value) { status->setText(value); }
    void load(const QString &directory) {
        if (root == directory.toUtf8())
            return;
        root = directory.toUtf8();
        auto value = davCall(root, "load");
        if (value.contains("error")) {
            report(value["error"].toString());
            return;
        }
        if (value.isEmpty())
            return;
        protocol->setCurrentText(value["scheme"].toString());
        host->setText(value["host"].toString());
        folder->setText(value["folder"].toString());
        port->setValue(value["port"].toInt());
        account->setText(value["account"].toString());
        enabled->setChecked(value["enabled"].toBool());
        mode->setCurrentIndex(value["mode"].toInt());
        auto minutes = value["minutes"].toInt();
        if (mode->currentIndex() == 1)
            interval->setValue(minutes);
        if (mode->currentIndex() == 2)
            time->setTime(QTime(minutes / 60, minutes % 60));
    }
};
} // namespace
