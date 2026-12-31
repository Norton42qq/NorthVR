#pragma once
#include "auth.h"
#include <QtWidgets>

class AccountsDialog : public QDialog {
public:
  enum Action { None, Login, Switch, Remove, Skins };
  Action action = None;
  S selected;
  AccountsDialog(QWidget *parent, QSettings &settings, const Account &current,
                 const QMap<S, S> &names)
      : QDialog(parent) {
    setWindowTitle(Text::tr("Аккаунты"));
    resize(560, 410);
    auto layout = new QVBoxLayout(this);
    auto tabs = new QTabWidget;
    layout->addWidget(tabs);
    auto ms = new QWidget;
    tabs->addTab(ms, "Microsoft");
    auto ml = new QVBoxLayout(ms);
    auto list = new QTreeWidget;
    list->setRootIsDecorated(false);
    list->setHeaderLabels({Text::tr("Игрок"), Text::tr("Состояние")});
    list->header()->setSectionResizeMode(QHeaderView::Stretch);
    ml->addWidget(list);
    auto row = new QHBoxLayout;
    ml->addLayout(row);
    auto login = new QPushButton(Text::tr("Войти через Microsoft"));
    auto use = new QPushButton(Text::tr("Выбрать"));
    auto remove = new QPushButton(Text::tr("Удалить"));
    use->setObjectName("switchAccount");
    row->addWidget(login);
    row->addStretch();
    auto skins = new QPushButton(Text::tr("Скины"));
    skins->setObjectName("skinsButton");
    skins->setEnabled(false);
    row->addWidget(skins);
    row->addWidget(remove);
    row->addWidget(use);
    auto id = [list] {
      return list->currentItem()
                 ? list->currentItem()->data(0, Qt::UserRole).toString()
                 : S();
    };
    connect(list, &QTreeWidget::currentItemChanged, this, [=] {
      skins->setEnabled(!id().isEmpty());
      use->setEnabled(!id().isEmpty());
      remove->setEnabled(!id().isEmpty());
    });
    use->setEnabled(false);
    remove->setEnabled(false);
    for (auto i = names.cbegin(); i != names.cend(); ++i) {
      bool active = current.active() && i.key() == current.id;
      bool saved = settings.contains("accounts/" + i.key());
      auto item = new QTreeWidgetItem(
          list, {i.value(), active  ? (saved ? Text::tr("Активен")
                                             : Text::tr("Активен до выхода"))
                            : saved ? Text::tr("Сохранён")
                                    : Text::tr("Только этот сеанс")});
      item->setData(0, Qt::UserRole, i.key());
      if (active || !list->currentItem())
        list->setCurrentItem(item);
    }
    connect(skins, &QPushButton::clicked, this, [this, id] {
      selected = id();
      action = Skins;
      accept();
    });
    connect(login, &QPushButton::clicked, this, [this] {
      action = Login;
      accept();
    });
    connect(use, &QPushButton::clicked, this, [this, id] {
      selected = id();
      action = Switch;
      accept();
    });
    connect(list, &QTreeWidget::itemDoubleClicked, use, &QPushButton::click);
    connect(remove, &QPushButton::clicked, this, [this, id, list] {
      if (QMessageBox::question(this, windowTitle(),
                                Text::tr("Удалить вход %1 из NorthVR? Миры и "
                                         "офлайн-профили сохранятся.")
                                    .arg(list->currentItem()->text(0)),
                                QMessageBox::Yes | QMessageBox::No,
                                QMessageBox::No) != QMessageBox::Yes)
        return;
      selected = id();
      action = Remove;
      accept();
    });
    auto local = new QWidget;
    tabs->addTab(local, Text::tr("Офлайн"));
    auto ll = new QVBoxLayout(local);
    auto label =
        new QLabel(current.active()
                       ? Text::tr("Офлайн-профили игрока %1").arg(current.name)
                       : Text::tr("Сначала войдите через Microsoft."));
    ll->addWidget(label);
    auto profiles = new QListWidget;
    profiles->setObjectName("offlineList");
    ll->addWidget(profiles);
    auto key = "offline/" + current.id;
    auto last = "chosenProfile/" + current.id;
    auto edit = new QLineEdit;
    edit->setObjectName("nickname");
    edit->setPlaceholderText(
        Text::tr("Ник от 3 до 16 символов (A-Z, a-z, 0-9, _)"));
    auto create = new QPushButton(Text::tr("Создать и выбрать"));
    create->setObjectName("createOffline");
    auto input = new QHBoxLayout;
    input->addWidget(edit);
    input->addWidget(create);
    ll->addLayout(input);
    auto note = new QLabel;
    ll->addWidget(note);
    auto buttons = new QHBoxLayout;
    auto del = new QPushButton(Text::tr("Удалить"));
    auto rename = new QPushButton(Text::tr("Переименовать"));
    del->setObjectName("deleteOffline");
    rename->setObjectName("renameOffline");
    auto choose = new QPushButton(Text::tr("Выбрать"));
    buttons->addWidget(rename);
    buttons->addWidget(del);
    buttons->addStretch();
    buttons->addWidget(choose);
    ll->addLayout(buttons);
    auto name = [edit] { return edit->text().trimmed(); };
    auto old = [profiles] {
      return profiles->currentItem() ? profiles->currentItem()->text() : S();
    };
    auto update = [=] {
      auto n = name();
      bool valid =
          current.active() &&
          QRegularExpression("^[a-zA-Z0-9_]{3,16}$").match(n).hasMatch();
      bool duplicate = !current.name.compare(n, Qt::CaseInsensitive);
      for (int i = 0; i < profiles->count(); ++i)
        duplicate |= !profiles->item(i)->text().compare(n, Qt::CaseInsensitive);
      create->setEnabled(valid && !duplicate);
      rename->setEnabled(valid && !duplicate && !old().isEmpty());
      del->setEnabled(!old().isEmpty());
      choose->setEnabled(current.active() && !old().isEmpty());
      note->setText(
          n.isEmpty()
              ? Text::tr(
                    "Для переименования выберите профиль и введите новый ник.")
          : !valid    ? Text::tr("Используйте 3–16 латинских букв, цифр или _.")
          : duplicate ? Text::tr("Этот ник уже занят.")
                      : S());
    };
    connect(edit, &QLineEdit::textChanged, this, update);
    connect(profiles, &QListWidget::currentRowChanged, this, update);
    if (current.active()) {
      auto nicknames = settings.value(key).toStringList();
      profiles->addItems(nicknames);
      profiles->setCurrentRow(
          qMax(0, nicknames.indexOf(settings.value(last).toString())));
    }
    update();
    connect(create, &QPushButton::clicked, this, [=, &settings, this] {
      if (!current.active() || !create->isEnabled())
        return;
      auto nicknames = settings.value(key).toStringList();
      nicknames << name();
      settings.setValue(key, nicknames);
      settings.setValue(last, name());
      accept();
    });
    connect(edit, &QLineEdit::returnPressed, create, &QPushButton::click);
    connect(choose, &QPushButton::clicked, this, [=, &settings, this] {
      if (current.active()) {
        settings.setValue(last, old());
        accept();
      }
    });
    connect(profiles, &QListWidget::itemDoubleClicked, choose,
            &QPushButton::click);
    for (auto button : {del, rename})
      connect(button, &QPushButton::clicked, this, [=, &settings, this] {
        bool changing = button == rename;
        if (!current.active() || old().isEmpty())
          return;
        auto message =
            changing ? Text::tr("Переименовать %1 в %2? Изменится UUID, и игра "
                                "может показать другой инвентарь.")
                           .arg(old(), name())
                     : Text::tr("Удалить офлайн-профиль %1? Миры сохранятся.")
                           .arg(old());
        if (QMessageBox::question(this, windowTitle(), message,
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes)
          return;
        auto nicknames = settings.value(key).toStringList();
        int i = nicknames.indexOf(old());
        if (i < 0)
          return;
        if (changing)
          nicknames[i] = name();
        else
          nicknames.removeAt(i);
        if (settings.value(last).toString() == old())
          settings.setValue(last, changing ? name() : S());
        settings.setValue(key, nicknames);
        if (changing)
          profiles->currentItem()->setText(name());
        else
          delete profiles->takeItem(i);
        edit->clear();
        update();
      });
    for (auto w : QList<QWidget *>{profiles, edit, note})
      w->setVisible(current.active());
    auto close = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(close);
    for (auto b : findChildren<QPushButton *>())
      b->setAutoDefault(false);
  }
};
