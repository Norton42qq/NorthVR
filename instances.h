#pragma once
#include "engine.h"
#include <QtWidgets>
#include <optional>

namespace Instances {
inline bool installed(const Version &v) {
  if (QFileInfo::exists(v.dir() + "/.northvr-pending"))
    return false;
  return QFileInfo::exists(v.dir() + "/.northvr-installed") ||
         QFileInfo::exists(v.dir() + "/launcher.log");
}
inline void store(const Version &v) {
  save(v.dir() + "/northvr.json",
       QJsonDocument(O{{"name", v.name}, {"version", v.id}, {"kind", v.kind}})
           .toJson());
}
inline Version create(Version v, S name) {
  v.instance = QUuid::createUuid().toString(QUuid::WithoutBraces);
  v.name = name.trimmed();
  if (v.name.isEmpty() || !QDir().mkpath(v.dir() + "/mods"))
    throw Text::tr("Ошибка записи ") + v.dir();
  store(v);
  return v;
}
inline QList<Version> load(const QList<Version> &catalog) {
  QList<Version> out;
  QDir root("games/instances");
  for (auto uuid :
       root.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
    if (QUuid(uuid).isNull())
      continue;
    auto data =
        QJsonDocument::fromJson(read(root.filePath(uuid + "/northvr.json")))
            .object();
    auto name = str(data, "name").trimmed();
    if (name.isEmpty())
      continue;
    for (auto v : catalog)
      if (v.id == str(data, "version") && v.kind == str(data, "kind")) {
        v.instance = uuid;
        v.name = name;
        out << v;
        break;
      }
  }
  std::sort(out.begin(), out.end(), [](const auto &a, const auto &b) {
    return a.name.localeAwareCompare(b.name) < 0;
  });
  return out;
}
inline bool unique(const QList<Version> &list, S name, S except = {}) {
  if (name.trimmed().isEmpty())
    return false;
  for (const auto &v : list)
    if (!v.instance.isEmpty() && v.instance != except &&
        !name.trimmed().compare(v.name, Qt::CaseInsensitive))
      return false;
  return true;
}
inline Version legacyFolder(Version v, const QList<Version> &catalog) {
  auto dir = v.dir();
  auto data = QJsonDocument::fromJson(read(dir + "/northvr.json")).object();
  for (auto candidate : catalog)
    if (candidate.id == str(data, "version") &&
        candidate.kind == str(data, "kind")) {
      candidate.originalFolder = dir;
      candidate.name = str(data, "name");
      return candidate;
    }
  return v;
}
inline Version change(const Version &old, Version next) {
  next.name = old.name.isEmpty() ? old.id : old.name;
  next.instance = old.instance;
  if (next.instance.isEmpty())
    next.originalFolder = old.dir();
  if (old.id == next.id && old.kind == next.kind)
    return old;
  auto dir = old.dir();
  auto saved = [&](const Version &v) {
    return dir + "/.northvr-versions/" + v.id + "-" + v.kind;
  };
  if (!QDir().mkpath(saved(old)))
    throw Text::tr("Ошибка записи ") + dir;
  QList<QPair<S, S>> moved;
  auto move = [&](S from, S to) {
    if (!QFileInfo::exists(from))
      return;
    if (QFileInfo::exists(to) || !QDir().rename(from, to))
      throw Text::tr("Ошибка записи ") + to;
    moved.append({from, to});
  };
  try {
    for (S file : {"mods", "fabric.json", "natives", "linux64", "openvr",
                   "vivecraft.jar", "optifine-lib.jar", "optifine-lib.jar.sha1",
                   ".northvr-installed"}) {
      move(dir + "/" + file, saved(old) + "/" + file);
      move(saved(next) + "/" + file, dir + "/" + file);
    }
    save(dir + "/.northvr-pending", "1");
    store(next);
  } catch (const S &error) {
    for (auto it = moved.crbegin(); it != moved.crend(); ++it)
      QDir().rename(it->second, it->first);
    throw error;
  }
  QDir().mkpath(dir + "/mods");
  return next;
}
inline std::optional<Version> prompt(QWidget *parent,
                                     const QList<Version> &catalog,
                                     const QList<Version> &existing,
                                     QSettings &settings, S initial,
                                     const Version *editing = nullptr) {
  QDialog dialog(parent);
  dialog.setWindowTitle(editing ? Text::tr("Версия и загрузчик")
                                : Text::tr("Создать сборку"));
  dialog.resize(735, 510);
  auto layout = new QVBoxLayout(&dialog);
  auto name = new QLineEdit;
  name->setObjectName("instanceName");
  name->setMaxLength(64);
  auto title = new QFormLayout;
  title->addRow(Text::tr("Название сборки"), name);
  layout->addLayout(title);
  if (editing) {
    name->setText(editing->name.isEmpty() ? editing->id : editing->name);
    name->setReadOnly(true);
  }
  auto body = new QHBoxLayout;
  layout->addLayout(body, 1);
  auto left = new QVBoxLayout;
  body->addLayout(left, 5);
  auto search = new QLineEdit;
  search->setObjectName("versionSearch");
  search->setPlaceholderText(Text::tr("Поиск версии Minecraft"));
  search->setClearButtonEnabled(true);
  left->addWidget(search);
  auto versions = new QTreeWidget;
  versions->setRootIsDecorated(false);
  versions->setAlternatingRowColors(true);
  versions->setUniformRowHeights(true);
  versions->setHeaderLabels({"Minecraft", Text::tr("Дата выпуска")});
  versions->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  left->addWidget(versions);
  auto snapshots = new QCheckBox(Text::tr("Показывать тестовые версии"));
  left->addWidget(snapshots);
  QMap<S, QMap<S, int>> choices;
  for (int i = 0; i < catalog.size(); i++) {
    const auto &v = catalog[i];
    choices[v.id].insert(v.kind, i);
    if (v.kind != "vanilla")
      continue;
    auto item = new QTreeWidgetItem(
        versions, {v.id, str(v.meta, "releaseTime").left(10)});
    item->setData(0, Qt::UserRole, v.meta["type"] != "release");
    if (v.id == initial && v.meta["type"] != "release")
      snapshots->setChecked(true);
    item->setSizeHint(0, QSize(0, 27));
    if (v.id == initial)
      versions->setCurrentItem(item);
  }
  if (!versions->currentItem())
    versions->setCurrentItem(versions->topLevelItem(0));
  auto side = new QVBoxLayout;
  body->addLayout(side, 4);
  auto box = new QGroupBox(Text::tr("Загрузчик модов"));
  auto config = new QVBoxLayout(box);
  auto loader = new QComboBox;
  loader->setObjectName("loader");
  auto vr = new QCheckBox("Vivecraft");
  vr->setObjectName("vivecraft");
  auto opti = new QComboBox;
  opti->setObjectName("optifineChoice");
  opti->addItem("Vivecraft");
  opti->addItem("Vivecraft + OptiFine");
  config->addWidget(loader);
  config->addWidget(vr);
  config->addWidget(opti);
  side->addWidget(box);
  auto ram = new QGroupBox(Text::tr("Память Java"));
  auto limits = new QFormLayout(ram);
  auto opts = Runtime::Options::load(settings, editing ? editing->dir() : S());
  auto minimum = new QSpinBox;
  auto maximum = new QSpinBox;
  maximum->setObjectName("instanceMaximum");
  for (auto spin : {minimum, maximum}) {
    spin->setRange(spin == minimum ? 128 : 512, Runtime::memoryLimit());
    spin->setSingleStep(256);
    spin->setSuffix(Text::tr(" МиБ"));
  }
  minimum->setValue(opts.minimum);
  maximum->setValue(opts.maximum);
  QObject::connect(minimum, &QSpinBox::valueChanged, &dialog, [=](int n) {
    if (n > maximum->value())
      maximum->setValue(n);
  });
  QObject::connect(maximum, &QSpinBox::valueChanged, &dialog, [=](int n) {
    if (n < minimum->value())
      minimum->setValue(n);
  });
  limits->addRow(Text::tr("Минимум"), minimum);
  limits->addRow(Text::tr("Максимум"), maximum);
  side->addWidget(ram);
  auto summary = new QLabel;
  summary->setWordWrap(true);
  summary->setTextFormat(Qt::PlainText);
  side->addWidget(summary);
  side->addStretch();
  auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
  auto ok =
      buttons->addButton(editing ? Text::tr("Сохранить") : Text::tr("Создать"),
                         QDialogButtonBox::AcceptRole);
  ok->setDefault(true);
  layout->addWidget(buttons);
  int selected = -1;
  S automatic;
  auto update = [&] {
    auto item = versions->currentItem();
    S id = item ? item->text(0) : S();
    auto available = choices.value(id);
    auto key = loader->currentData().toString();
    S vrKind = key == "forge-only"
                   ? (available.contains("forge") ? "forge" : "oldforge")
               : key == "fabric-only" ? "vivecraft"
                                      : "old";
    bool automaticLoader = key == "vanilla" && !available.contains("old");
    if (automaticLoader)
      vrKind = available.contains("vivecraft") ? "vivecraft"
               : available.contains("forge")   ? "forge"
                                               : "oldforge";
    bool supported = available.contains(vrKind);
    vr->setEnabled(supported && available.contains(key));
    bool useVR = supported && vr->isChecked();
    bool combo = useVR && vrKind == "forge" && available.contains("combo");
    opti->setVisible(combo);
    S kind =
        useVR ? (combo && opti->currentIndex() == 1 ? "combo" : vrKind) : key;
    selected = available.value(kind, -1);
    automatic = id;
    for (int i = 2; !id.isEmpty() && !unique(existing, automatic); i++)
      automatic = id + " (" + S::number(i) + ")";
    name->setPlaceholderText(automatic);
    bool valid = editing || name->text().trimmed().isEmpty() ||
                 unique(existing, name->text());
    ok->setEnabled(valid && selected >= 0);
    summary->setText(!valid         ? Text::tr("Это название уже занято.")
                     : selected < 0 ? Text::tr("Нет совпадений")
                                    : catalog[selected].label());
  };
  auto reset = [&] {
    auto item = versions->currentItem();
    auto available = choices.value(item ? item->text(0) : S());
    QSignalBlocker block(loader);
    loader->clear();
    loader->addItem(Text::tr("Без загрузчика"), "vanilla");
    if (available.contains("fabric-only"))
      loader->addItem("Fabric", "fabric-only");
    if (available.contains("forge-only") || available.contains("oldforge") ||
        available.contains("forge"))
      loader->addItem(available.contains("forge-only") ? "Forge"
                                                       : "Forge + Vivecraft",
                      "forge-only");
    vr->setChecked(false);
    opti->setCurrentIndex(0);
    update();
  };
  QObject::connect(versions, &QTreeWidget::currentItemChanged, &dialog, reset);
  QObject::connect(loader, &QComboBox::currentIndexChanged, &dialog, [&] {
    auto item = versions->currentItem();
    auto available = choices.value(item ? item->text(0) : S());
    bool required = loader->currentData() == "forge-only" &&
                    !available.contains("forge-only");
    {
      QSignalBlocker block(vr);
      vr->setChecked(required);
    }
    opti->setCurrentIndex(0);
    update();
    if (required)
      vr->setEnabled(false);
  });
  QObject::connect(vr, &QCheckBox::toggled, &dialog, [&](bool checked) {
    if (checked && loader->currentIndex() == 0 && versions->currentItem() &&
        !choices.value(versions->currentItem()->text(0)).contains("old")) {
      QSignalBlocker block(loader);
      loader->setCurrentIndex(loader->findData(
          choices.value(versions->currentItem()->text(0)).contains("vivecraft")
              ? "fabric-only"
              : "forge-only"));
    }
    update();
  });
  QObject::connect(opti, &QComboBox::currentIndexChanged, &dialog, update);
  QObject::connect(name, &QLineEdit::textChanged, &dialog, update);
  auto filterVersions = [&] {
    QTreeWidgetItem *first = nullptr;
    for (int i = 0; i < versions->topLevelItemCount(); ++i) {
      auto item = versions->topLevelItem(i);
      item->setHidden(
          (!snapshots->isChecked() && item->data(0, Qt::UserRole).toBool()) ||
          !item->text(0).contains(search->text().trimmed(),
                                  Qt::CaseInsensitive));
      if (!first && !item->isHidden())
        first = item;
    }
    if (!versions->currentItem() || versions->currentItem()->isHidden())
      versions->setCurrentItem(first);
    if (versions->currentItem())
      versions->scrollToItem(versions->currentItem());
  };
  QObject::connect(search, &QLineEdit::textChanged, &dialog, filterVersions);
  QObject::connect(snapshots, &QCheckBox::toggled, &dialog, filterVersions);
  filterVersions();
  QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog,
                   &QDialog::accept);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog,
                   &QDialog::reject);
  reset();
  if (editing) {
    const auto kind = editing->kind;
    S key = (kind == "fabric-only" || kind == "vivecraft") ? "fabric-only"
            : (kind == "vanilla" || kind == "old")         ? "vanilla"
                                                           : "forge-only";
    loader->setCurrentIndex(loader->findData(key));
    vr->setChecked(editing->vr());
    opti->setCurrentIndex(kind == "combo" ? 1 : 0);
    update();
  }
  if (!dialog.exec() || !ok->isEnabled() || selected < 0)
    return {};
  if (editing &&
      (editing->id != catalog[selected].id ||
       editing->kind != catalog[selected].kind) &&
      QMessageBox::question(
          parent, dialog.windowTitle(),
          Text::tr(
              "Миры останутся в папке сборки. Перед открытием мира в другой "
              "версии сделайте резервную копию. Моды сохранятся отдельно "
              "для прежней версии и загрузчика. Продолжить?"),
          QMessageBox::Yes | QMessageBox::No,
          QMessageBox::No) != QMessageBox::Yes)
    return {};
  auto v = editing ? change(*editing, catalog.at(selected))
                   : create(catalog.at(selected),
                            name->text().trimmed().isEmpty() ? automatic
                                                             : name->text());
  if (opts.minimum != minimum->value() || opts.maximum != maximum->value()) {
    opts.minimum = minimum->value();
    opts.maximum = maximum->value();
    opts.save(settings, v.dir());
    settings.sync();
  }
  return v;
}
}
