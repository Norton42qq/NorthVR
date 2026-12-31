#pragma once
#include "folders.h"
#include "runtime.h"
#include "vr.h"
#include <QtConcurrent>
#include <QtWidgets>

class Preferences final : public QDialog {
  QSettings &settings;
  const QString dir;
  const int required;
  Runtime::Options defaults, local;
  bool useDefault;
  int editScope = 0;
  bool updating = false;
  QFutureWatcher<QList<Runtime::Info>> watcher;
  QList<Runtime::Info> detected;
  QString newFile;
  QTabWidget *tabs = new QTabWidget;
  QComboBox *scope = new QComboBox, *language = new QComboBox,
            *theme = new QComboBox, *manager = new QComboBox;
  QCheckBox *inherit = new QCheckBox, *minimize = new QCheckBox;
  QGroupBox *javaBox, *memoryBox;
  QTreeWidget *runtimes = new QTreeWidget;
  QSpinBox *minimum = new QSpinBox, *maximum = new QSpinBox;
  QSlider *slider = new QSlider(Qt::Horizontal);
  QLabel *javaInfo = new QLabel, *memoryInfo = new QLabel;
  QPushButton *detect, *browse;
  QDialogButtonBox *buttons;
  static int requiredMajor(const QString &id) {
    QFile file("versions/" + id + "/version.json");
    if (id.isEmpty() || !file.open(QFile::ReadOnly))
      return 0;
    return QJsonDocument::fromJson(file.readAll())
        .object()
        .value("javaVersion")["majorVersion"]
        .toInt();
  }
  static QString managerName(const QString &id) {
    if (id == "pcmanfm-qt")
      return "PCManFM-Qt";
    if (id == "pcmanfm")
      return "PCManFM";
    return id.left(1).toUpper() + id.mid(1);
  }
  QWidget *generalPage() {
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(14);
    auto appearance = new QGroupBox(Text::tr("Оформление"));
    auto form = new QFormLayout(appearance);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    language->setObjectName("language");
    language->addItem("Русский", "ru");
    language->addItem("English", "en");
    language->setCurrentIndex(
        qMax(0, language->findData(settings.value("language", "ru"))));
    theme->setObjectName("theme");
    theme->addItem(Text::tr("Системная"), "system");
    for (auto name : QStringList{"Breeze Light", "Breeze Dark"})
      theme->addItem(name, name);
    theme->setCurrentIndex(
        qMax(0, theme->findData(settings.value("theme", "system"))));
    form->addRow(Text::tr("Язык интерфейса"), language);
    form->addRow(Text::tr("Цветовая схема"), theme);
    layout->addWidget(appearance);
    auto folders = new QGroupBox(Text::tr("Папки"));
    auto folderLayout = new QFormLayout(folders);
    folderLayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    manager->setObjectName("manager");
    const auto exe = QFileInfo(Folders::program({})).baseName();
    manager->addItem(exe.isEmpty()
                         ? Text::tr("Автоматически")
                         : Text::tr("Автоматически (%1)").arg(managerName(exe)),
                     QString());
    for (const auto &name : Folders::managers) {
      bool available = !Folders::program(name).isEmpty();
      if (!available && name != "dolphin" && name != "nautilus" &&
          name != "thunar" && settings.value("manager") != name)
        continue;
      manager->addItem(
          available ? managerName(name)
                    : Text::tr("%1 (не установлен)").arg(managerName(name)),
          name);
      if (!available)
        static_cast<QStandardItemModel *>(manager->model())
            ->item(manager->count() - 1)
            ->setEnabled(false);
    }
    const auto selectedManager = settings.value("manager").toString();
    if (!Folders::program(selectedManager).isEmpty())
      manager->setCurrentIndex(qMax(0, manager->findData(selectedManager)));
    folderLayout->addRow(Text::tr("Файловый менеджер"), manager);
    auto location = new QLineEdit(QDir::currentPath());
    location->setReadOnly(true);
    location->setCursorPosition(0);
    auto open = new QPushButton(Text::tr("Открыть"));
    connect(open, &QPushButton::clicked, this, [this] {
      auto message = Folders::launch(manager->currentData().toString(),
                                     QDir::currentPath());
      if (!message.isEmpty())
        QMessageBox::warning(this, "NorthVR", message);
    });
    auto path = new QHBoxLayout;
    path->addWidget(location);
    path->addWidget(open);
    folderLayout->addRow(Text::tr("Данные NorthVR"), path);
    int fieldWidth =
        fontMetrics().horizontalAdvance(Text::tr("Файловый менеджер")) + 16;
    for (auto fields : {form, folderLayout}) {
      for (int row = 0; row < fields->rowCount(); ++row) {
        auto label = qobject_cast<QLabel *>(
            fields->itemAt(row, QFormLayout::LabelRole)->widget());
        label->setMinimumWidth(fieldWidth);
        label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
      }
    }
    layout->addWidget(folders);
    auto launch = new QGroupBox(Text::tr("Запуск игры"));
    auto opts = new QVBoxLayout(launch);
    minimize->setText(Text::tr("Сворачивать лаунчер во время игры"));
    minimize->setChecked(settings.value("minimize", false).toBool());
    opts->addWidget(minimize);
    layout->addWidget(launch);
    layout->addStretch();
    return page;
  }
  QWidget *javaPage(const QString &label) {
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(10);
    auto top = new QHBoxLayout;
    top->addWidget(new QLabel(Text::tr("Область действия")));
    scope->setObjectName("scope");
    scope->addItem(Text::tr("Все сборки"));
    if (!dir.isEmpty())
      scope->addItem(label);
    scope->setEnabled(!dir.isEmpty());
    inherit->setText(Text::tr("Как для всех сборок"));
    inherit->setObjectName("inherit");
    top->addWidget(scope, 1);
    top->addWidget(inherit);
    layout->addLayout(top);
    javaBox = new QGroupBox(Text::tr("Версия Java"));
    auto javaLayout = new QVBoxLayout(javaBox);
    runtimes->setObjectName("runtimes");
    runtimes->setRootIsDecorated(false);
    runtimes->setHeaderLabels(
        {Text::tr("Версия"), Text::tr("Поставщик"), Text::tr("Путь к Java")});
    runtimes->setColumnWidth(0, 155);
    runtimes->setColumnWidth(1, 128);
    runtimes->setAlternatingRowColors(true);
    runtimes->setTextElideMode(Qt::ElideMiddle);
    runtimes->setMinimumHeight(155);
    javaLayout->addWidget(runtimes);
    auto actions = new QHBoxLayout;
    javaInfo->setTextFormat(Qt::PlainText);
    javaInfo->setWordWrap(true);
    javaInfo->setMinimumHeight(2 * fontMetrics().lineSpacing() + 4);
    actions->addWidget(javaInfo, 1);
    detect = new QPushButton(Text::tr("Автопоиск"));
    browse = new QPushButton(Text::tr("Выбрать файл…"));
    actions->addWidget(detect);
    actions->addWidget(browse);
    javaLayout->addLayout(actions);
    layout->addWidget(javaBox, 1);
    memoryBox = new QGroupBox(Text::tr("Память игры"));
    auto grid = new QGridLayout(memoryBox);
    minimum->setObjectName("minimum");
    maximum->setObjectName("maximum");
    for (auto box : {minimum, maximum}) {
      box->setRange(box == minimum ? 128 : 512, Runtime::memoryLimit());
      box->setSuffix(Text::tr(" МиБ"));
      box->setSingleStep(256);
      box->setKeyboardTracking(false);
    }
    grid->addWidget(new QLabel(Text::tr("Начальная")), 0, 0);
    grid->addWidget(minimum, 0, 1);
    grid->setColumnStretch(2, 1);
    grid->addWidget(new QLabel(Text::tr("Максимум")), 0, 3);
    grid->addWidget(maximum, 0, 4);
    slider->setRange(512, Runtime::memoryLimit());
    slider->setAccessibleName(Text::tr("Максимум памяти"));
    slider->setPageStep(1024);
    slider->setSingleStep(256);
    grid->addWidget(slider, 1, 0, 1, 5);
    memoryInfo->setWordWrap(true);
    grid->addWidget(memoryInfo, 2, 0, 1, 5);
    layout->addWidget(memoryBox);
    connect(slider, &QSlider::valueChanged, this, [this](int value) {
      if (updating)
        return;
      maximum->setValue(
          value == slider->maximum() ? value : ((value + 128) / 256) * 256);
    });
    connect(maximum, &QSpinBox::valueChanged, this, [this](int value) {
      if (updating)
        return;
      if (value < minimum->value())
        minimum->setValue(value);
      memoryChanged();
    });
    connect(minimum, &QSpinBox::valueChanged, this, [this](int value) {
      if (updating)
        return;
      if (value > maximum->value())
        maximum->setValue(value);
      memoryChanged();
    });
    connect(scope, &QComboBox::currentIndexChanged, this, [this](int index) {
      editScope = index;
      showOptions();
    });
    connect(inherit, &QCheckBox::toggled, this, [this](bool on) {
      if (updating)
        return;
      if (useDefault && !on)
        local = defaults;
      useDefault = on;
      showOptions();
    });
    connect(runtimes, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem *item) {
              if (updating || !item)
                return;
              edited().java = item->data(0, Qt::UserRole).toString();
              showInfo();
            });
    connect(browse, &QPushButton::clicked, this, [this] {
      auto path = QFileDialog::getOpenFileName(
          this, Text::tr("Выберите исполняемый файл Java"),
          edited().java.isEmpty() ? "/usr/lib/jvm" : edited().java,
          Text::tr("Java (java);;Все файлы (*)"));
      if (!path.isEmpty())
        search(path);
    });
    connect(detect, &QPushButton::clicked, this, [this] { search(); });
    return page;
  }
  Runtime::Options &edited() {
    return editScope && !useDefault ? local : defaults;
  }
  void showOptions() {
    updating = true;
    inherit->setVisible(editScope == 1);
    inherit->setChecked(useDefault);
    bool enabled = !editScope || !useDefault;
    javaBox->setEnabled(enabled);
    memoryBox->setEnabled(enabled);
    auto &o = edited();
    minimum->setValue(o.minimum);
    maximum->setValue(o.maximum);
    runtimes->clear();
    auto automatic = new QTreeWidgetItem(
        runtimes, {Text::tr("Автовыбор"), "", Text::tr("По версии Minecraft")});
    automatic->setSizeHint(0, QSize(0, 26));
    auto selected = automatic;
    for (const auto &r : detected) {
      auto item = new QTreeWidgetItem(runtimes, {r.version, r.vendor, r.path});
      item->setSizeHint(0, QSize(0, 26));
      item->setToolTip(2, r.path);
      item->setData(0, Qt::UserRole, r.path);
      item->setData(1, Qt::UserRole, r.major);
      if (r.path == o.java)
        selected = item;
    }
    if (!o.java.isEmpty() && selected == automatic) {
      selected =
          new QTreeWidgetItem(runtimes, {Text::tr("Недоступна"), "", o.java});
      selected->setData(0, Qt::UserRole, o.java);
    }
    runtimes->setCurrentItem(selected);
    updating = false;
    memoryChanged();
    showInfo();
  }
  void memoryChanged() {
    auto &opt = edited();
    opt.maximum = maximum->value();
    opt.minimum = minimum->value();
    QSignalBlocker block(slider);
    slider->setValue(opt.maximum);
    int total = Runtime::physicalMiB();
    auto amount = [](int n) { return QLocale().toString(n / 1024.0, 'f', 1); };
    QString text = Text::tr("Лимит %1 ГиБ").arg(amount(opt.maximum));
    if (total)
      text += Text::tr(" из %1 ГиБ на компьютере").arg(amount(total));
    if (total && opt.maximum > total * 0.75)
      text += Text::tr(". Оставьте больше памяти для системы и VR.");
    memoryInfo->setText(text);
  }
  void showInfo() {
    if (watcher.isRunning()) {
      javaInfo->setText(Text::tr("Поиск установленных версий Java…"));
      return;
    }
    auto item = runtimes->currentItem();
    if (!item)
      return;
    const auto selected = item->data(1, Qt::UserRole).toInt();
    if (edited().java.isEmpty())
      javaInfo->setText(required
                            ? Text::tr("Для выбранной сборки нужна Java %1. "
                                       "Если её нет, NorthVR скачает её.")
                                  .arg(required)
                            : Text::tr("NorthVR подберёт установленную Java "
                                       "или скачает нужную версию."));
    else if (!selected)
      javaInfo->setText(
          Text::tr("Укажите рабочую 64-битную Java или выберите автовыбор."));
    else if (required && selected != required)
      javaInfo->setText(
          Text::tr("Выбрана Java %1. Для текущей сборки нужна Java %2.")
              .arg(selected)
              .arg(required));
    else
      javaInfo->setText(
          Text::tr("Java %1, 64 бита. Проверка пройдена.").arg(selected));
  }
  void search(QString file = {}) {
    newFile = file;
    for (QWidget *control :
         QList<QWidget *>{detect, browse, runtimes, scope, inherit,
                          buttons->button(QDialogButtonBox::Save)})
      control->setEnabled(false);
    watcher.setFuture(QtConcurrent::run(
        Runtime::scan, QStringList{defaults.java, local.java, file}));
    showInfo();
  }
  QCheckBox *monado = new QCheckBox("Monado (OpenXR)");
  QLineEdit *xr = new QLineEdit, *bridge = new QLineEdit;
  QWidget *vrPage() {
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    auto o = VR::Options::load(settings);
    monado->setObjectName("monado");
    layout->addWidget(monado);
    auto hint = new QLabel(Text::tr(
        "Для сборок Vivecraft. Если выключено, игра использует системную среду "
        "VR. Перед запуском Monado закройте SteamVR."));
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto box = new QGroupBox("Monado");
    auto form = new QFormLayout(box);
    xr->setText(o.xr);
    bridge->setText(o.bridge);
    for (auto field : {xr, bridge}) {
      auto row = new QHBoxLayout;
      auto browse = new QPushButton(Text::tr("Обзор…"));
      row->addWidget(field);
      row->addWidget(browse);
      form->addRow(field == xr ? "OpenXR JSON" : "xrizer / OpenComposite", row);
      connect(browse, &QPushButton::clicked, this, [this, field] {
        auto path = field == xr
                        ? QFileDialog::getOpenFileName(
                              this, "Monado", field->text(), "JSON (*.json)")
                        : QFileDialog::getExistingDirectory(
                              this, "xrizer / OpenComposite", field->text());
        if (!path.isEmpty())
          field->setText(path);
      });
    }
    layout->addWidget(box);
    layout->addStretch();
    connect(monado, &QCheckBox::toggled, box, &QWidget::setEnabled);
    box->setEnabled(o.enabled);
    monado->setChecked(o.enabled);
    return page;
  }
  void saveSettings() {
    for (const auto &o :
         QList<Runtime::Options>{defaults, useDefault ? defaults : local}) {
      if (!o.java.isEmpty() &&
          std::none_of(detected.begin(), detected.end(),
                       [&](const auto &info) { return info.path == o.java; })) {
        tabs->setCurrentIndex(0);
        scope->setCurrentIndex(o.java == defaults.java ? 0 : 1);
        QMessageBox::warning(
            this, "NorthVR",
            Text::tr("Укажите рабочую 64-битную Java или выберите автовыбор."));
        return;
      }
    }
    VR::Options vr{monado->isChecked(), xr->text().trimmed(),
                   bridge->text().trimmed()};
    try {
      vr.environment(false);
    } catch (QString e) {
      tabs->setCurrentIndex(2);
      QMessageBox::warning(this, "Monado", e);
      return;
    }
    settings.setValue("vr/monado", vr.enabled);
    settings.setValue("vr/runtime", vr.xr);
    settings.setValue("vr/bridge", vr.bridge);
    defaults.save(settings);
    if (!dir.isEmpty()) {
      if (useDefault)
        settings.remove(Runtime::Options::key(dir));
      else
        local.save(settings, dir);
    }
    settings.setValue("language", language->currentData());
    settings.setValue("theme", theme->currentData());
    settings.setValue("manager", manager->currentData());
    settings.setValue("minimize", minimize->isChecked());
    settings.sync();
    if (settings.status() != QSettings::NoError) {
      QMessageBox::warning(this, "NorthVR",
                           Text::tr("Не удалось сохранить настройки."));
      return;
    }
    accept();
  }

public:
  Preferences(QSettings &s, QString gameDir, QString id, QString gameLabel,
              QWidget *parent)
      : QDialog(parent), settings(s), dir(gameDir), required(requiredMajor(id)),
        defaults(Runtime::Options::load(s)),
        local(Runtime::Options::load(s, dir)),
        useDefault(dir.isEmpty() ||
                   !s.contains(Runtime::Options::key(dir) + "/maximum")) {
    setWindowTitle(Text::tr("Настройки NorthVR"));
    resize(740, 535);
    auto layout = new QVBoxLayout(this);
    tabs->addTab(javaPage(gameLabel), Text::tr("Java и память"));
    tabs->addTab(generalPage(), Text::tr("Общие"));
    tabs->addTab(vrPage(), "VR");
    layout->addWidget(tabs);
    buttons =
        new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setDefault(true);
    for (auto button : buttons->buttons())
      button->setIcon({});
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this,
            &Preferences::saveSettings);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(&watcher, &QFutureWatcher<QList<Runtime::Info>>::finished, this,
            [this] {
              detected = watcher.result();
              bool badFile = false;
              if (!newFile.isEmpty()) {
                badFile = std::none_of(
                    detected.cbegin(), detected.cend(),
                    [&](const auto &r) { return r.path == newFile; });
                if (!badFile)
                  edited().java = newFile;
              }
              for (QWidget *control :
                   QList<QWidget *>{detect, browse, runtimes, inherit,
                                    buttons->button(QDialogButtonBox::Save)})
                control->setEnabled(true);
              scope->setEnabled(!dir.isEmpty());
              showOptions();
              if (badFile)
                javaInfo->setText(Text::tr(
                    "Файл не прошёл проверку Java. Выбор не изменён."));
            });
    scope->setCurrentIndex(useDefault ? 0 : 1);
    showOptions();
    search();
  }
};
