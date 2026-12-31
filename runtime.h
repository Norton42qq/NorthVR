#pragma once
#include "language.h"
#include <unistd.h>

namespace Runtime {
inline int physicalMiB() {
  const qint64 pages = sysconf(_SC_PHYS_PAGES), size = sysconf(_SC_PAGESIZE);
  return pages > 0 && size > 0 ? int(pages * size / (1024 * 1024)) : 0;
}
inline int memoryLimit() {
  const int total = physicalMiB();
  return total ? qMax(512, total) : 65536;
}
struct Options {
  QString java;
  int minimum = 512, maximum = qMin(4096, memoryLimit());
  QStringList arguments() const {
    if (minimum < 128 || maximum < 512 || minimum > maximum ||
        maximum > memoryLimit())
      throw Text::tr("Проверьте объём памяти в настройках Java.");
    return {QString("-Xms%1M").arg(minimum), QString("-Xmx%1M").arg(maximum)};
  }
  static QString key(const QString &dir) {
    return dir.isEmpty() ? "java/default"
                         : "java/instances/" + QFileInfo(dir).fileName();
  }
  static Options load(QSettings &s, const QString &dir = {}) {
    QString keyName = key(dir);
    if (!dir.isEmpty() && !s.contains(keyName + "/maximum"))
      keyName = key({});
    Options o;
    o.java = s.value(keyName + "/path").toString();
    o.maximum = qBound(512, s.value(keyName + "/maximum", o.maximum).toInt(),
                       memoryLimit());
    o.minimum = qBound(128, s.value(keyName + "/minimum", o.minimum).toInt(),
                       o.maximum);
    return o;
  }
  void save(QSettings &s, const QString &dir = {}) const {
    QString keyName = key(dir);
    s.setValue(keyName + "/path", java);
    s.setValue(keyName + "/minimum", minimum);
    s.setValue(keyName + "/maximum", maximum);
  }
};

struct Info {
  QString path, version, vendor, arch;
  int major = 0;
  bool valid() const {
    return major > 0 &&
           (arch == "amd64" || arch == "x86_64" || arch == "x86-64");
  }
};
inline Info inspect(const QString &file) {
  Info result;
  QFileInfo f(file);
  if (!f.isFile() || !f.isExecutable())
    return result;
  result.path = f.absoluteFilePath();
  QProcess process;
  process.setProcessChannelMode(QProcess::MergedChannels);
  process.start(result.path, {"-XshowSettings:properties", "-version"});
  if (!process.waitForFinished(4500)) {
    process.kill();
    process.waitForFinished(500);
    return result;
  }
  if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
    return result;
  const auto lines = QString::fromLocal8Bit(process.readAll()).split('\n');
  for (const auto &line : lines) {
    auto key = line.section('=', 0, 0).trimmed();
    auto value = line.section('=', 1).trimmed();
    if (key == "java.vendor")
      result.vendor = value;
    if (key == "os.arch")
      result.arch = value;
    if (key == "java.version")
      result.version = value;
    if (key == "java.specification.version") {
      if (value.startsWith("1."))
        value.remove(0, 2);
      result.major = value.section('.', 0, 0).toInt();
    }
  }
  return result;
}
inline QStringList candidates(const QString &preferred = {}) {
  QStringList paths;
  QSet<QString> seen;
  auto add = [&](QString path) {
    QFileInfo f(path);
    if (path.isEmpty() || !f.isAbsolute() || !f.isFile() || !f.isExecutable())
      return;
    auto real = f.canonicalFilePath();
    if (real.isEmpty() || seen.contains(real))
      return;
    seen.insert(real);
    paths << real;
  };
  auto scan = [&](const QString &parent,
                  const QStringList &names = QStringList{"*"}) {
    QDir dir(parent);
    for (const auto &folder :
         dir.entryList(names, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
      add(dir.filePath(folder + "/bin/java"));
  };
  add(preferred);
  scan(QDir("runtime").absolutePath());
  QString home = qEnvironmentVariable("JAVA_HOME");
  if (!home.isEmpty())
    add(home + "/bin/java");
  add(QStandardPaths::findExecutable("java"));
  scan("/usr/lib/jvm");
  scan("/usr/local/lib/jvm");
  scan("/opt", {"jdk*", "jre*", "java*", "openjdk*"});
  scan(QDir::homePath() + "/.sdkman/candidates/java");
  scan(QDir::homePath() + "/.jdks");
  return paths;
}
inline QList<Info> scan(const QStringList &extra) {
  auto paths = candidates();
  for (auto &path : extra)
    if (!path.isEmpty() && !paths.contains(path))
      paths << path;
  QList<Info> all;
  for (const auto &path : paths) {
    auto info = inspect(path);
    if (info.valid())
      all << info;
  }
  std::stable_sort(all.begin(), all.end(), [](const Info &a, const Info &b) {
    return a.major > b.major;
  });
  return all;
}
inline QString choose(const Options &options, int major,
                      const QString &preferred) {
  options.arguments();
  if (!options.java.isEmpty()) {
    auto found = inspect(options.java);
    if (!found.valid())
      throw Text::tr("Не удалось запустить 64-битную Java. Проверьте путь в "
                     "настройках. %1")
          .arg(options.java);
    if (major > 0 && found.major != major)
      throw Text::tr("Для этой сборки требуется Java %1. Выбрана Java %2. В "
                     "настройках выберите подходящую версию или автовыбор.")
          .arg(major)
          .arg(found.major);
    return found.path;
  }
  for (const auto &path : candidates(preferred)) {
    auto found = inspect(path);
    if (found.valid() && found.major == major)
      return found.path;
  }
  return {};
}
}
