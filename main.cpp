// Copyright (c) 2027 Nortonqq (https://github.com/norton42qq)
// NorthVR source code is published under the MIT License. See LICENSE.
// SPDX-License-Identifier: MIT

#include "accounts.h"
#include "diagnostics.h"
#include "headset.h"
#include "instances.h"
#include "journal.h"
#include "preferences.h"
#include "skins.h"
#include <KColorScheme>
#include <KSharedConfig>
#include <QtConcurrent>
#include <QtWidgets>
#include <future>
#include <optional>
static const S clientId =
    QStringLiteral("df6f00e3-d102-4980-a88b-504e8dc56477");
QPalette systemPalette;
class SymbolEngine final : public QIconEngine {
  S name;

public:
  explicit SymbolEngine(S n) : name(n) {}
  QIconEngine *clone() const override { return new SymbolEngine(name); }
  QPixmap pixmap(const QSize &size, QIcon::Mode mode,
                 QIcon::State state) override {
    auto pix = QIcon(":/breeze/icons/" + name + ".svg")
                   .pixmap(size, QIcon::Normal, state);
    if (pix.isNull())
      return pix;
    QPainter painter(&pix);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    auto group =
        mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active;
    painter.fillRect(pix.rect(), QApplication::palette().color(
                                     group, mode == QIcon::Selected
                                                ? QPalette::HighlightedText
                                                : QPalette::WindowText));
    return pix;
  }
  void paint(QPainter *p, const QRect &r, QIcon::Mode mode,
             QIcon::State state) override {
    auto pm = pixmap(r.size() * p->device()->devicePixelRatioF(), mode, state);
    p->drawPixmap(r, pm);
  }
};
QIcon symbolIcon(S name) { return QIcon(new SymbolEngine(name)); }
void applyTheme(S name) {
  if (name != "Breeze Light" && name != "Breeze Dark")
    name = "system";
  S file =
      QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                             "color-schemes/" + name.remove(' ') + ".colors");
  auto colors =
      (file.isEmpty()
           ? systemPalette
           : KColorScheme::createApplicationPalette(
                 KSharedConfig::openConfig(file, KConfig::SimpleConfig)));
  QApplication::setPalette(colors);
  for (auto w : QApplication::topLevelWidgets())
    w->setPalette(colors);
}
struct Window : QWidget {
  Language &translations;
  QSettings &settings;
  QComboBox users;
  QTreeWidget versions;
  QList<Version> templates;
  QLineEdit *filter = new QLineEdit;
  QPushButton sign, createInstance, deleteInstance, play, refresh, cancel,
      preferences;
  QToolButton folders, edit;
  QPushButton logs;
  QNetworkAccessManager avatars;
  QHash<S, QIcon> faces;
  QElapsedTimer played;
  QTimer playTimer;
  S running;
  qint64 baseTime = 0;
  static S duration(qint64 seconds) {
    return S("%1:%2:%3")
        .arg(seconds / 3600)
        .arg(seconds / 60 % 60, 2, 10, QChar('0'))
        .arg(seconds % 60, 2, 10, QChar('0'));
  }
  static S timeKey(S dir) { return "playSeconds/" + QFileInfo(dir).fileName(); }
  void tick(bool finish) {
    if (!played.isValid())
      return;
    qint64 total = baseTime + played.elapsed() / 1000;
    for (int i = 0; i < list.size(); ++i)
      if (list.at(i).dir() == running)
        versions.topLevelItem(i)->setText(3, duration(total));
    if (finish ||
        settings.value(timeKey(running)).toLongLong() / 30 != total / 30) {
      settings.setValue(timeKey(running), total);
      settings.sync();
    }
    if (finish) {
      played.invalidate();
      playTimer.stop();
    }
  }
  void setHead(S id, QImage skin) {
    if (!sessions.contains(id))
      return;
    auto icon = QIcon(headPixmap(skin, sessions.value(id).name));
    faces.insert(id, icon);
    if (account.id == id && users.count())
      users.setItemIcon(0, icon);
  }
  void fetchHead(const Account &a) {
    if (a.skin.isEmpty() || faces.contains(a.id))
      return;
    auto reply = avatars.get(QNetworkRequest(QUrl(a.skin)));
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, id = a.id, url = a.skin] {
              reply->deleteLater();
              if (reply->error() || sessions.value(id).skin != url ||
                  faces.contains(id))
                return;
              auto img = skinImage(reply->readAll());
              if (!img.isNull())
                setHead(id, img);
            });
  }
  void showSkins(Account a) {
    SkinDialog dialog(this, a);
    dialog.changed = [this, id = a.id](QImage img) { setHead(id, img); };
    dialog.exec();
  }
  void editVersion() {
    if (busy || current() < 0)
      return;
    const int row = current();
    const auto old = list.at(row);
    try {
      auto next =
          Instances::prompt(this, templates, list, settings, old.id, &old);
      if (!next)
        return;
      list[row] = *next;
      settings.setValue("choiceDir", next->dir());
      filter->clear();
      showRows(next->dir());
      status.setText(Text::tr("Настройки сборки сохранены."));
    } catch (const S &e) {
      status.setText(e);
    }
  }
  QLabel status, title, details;
  bool minimizedByLauncher = false;
  QProgressBar progress;
  Account account;
  QMap<S, Account> sessions;
  S legacyId() const { return settings.value("legacyAccount").toString(); }
  QList<Version> list;
  QProcess game;
  QTimer timer;
  qint64 retryAt = 0;
  bool busy = false;
  std::atomic_bool canceled = false;
  void ui(std::function<void()> f) {
    QMetaObject::invokeMethod(this, f, Qt::QueuedConnection);
  }
  void state() {
    bool ready =
        !busy && versions.indexOfTopLevelItem(versions.currentItem()) >= 0;
    preferences.setEnabled(!busy);
    filter->setEnabled(!busy);

    progress.setVisible(busy && game.state() == QProcess::NotRunning);
    edit.setEnabled(ready);
    logs.setEnabled(current() >= 0);
    for (QWidget *w : QList<QWidget *>{&versions, &refresh, &sign})
      w->setEnabled(!busy);
    createInstance.setEnabled(!busy && !templates.isEmpty());
    deleteInstance.setEnabled(ready);
    bool installed = ready && Instances::installed(list.at(current()));
    play.setEnabled(ready && (account.active() || !installed));
    play.setText(!installed && ready
                     ? (account.active() ? Text::tr("Установить и играть")
                                         : Text::tr("Установить"))
                     : Text::tr("Играть"));
    users.setEnabled(!busy && account.active());
    progress.setRange(0, busy ? 0 : 1);
    progress.setValue(0);
  }
  void profiles() {
    users.clear();
    sign.setIcon(symbolIcon("system-users"));
    sign.setText(Text::tr("Аккаунты"));
    if (account.active()) {
      users.addItem(
          faces.value(account.id, QIcon(headPixmap({}, account.name))),
          account.name + "   ·   Microsoft");
      for (auto name : settings.value("offline/" + account.id).toStringList())
        users.addItem(QIcon(headPixmap({}, name)),
                      name + "   ·   " + Text::tr("Офлайн"), name);
      auto chosen = settings.value("chosenProfile/" + account.id).toString();
      users.setCurrentIndex(qMax(0, users.findData(chosen)));
    } else
      users.addItem(Text::tr("Нет активного аккаунта"));
    state();
  }
  void work(std::function<void(Net &)> fn) {
    busy = true;
    canceled = false;
    cancel.show();
    state();
    status.setText(Text::tr("Подключение…"));
    QThreadPool::globalInstance()->start([this, fn] {
      S error;
      try {
        Net n([this](S s) {
          if (canceled)
            throw Text::tr("Операция отменена");
          ui([this, s] {
            progress.setRange(0, 0);
            status.setText(s);
          });
        });
        n.cancelFlag = &canceled;
        n.progress = [this](int count, int total, qint64 bytes, qint64 ms,
                            int fraction) {
          ui([this, count, total, bytes, ms, fraction] {
            progress.setRange(0, 1000);
            progress.setValue(fraction);
            auto received = QLocale().formattedDataSize(bytes, 1);
            auto speed = QLocale().formattedDataSize(
                bytes * 1000 / qMax<qint64>(ms, 1), 1);
            S info =
                Text::tr("Загрузка файлов  %1 / %2").arg(count).arg(total) +
                "   ·   " + received;
            if (ms >= 400)
              info += "   ·   " + Text::tr("%1/с").arg(speed);
            status.setText(info);
          });
        };
        fn(n);
      } catch (S e) {
        error = e;
      }
      ui([this, error] {
        cancel.hide();
        if (!error.isEmpty())
          status.setText(error);
        busy = game.state() != QProcess::NotRunning;
        state();
      });
    });
  }
  void showRows(S chosen) {
    versions.clear();
    S wanted = settings.value("choice", "1.21.1    ·    Vivecraft + Fabric")
                   .toString();
    int i = 0;
    for (int j = 0; j < list.size(); ++j) {
      auto &v = list[j];
      auto item = new QTreeWidgetItem(&versions, QStringList{v.id});
      translateRow(j);
      item->setIcon(0, symbolIcon(v.kind == "vanilla"   ? "view-grid"
                                  : !v.legacy.isEmpty() ? "archive-insert"
                                                        : "view-preview"));
      item->setSizeHint(0, QSize(0, 30));
      if ((chosen.isEmpty() && v.label() == wanted) || v.dir() == chosen)
        i = j;
    }
    versions.setCurrentItem(versions.topLevelItem(i));
    refilter();
    if (versions.currentItem())
      versions.scrollToItem(versions.currentItem(),
                            QAbstractItemView::PositionAtCenter);
  }
  void createBuild() {
    if (busy)
      return;
    try {
      auto v = Instances::prompt(this, templates, list, settings,
                                 current() < 0 ? S() : list.at(current()).id);
      if (!v)
        return;
      filter->clear();
      list.append(*v);
      settings.setValue("choiceDir", v->dir());
      showRows(v->dir());
      status.setText(Text::tr("Сборка создана."));
    } catch (const S &e) {
      status.setText(e);
    }
  }
  void deleteBuild() {
    if (busy || current() < 0)
      return;
    const auto v = list.at(current());
    auto dir = gameDir();
    auto label = v.name.isEmpty() ? v.label() : v.name;
    QMessageBox confirm(QMessageBox::Warning, Text::tr("Удалить сборку"),
                        Text::tr("Переместить сборку «%1» в корзину вместе с "
                                 "мирами, модами и настройками?")
                            .arg(label),
                        QMessageBox::Cancel, this);
    confirm.setTextFormat(Qt::PlainText);
    confirm.setInformativeText(dir);
    auto trash =
        confirm.addButton(Text::tr("В корзину"), QMessageBox::DestructiveRole);
    confirm.setDefaultButton(QMessageBox::Cancel);
    confirm.exec();
    if (confirm.clickedButton() != trash)
      return;
    QFileInfo info(dir);
    auto root =
        QDir(v.instance.isEmpty() ? "games" : "games/instances").absolutePath();
    if (!info.isDir() || info.isSymLink() || info.canonicalPath() != root ||
        !QFile::moveToTrash(dir)) {
      status.setText(Text::tr("Не удалось переместить сборку в корзину."));
      return;
    }
    settings.remove(Runtime::Options::key(v.dir()));
    settings.remove(timeKey(v.dir()));
    list.removeAt(current());
    showRows({});
    settings.setValue("choiceDir",
                      current() < 0 ? S() : list.at(current()).dir());
    settings.sync();
    status.setText(Text::tr("Сборка перемещена в корзину."));
  }
  void renameBuild() {
    if (busy || current() < 0)
      return;
    auto &v = list[current()];
    if (v.instance.isEmpty())
      return;
    S name = QInputDialog::getText(this, Text::tr("Переименовать"),
                                   Text::tr("Название сборки"),
                                   QLineEdit::Normal, v.name)
                 .trimmed();
    if (name.isEmpty())
      return;
    if (!Instances::unique(list, name, v.instance)) {
      status.setText(Text::tr("Это название уже занято."));
      return;
    }
    auto changed = v;
    changed.name = name;
    try {
      Instances::store(changed);
    } catch (const S &e) {
      status.setText(e);
      return;
    }
    v = changed;
    translateRow(current());
    refilter();
  }
  void reload(bool force = false) {
    bool restore = !account.active() && settings.value("remember", false).toBool();
    auto expected = settings.value("activeAccount").toString();
    work([this, force, restore, expected, legacy = legacyId()](Net &n) {
      auto loadCatalog = [&] {
        Net other(n.report);
        other.cancelFlag = &canceled;
        return catalog(other, force);
      };
      auto loading = std::async(
          restore ? std::launch::async : std::launch::deferred, loadCatalog);
      S loginError;
      if (restore && !canceled) {
        n.report(Text::tr("Восстановление входа в Microsoft…"));
        try {
          auto a = login(n, clientId, {}, canceled, true, expected, legacy);
          ui([this, a, expected] {
            if (expected.isEmpty())
              settings.setValue("legacyAccount", a.id);
            acceptAccount(a);
          });
        } catch (const S &e) {
          loginError = Text::tr("Не удалось обновить сеанс. ") + e;
        }
      }
      auto items = loading.get();
      ui([this, items, restore] {
        filter->clear();
        versions.clear();
        templates = items;
        list = Instances::load(items);
        for (auto v : items)
          if (QDir(v.dir()).exists())
            list.append(Instances::legacyFolder(v, items));
        showRows(settings.value("choiceDir").toString());
        if (restore && account.active())
          return;
        status.setText(
            list.empty() ? Text::tr("Нажмите «Создать сборку», чтобы начать.")
            : account.active() ? Text::tr("Готово к игре.")
                               : Text::tr("Для запуска войдите в Microsoft."));
      });
      if (!loginError.isEmpty())
        throw loginError;
    });
  }
  void acceptAccount(Account a) {
    if (sessions.value(a.id).skin != a.skin)
      faces.remove(a.id);
    sessions.insert(a.id, a);
    fetchHead(a);
    if (a.saved) {
      settings.setValue("accounts/" + a.id, a.name);
      settings.setValue("activeAccount", a.id);
    }
    settings.setValue("remember", a.saved);
    settings.sync();
    retryAt = QDateTime::currentSecsSinceEpoch() + 60;
    account = a;
    profiles();
    status.setText(
        a.saved ? Text::tr("Вход выполнен. Аккаунт сохранён.")
                : Text::tr(
                      "Вход выполнен только на этот сеанс. Проверьте системную "
                      "связку ключей и разрешение на сохранение входа."));
  }
  void manage() {
    if (busy)
      return;
    QMap<S, S> names;
    settings.beginGroup("accounts");
    for (auto key : settings.childKeys())
      names.insert(key, settings.value(key).toString());
    settings.endGroup();
    for (auto i = sessions.cbegin(); i != sessions.cend(); ++i)
      if (i->active())
        names.insert(i.key(), i->name);
    AccountsDialog dialog(this, settings, account, names);
    dialog.exec();
    profiles();
    S id = dialog.selected;
    if (dialog.action == AccountsDialog::Login) {
      authenticate();
      return;
    }
    if (!names.contains(id))
      return;
    if (dialog.action == AccountsDialog::Skins) {
      if (sessions.value(id).active()) {
        showSkins(sessions.value(id));
      } else
        work([this, id, legacy = legacyId()](Net &n) {
          auto a = login(n, clientId, {}, canceled, true, id, legacy);
          ui([this, a] {
            if (canceled)
              return;
            sessions.insert(a.id, a);
            if (account.id == a.id)
              acceptAccount(a);
            showSkins(a);
          });
        });
      return;
    }
    if (dialog.action == AccountsDialog::Switch) {
      if (sessions.value(id).active()) {
        if (account.id == id)
          settings.remove("chosenProfile/" + id);
        acceptAccount(sessions.value(id));
      } else
        work([this, id, legacy = legacyId()](Net &n) {
          auto a = login(n, clientId, {}, canceled, true, id, legacy);
          ui([this, a] {
            if (!canceled) {
              acceptAccount(a);
            }
          });
        });
    } else if (dialog.action == AccountsDialog::Remove) {
      bool saved = settings.contains("accounts/" + id);
      work([this, id, saved, legacy = legacyId()](Net &) {
        if (saved)
          keyring(accountKey(clientId, id, legacy), "clear");
        ui([this, id] {
          sessions.remove(id);
          faces.remove(id);
          settings.remove("accounts/" + id);
          settings.remove("chosenProfile/" + id);
          if (legacyId() == id)
            settings.remove("legacyAccount");
          if (settings.value("activeAccount").toString() == id) {
            settings.remove("activeAccount");
            settings.setValue("remember", false);
          }
          if (account.id == id)
            account = {};
          settings.sync();
          profiles();
          status.setText(Text::tr("Аккаунт удалён из NorthVR."));
        });
      });
    }
  }
  void authenticate() {
    const S id = clientId;
    canceled = false;
    cancel.show();
    work([this, id, legacy = legacyId()](Net &n) {
      auto a = login(
          n, id,
          [this](S url, S code) {
            ui([this, url, code] {
              status.setText(
                  Text::tr("Введите код %1 на странице %2").arg(code, url));
              QDesktopServices::openUrl(QUrl(url));
            });
          },
          canceled, false, {}, legacy);
      ui([this, a] {
        if (!canceled) {
          acceptAccount(a);
        }
      });
    });
  }
  void start(bool run) {
    if (busy || current() < 0 || (run && !account.active()))
      return;
    auto v = list.at(current());
    settings.setValue("choiceDir", v.dir());
    auto options = Runtime::Options::load(settings, v.dir());
    S offlineName = users.currentData().toString();
    auto previous = account;
    auto vr = VR::Options::load(settings);
    work([this, v, run, offlineName, options, previous, vr,
          legacy = legacyId()](Net &n) {
      auto env = vr.environment(!run || !v.vr());
      auto l = install(n, v, options);
      if (!canceled) {
        save(v.dir() + "/.northvr-installed", "1");
        QFile::remove(v.dir() + "/.northvr-pending");
      }
      if (run && v.vr()) {
        while (!canceled) {
          n.report(Text::tr("Проверка подключения VR-шлема…"));
          auto result = Headset::probe(l.dir, vr.enabled, env, canceled);
          if (canceled || result == Headset::Ready)
            break;
          Headset::Choice choice = Headset::Cancel;
          QMetaObject::invokeMethod(
              this,
              [&] {
                if (!canceled)
                  choice = Headset::ask(this, result, vr.enabled,
                                        !v.legacy.isEmpty());
              },
              Qt::BlockingQueuedConnection);
          if (choice == Headset::Skip)
            break;
          if (choice == Headset::Cancel) {
            canceled = true;
            break;
          }
        }
      }
      if (canceled)
        throw Text::tr("Операция отменена");
      auto memory = options.arguments();
      std::optional<Account> renewed;
      if (run && !canceled && previous.saved && !previous.active()) {
        renewed = login(n, clientId, {}, canceled, true, previous.id, legacy);
        if (renewed->id != previous.id)
          throw Text::tr("Профиль изменился. Войдите снова.");
      }
      ui([this, v, l, run, offlineName, memory, renewed, env] {
        status.setText(Text::tr("Установлено в %1").arg(l.dir));
        if (!run || canceled)
          return;
        if (renewed)
          acceptAccount(*renewed);
        if (!account.active()) {
          status.setText(Text::tr("Войдите снова."));
          return;
        }
        bool local = !offlineName.isEmpty();
        QStringList args = memory;
        args << "-Dminecraft.launcher.brand=NorthVR"
             << "-Dminecraft.launcher.version=1";
        args << l.extra << "-cp" << l.cp.join(':') << l.main << "--username"
             << (local ? offlineName : account.name) << "--version" << v.id
             << "--gameDir" << l.dir << "--assetsDir"
             << QDir().absoluteFilePath("assets") << "--assetIndex" << l.index
             << "--uuid" << (local ? offlineId(offlineName) : account.id)
             << "--accessToken" << (local ? S("0") : account.token)
             << "--userType" << "msa" << "--versionType" << "release"
             << "--clientId" << clientId << "--xuid"
             << (local ? S() : account.xuid);
        args << l.game;
        game.setProcessEnvironment(env);
        game.setWorkingDirectory(l.dir);
        game.setProcessChannelMode(QProcess::MergedChannels);
        const auto log = l.dir + "/launcher.log";
        if (QFileInfo(log).size() > 0 && !QFileInfo(log).isSymLink()) {
          QFile old(log);
          if (old.open(QIODevice::ReadOnly)) {
            old.seek(qMax<qint64>(0, old.size() - 1024 * 1024));
            QSaveFile backup(l.dir + "/launcher-previous.log");
            if (backup.open(QIODevice::WriteOnly)) {
              backup.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
              auto data = old.readAll();
              if (backup.write(data) == data.size())
                backup.commit();
            }
          }
        }
        game.setStandardOutputFile(log);
        status.setText(Text::tr("Запуск Minecraft…"));
        running = v.dir();
        game.start(l.java, args);
      });
    });
  }
  void closeEvent(QCloseEvent *e) override {
    if (busy) {
      canceled = true;
      status.setText(
          Text::tr("Дождитесь окончания операции или закройте игру."));
      e->ignore();
    }
  }
  void refilter() {
    int first = -1;

    for (int i = 0; i < versions.topLevelItemCount(); ++i) {
      auto &v = list[i];
      bool show = (v.name + " " + v.label())
                      .contains(filter->text().trimmed(), Qt::CaseInsensitive);
      versions.topLevelItem(i)->setHidden(!show);
      if (show && first < 0)
        first = i;
    }
    if (!versions.currentItem() || versions.currentItem()->isHidden())
      versions.setCurrentItem(versions.topLevelItem(first));
    if (first < 0)
      details.setText(list.isEmpty()
                          ? Text::tr("Создайте первую сборку (Ctrl+N)")
                          : Text::tr("Нет совпадений"));
    else
      versions.scrollToItem(versions.currentItem());
    state();
  }
  int current() const {
    return versions.indexOfTopLevelItem(versions.currentItem());
  }
  QString gameDir() const {
    return current() < 0 ? QString()
                         : QDir().absoluteFilePath(list.at(current()).dir());
  }
  void openDir(const S &path) {
    auto err = Folders::launch(settings.value("manager").toString(), path);
    if (!err.isEmpty())
      status.setText(err);
  }
  void buildFolderMenu(QMenu *menu) {
    menu->clear();
    auto addFolder = [this, menu](S caption, S path) {
      auto act = menu->addAction(symbolIcon("document-open-folder"), caption);
      act->setToolTip(path);
      connect(act, &QAction::triggered, this, [this, path] { openDir(path); });
    };
    auto base = gameDir();
    if (!base.isEmpty()) {
      addFolder(Text::tr("Папка игры"), base);
      addFolder(Text::tr("Моды"), base + "/mods");
      addFolder(Text::tr("Миры"), base + "/saves");
      addFolder(Text::tr("Снимки экрана"), base + "/screenshots");
      addFolder(Text::tr("Наборы ресурсов"), base + "/resourcepacks");
      addFolder(Text::tr("Шейдеры"), base + "/shaderpacks");
      addFolder(Text::tr("Журналы игры"), base + "/logs");
      auto copy = menu->addAction(symbolIcon("edit-copy"),
                                  Text::tr("Скопировать путь к игре"));
      connect(copy, &QAction::triggered, this, [this, base] {
        QApplication::clipboard()->setText(base);
        status.setText(Text::tr("Путь скопирован. %1").arg(base));
      });
      menu->addSeparator();
    }
    addFolder(Text::tr("Все сборки NorthVR"), QDir().absoluteFilePath("games"));
    addFolder(Text::tr("Данные NorthVR"), QDir::currentPath());
    auto standard = QDir::homePath() + "/.minecraft";
    if (QDir(standard).exists())
      addFolder(Text::tr("Папка .minecraft"), standard);
  }
  void updateDetails() {
    int i = current();
    folders.setText(i < 0 ? Text::tr("Данные NorthVR")
                          : Text::tr("Папка игры"));
    if (i < 0) {
      folders.setToolTip(QDir::currentPath());
      details.setToolTip({});
      details.setText(list.isEmpty()
                          ? Text::tr("Создайте первую сборку (Ctrl+N)")
                          : Text::tr("Нет совпадений"));
      return;
    }
    const auto &v = list.at(i);
    auto o = Runtime::Options::load(settings, v.dir());
    S info = !v.vr() ? v.label().section("·", 1).trimmed()
             : v.legacy.isEmpty()
                 ? str(v.mod, "name")
                 : Text::tr("Архив Vivecraft (экспериментально)");
    if (!v.forge.isEmpty())
      info += "  ·  Forge " + v.forge;
    if (!v.opti.isEmpty())
      info += "  ·  " + v.opti.chopped(4);
    info += "\n" +
            (o.java.isEmpty() ? Text::tr("Java автоматически")
                              : Text::tr("Своя Java")) +
            "  ·  " + Text::tr("До %1 МиБ").arg(o.maximum);
    details.setToolTip(o.java);
    details.setText(info);
    folders.setToolTip(Text::tr("Открыть папку игры (Ctrl+O)") + "\n" +
                       gameDir());
  }
  void translateRow(int index) {
    auto &v = list[index];
    auto item = versions.topLevelItem(index);
    item->setText(0, v.name.isEmpty() ? v.id : v.name);
    item->setText(1, v.id);
    item->setText(2, v.label().section("·", 1).trimmed());
    item->setText(3, duration(settings.value(timeKey(v.dir())).toLongLong()));
    item->setToolTip(0, v.dir());
  }
  void translateUi() {
    edit.setText(Text::tr("Изменить"));
    logs.setText(Text::tr("Логи"));
    deleteInstance.setText(Text::tr("Удалить сборку"));
    createInstance.setText(Text::tr("Создать сборку"));
    play.setText(Text::tr("Играть"));
    refresh.setText(Text::tr("Обновить список"));
    cancel.setText(Text::tr("Отменить"));
    preferences.setText(Text::tr("Настройки"));
    preferences.setShortcut(QKeySequence("Ctrl+,"));
    preferences.setToolTip(Text::tr("Настройки NorthVR") + " (Ctrl+,)");
    folders.setText(Text::tr("Папка игры"));
    folders.setToolTip(Text::tr("Открыть папку игры (Ctrl+O)"));
    filter->setPlaceholderText(Text::tr("Поиск по сборкам"));
    versions.setHeaderLabels({Text::tr("Мои сборки"), "Minecraft",
                              Text::tr("Загрузчик и моды"),
                              Text::tr("Время игры")});
    for (int i = 0; i < list.size(); ++i)
      translateRow(i);
    S profile = users.currentData().toString();
    profiles();
    if (!profile.isEmpty())
      users.setCurrentIndex(qMax(0, users.findData(profile)));
    if (!list.isEmpty()) {
      refilter();
      updateDetails();
    }
  }
  void showPreferences() {
    int i = current();
    Preferences dialog(settings, i < 0 ? S() : list.at(i).dir(),
                       i < 0 ? S() : list.at(i).id,
                       i < 0                       ? S()
                       : list.at(i).name.isEmpty() ? list.at(i).label()
                                                   : list.at(i).name,
                       this);
    if (dialog.exec() != QDialog::Accepted)
      return;
    if (i >= 0)
      settings.setValue("choiceDir", list.at(i).dir());
    translations.apply(settings.value("language", "ru").toString());
    applyTheme(settings.value("theme", "system").toString());
    translateUi();
    status.setText(Text::tr("Настройки сохранены."));
  }
  void restoreWindow() {
    if (minimizedByLauncher && isMinimized())
      showNormal();
    minimizedByLauncher = false;
  }

  Window(Language &language, QSettings &config)
      : translations(language), settings(config) {
    setWindowTitle("NorthVR");
    resize(1000, 620);
    auto icon = symbolIcon;
    setWindowIcon(QIcon(":/northvr.svg"));
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 10, 12, 10);
    layout->setSpacing(10);
    auto bar = new QHBoxLayout;
    class Logo final : public QToolButton {
      void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        icon().paint(&painter, rect(), Qt::AlignCenter, QIcon::Normal,
                     QIcon::Off);
      }
    };
    auto logo = new Logo;
    logo->setObjectName("northLogo");
    logo->setAccessibleName("NorthVR");
    logo->setIcon(windowIcon());
    logo->setFixedSize(32, 32);
    logo->setFocusPolicy(Qt::NoFocus);
    auto mascot = new QLabel(versions.viewport());
    mascot->setObjectName("northMascot");
    mascot->setFixedSize(252, 252);
    mascot->setAttribute(Qt::WA_TransparentForMouseEvents);
    mascot->setPixmap(
        QIcon(":/dymka.png").pixmap(mascot->size(), devicePixelRatioF()));
    auto corner = new QVBoxLayout(versions.viewport());
    corner->setContentsMargins(0, 0, 10, 8);
    corner->setSizeConstraint(QLayout::SetNoConstraint);
    corner->addWidget(mascot, 0, Qt::AlignBottom | Qt::AlignRight);
    auto toggle = [this, mascot](bool shown) {
      mascot->setVisible(shown);
      if (shown)
        mascot->raise();
      settings.setValue("mascot", shown);
      settings.sync();
    };
    mascot->setVisible(settings.value("mascot", false).toBool());
    connect(logo, &QToolButton::clicked, this,
            [toggle, mascot, timer = QElapsedTimer{}, count = 0]() mutable {
              if (!mascot->isHidden()) {
                toggle(false);
                count = 0;
                timer.invalidate();
                return;
              }
              if (!timer.isValid() || timer.hasExpired(3000)) {
                timer.start();
                count = 0;
              }
              if (++count == 5) {
                toggle(true);
                count = 0;
              }
            });
    title.setText("NorthVR");
    auto font = title.font();
    font.setBold(true);
    font.setPointSizeF(font.pointSizeF() * 1.45);
    title.setFont(font);
    bar->addWidget(logo);
    bar->addWidget(&title);
    bar->addStretch();
    avatars.setTransferTimeout(12000);
    users.setIconSize(QSize(24, 24));
    users.setSizeAdjustPolicy(QComboBox::AdjustToContents);
    users.setMinimumHeight(users.iconSize().height() + 12);
    users.setMinimumWidth(185);
    bar->addWidget(&users);
    bar->addWidget(&sign);
    preferences.setIcon(icon("configure"));

    bar->addSpacing(6);
    bar->addWidget(&preferences);
    connect(&preferences, &QPushButton::clicked, this,
            &Window::showPreferences);
    layout->addLayout(bar);
    auto body = new QHBoxLayout;
    layout->addLayout(body, 1);
    auto pane = new QVBoxLayout;
    body->addLayout(pane, 1);
    auto tools = new QHBoxLayout;

    filter->setClearButtonEnabled(true);
    filter->addAction(icon("edit-find"), QLineEdit::LeadingPosition);
    auto shortcut = new QShortcut(QKeySequence::Find, this);
    connect(shortcut, &QShortcut::activated, this, [this] {
      filter->setFocus();
      filter->selectAll();
    });
    refresh.setIcon(icon("view-refresh"));
    tools->addWidget(filter, 1);
    createInstance.setIcon(icon("list-add"));
    createInstance.setShortcut(QKeySequence::New);
    tools->addWidget(&createInstance);
    deleteInstance.setIcon(icon("user-trash"));
    edit.setPopupMode(QToolButton::InstantPopup);
    edit.setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    edit.setIcon(icon("document-edit"));
    auto editMenu = new QMenu(&edit);
    edit.setMenu(editMenu);
    connect(editMenu, &QMenu::aboutToShow, this, [this, editMenu] {
      editMenu->clear();
      editMenu->addAction(Text::tr("Версия и загрузчик"), this,
                          &Window::editVersion);
      if (current() >= 0 && !list.at(current()).instance.isEmpty())
        editMenu->addAction(Text::tr("Переименовать"), this,
                            &Window::renameBuild);
    });
    tools->addWidget(&edit);
    tools->addWidget(&deleteInstance);
    connect(&deleteInstance, &QPushButton::clicked, this, &Window::deleteBuild);
    tools->addWidget(&refresh);
    pane->addLayout(tools);

    versions.setColumnCount(4);
    versions.setColumnWidth(3, 125);
    versions.setRootIsDecorated(false);
    versions.setAlternatingRowColors(true);
    versions.setUniformRowHeights(true);
    versions.setSelectionMode(QAbstractItemView::SingleSelection);
    versions.header()->setStretchLastSection(false);
    versions.header()->setSectionResizeMode(0, QHeaderView::Stretch);
    versions.header()->setSectionResizeMode(2, QHeaderView::Stretch);
    versions.setColumnWidth(1, 145);
    pane->addWidget(&versions, 1);
    connect(filter, &QLineEdit::textChanged, this, [this] { refilter(); });
    auto controls = new QHBoxLayout;
    layout->addLayout(controls);
    details.setWordWrap(true);
    details.setTextFormat(Qt::PlainText);
    controls->addWidget(&details, 1);
    play.setIcon(icon("media-playback-start"));
    cancel.setIcon(icon("dialog-cancel"));
    play.setDefault(true);
    play.setMinimumWidth(120);
    folders.setIcon(icon("document-open-folder"));
    folders.setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    folders.setPopupMode(QToolButton::MenuButtonPopup);
    auto menu = new QMenu(&folders);
    folders.setMenu(menu);
    connect(menu, &QMenu::aboutToShow, this,
            [this, menu] { buildFolderMenu(menu); });
    connect(&folders, &QToolButton::clicked, this, [this] {
      auto dir = gameDir();
      openDir(dir.isEmpty() ? QDir::currentPath() : dir);
    });
    auto open = new QShortcut(QKeySequence("Ctrl+O"), this);
    connect(open, &QShortcut::activated, &folders, &QToolButton::click);
    logs.setIcon(icon("view-list-text"));
    connect(&logs, &QPushButton::clicked, this, [this] {
      if (current() >= 0)
        Journal::open(this, gameDir());
    });
    controls->addWidget(&logs);
    controls->addWidget(&folders);
    controls->addWidget(&cancel);
    controls->addWidget(&play);
    cancel.hide();
    auto bottom = new QHBoxLayout;
    layout->addLayout(bottom);
    status.setWordWrap(true);
    status.setTextFormat(Qt::PlainText);
    status.setTextInteractionFlags(Qt::TextSelectableByMouse);
    bottom->addWidget(&status, 1);
    progress.setFixedWidth(190);
    progress.setTextVisible(true);
    bottom->addWidget(&progress);
    connect(&versions, &QTreeWidget::currentItemChanged, this, [this] {
      state();
      updateDetails();
    });
    connect(&sign, &QPushButton::clicked, this, [this] { manage(); });
    connect(&users, &QComboBox::activated, this, [this](int) {
      if (account.active())
        settings.setValue("chosenProfile/" + account.id,
                          users.currentData().toString());
    });
    connect(&refresh, &QPushButton::clicked, this, [this] { reload(true); });
    connect(&cancel, &QPushButton::clicked, this, [this] { canceled = true; });
    connect(&createInstance, &QPushButton::clicked, this, &Window::createBuild);
    connect(&play, &QPushButton::clicked, this,
            [this] { start(account.active()); });
    connect(&versions, &QTreeWidget::itemDoubleClicked, &play,
            &QPushButton::click);
    auto rename = new QShortcut(QKeySequence("F2"), &versions);
    connect(rename, &QShortcut::activated, this, &Window::renameBuild);
    versions.setContextMenuPolicy(Qt::CustomContextMenu);
    connect(&versions, &QWidget::customContextMenuRequested, this,
            [this](QPoint p) {
              auto item = versions.itemAt(p);
              if (!item || busy)
                return;
              versions.setCurrentItem(item);
              QMenu menu(this);
              menu.addAction(Text::tr("Версия и загрузчик"), this,
                             &Window::editVersion);
              menu.addAction(logs.text(), &logs, &QPushButton::click);
              menu.addAction(createInstance.text(), this, &Window::createBuild);
              if (!list.at(current()).instance.isEmpty())
                menu.addAction(Text::tr("Переименовать") + "\tF2", this,
                               &Window::renameBuild);
              menu.addAction(folders.text(), &folders, &QToolButton::click);
              menu.addAction(preferences.text(), &preferences,
                             &QPushButton::click);
              menu.addSeparator();
              menu.addAction(deleteInstance.text(), this, &Window::deleteBuild);
              menu.exec(versions.viewport()->mapToGlobal(p));
            });
    connect(&playTimer, &QTimer::timeout, this, [this] { tick(false); });
    connect(&game, &QProcess::started, this, [this] {
      progress.hide();
      baseTime = settings.value(timeKey(running)).toLongLong();
      played.start();
      playTimer.start(1000);
      status.setText(Text::tr("Minecraft запущен."));
      if (settings.value("minimize", false).toBool() && !isMinimized()) {
        minimizedByLauncher = true;
        showMinimized();
      }
    });
    connect(&game, &QProcess::finished, this,
            [this](int code, QProcess::ExitStatus exit) {
              tick(true);
              restoreWindow();
              busy = false;
              state();
              status.setText(code || exit == QProcess::CrashExit
                                 ? gameFailure(game.workingDirectory(), code)
                                 : Text::tr("Игра закрыта."));
            });
    connect(&game, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) {
              if (error != QProcess::FailedToStart)
                return;
              tick(true);
              restoreWindow();
              busy = false;
              state();
              status.setText(game.errorString());
            });
    connect(&timer, &QTimer::timeout, this, [this] {
      auto now = QDateTime::currentSecsSinceEpoch();
      if (busy || QApplication::activeModalWidget())
        return;
      if (account.saved && account.until <= now + 300 && now >= retryAt) {
        retryAt = now + 120;
        work([this, id = account.id, legacy = legacyId()](Net &n) {
          auto a = login(n, clientId, {}, canceled, true, id, legacy);
          ui([this, a] { acceptAccount(a); });
        });
      } else if (!account.name.isEmpty() && !account.active()) {
        account = {};
        profiles();
        status.setText(Text::tr("Сеанс истёк. Нажмите «Обновить список», чтобы "
                                "повторить подключение."));
      }
    });
    timer.start(5000);
    translateUi();
    reload();
  }
};
int main(int argc, char **argv) {
  if (argc == 3 && QByteArray(argv[1]) == "--check-headset") {
    QCoreApplication helper(argc, argv);
    return QByteArray(argv[2]) == "monado"
               ? Headset::monado()
               : Headset::openvr(QDir::currentPath());
  }
  QApplication app(argc, argv);
  QApplication::setDesktopFileName("northvr");
  QApplication::setStyle("Breeze");
  systemPalette = QApplication::palette();
  QSettings config(QSettings("NorthVR", "NorthVR").fileName(),
                   QSettings::NativeFormat);
  applyTheme(config.value("theme", "system").toString());
  S root =
      QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
      "/NorthVR";
  if (!QDir().mkpath(root) || !QDir::setCurrent(root))
    return 1;
  QLockFile lock(root + "/launcher.lock");
  if (!lock.tryLock())
    return 2;
  Language translations;
  translations.apply(config.value("language", "ru").toString());
  Window w(translations, config);
  w.show();
  return app.exec();
}
