#pragma once
#include "runtime.h"
#include <QtCore>
#include <QtNetwork>
using S = QString;
using O = QJsonObject;
using A = QJsonArray;
using B = QByteArray;
using H = QCryptographicHash;
using Report = std::function<void(S)>;
S str(O o, S k) { return o[k].toString(); }
B read(S path) {
  QFile f(path);
  if (!f.open(QFile::ReadOnly))
    return {};
  return f.readAll();
}
void save(S path, B data) {
  QDir().mkpath(QFileInfo(path).path());
  QSaveFile f(path);
  if (!f.open(QFile::WriteOnly) || f.write(data) != data.size() || !f.commit())
    throw Text::tr("Ошибка записи ") + path;
}
QJsonDocument parse(B b) {
  auto d = QJsonDocument::fromJson(b);
  if (d.isNull())
    throw Text::tr("Некорректный ответ сервера");
  return d;
}
struct Job {
  S path, url, hash;
};
bool valid(const B &data, S hash) {
  return hash.isEmpty()
             ? !data.isEmpty()
             : H::hash(data, hash.size() == 128 ? H::Sha512 : H::Sha1)
                       .toHex() == hash.toLatin1();
}
bool usable(const Job &j, const B &data) {
  if (j.path.endsWith(".json"))
    return !QJsonDocument::fromJson(data).isNull();
  if (j.path.endsWith(".jar"))
    return !data.left(256).trimmed().startsWith('<');
  return true;
}
bool cachedJob(const Job &j) {
  QFile f(j.path);
  if (!f.open(QIODevice::ReadOnly))
    return false;
  if (j.hash.isEmpty())
    return f.size() > 0 &&
           usable(j, j.path.endsWith(".json") ? f.readAll() : f.peek(256));
  H h(j.hash.size() == 128 ? H::Sha512 : H::Sha1);
  return h.addData(&f) && h.result().toHex() == j.hash.toLatin1();
}
struct Net {
  std::unique_ptr<QNetworkAccessManager> net =
      std::make_unique<QNetworkAccessManager>();
  Report report;
  const std::atomic_bool *cancelFlag = nullptr;
  std::function<void(int, int, qint64, qint64, int)> progress;
  int httpStatus = 0;
  Net(Report r) : report(r) { net->setTransferTimeout(45000); }
  void check() {
    if (cancelFlag && cancelFlag->load())
      throw Text::tr("Операция отменена");
  }
  QNetworkRequest request(S url) {
    QUrl u(url);
    if (u.scheme() != "https")
      throw Text::tr("Нужен HTTPS");
    QNetworkRequest r(u);
    r.setRawHeader("User-Agent", "NorthVR/1.0 (Linux; personal launcher)");
    return r;
  }
  static int status(QNetworkReply *p) {
    return p->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  }
  static bool transient(QNetworkReply *p) {
    int code = status(p);
    if (code >= 400)
      return code == 408 || code == 429 || code == 500 || code == 502 ||
             code == 503 || code == 504;
    using R = QNetworkReply;
    switch (p->error()) {
    case R::HostNotFoundError:
    case R::TimeoutError:
    case R::OperationCanceledError:
    case R::RemoteHostClosedError:
    case R::TemporaryNetworkFailureError:
    case R::NetworkSessionFailedError:
    case R::ConnectionRefusedError:
      return true;
    default:
      return false;
    }
  }
  template <class Start, class Finish>
  void run(int count, Start start, Finish finish, int attempts = 3) {
    QList<int> queue;
    for (int i = 0; i < count; ++i)
      queue << i;
    QEventLoop loop;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(100);
    QHash<QNetworkReply *, int> active;
    auto cleanup = qScopeGuard([&] {
      for (auto p : active.keys()) {
        QObject::disconnect(p, nullptr, &loop, nullptr);
        if (!p->isFinished())
          p->abort();
        p->deleteLater();
      }
    });
    for (int round = 0; !queue.empty(); ++round) {
      QList<int> retry;
      int delay = 500 << round;
      while (!queue.empty() || !active.empty()) {
        check();
        while (!queue.empty() && active.size() < 16) {
          int i = queue.takeFirst();
          auto p = start(i, loop);
          active.insert(p, i);
          QObject::connect(p, &QNetworkReply::finished, &loop,
                           &QEventLoop::quit);
        }
        bool done = false;
        for (auto p : active.keys()) {
          if (!p->isFinished())
            continue;
          done = true;
          int i = active.value(p);
          bool ok = false;
          int seconds = p->rawHeader("Retry-After").toInt(&ok);
          bool again =
              round + 1 < attempts && (!p->hasRawHeader("Retry-After") ||
                                       (ok && seconds >= 0 && seconds <= 10));
          if (finish(i, p, again)) {
            retry << i;
            if (ok)
              delay = qMax(delay, seconds * 1000);
          }
          active.remove(p);
          p->deleteLater();
        }
        if (!done)
          loop.exec();
      }
      queue = retry;
      if (!queue.empty()) {
        QDeadlineTimer until(delay);
        while (!until.hasExpired()) {
          check();
          QThread::msleep(qMin<qint64>(100, until.remainingTime()));
        }
      }
    }
    check();
  }
  struct Response {
    B data;
    int code = 0;
    S error;
    bool retryPoll = false;
  };
  QList<Response> batch(QStringList urls, B body = {}, B token = {},
                        bool form = false, int attempts = 3) {
    httpStatus = 0;
    QList<Response> results(urls.size());
    run(
        urls.size(),
        [&](int i, QEventLoop &) {
          auto r = request(urls[i]);
          r.setTransferTimeout(15000);
          if (!token.isEmpty())
            r.setRawHeader("Authorization", "Bearer " + token);
          if (body.isEmpty())
            return net->get(r);
          r.setHeader(QNetworkRequest::ContentTypeHeader,
                      form ? "application/x-www-form-urlencoded"
                           : "application/json");
          return net->post(r, body);
        },
        [&](int i, QNetworkReply *p, bool again) {
          if (again && transient(p))
            return true;
          auto &out = results[i];
          out.code = status(p);
          out.retryPoll = transient(p) && !p->hasRawHeader("Retry-After");
          out.data = p->readAll();
          if (p->error() || out.code >= 400) {
            auto o = QJsonDocument::fromJson(out.data).object();
            if (form && (o["error"] == "authorization_pending" ||
                         o["error"] == "slow_down"))
              return false;
            out.error = QUrl(urls[i]).host() + " • " +
                        (out.code >= 400 ? "HTTP " + S::number(out.code)
                                         : p->errorString());
            if (o.contains("XErr"))
              out.error += " • " + o["XErr"].toVariant().toString();
            if (form && o["error"] == "invalid_grant")
              out.error +=
                  " • " +
                  Text::tr("Сохранённый вход не найден. Войдите снова.");
          }
          return false;
        },
        attempts);
    return results;
  }
  B raw(const Response &r) {
    httpStatus = r.code;
    if (!r.error.isEmpty())
      throw r.error;
    return r.data;
  }
  QJsonDocument get(S url, B body = {}, B token = {}, bool form = false) {
    return parse(raw(batch({url}, body, token, form).first()));
  }
  void fetch(QList<Job> jobs) {
    QList<Job> pending;
    QSet<S> seen;
    for (auto j : jobs) {
      check();
      if (seen.contains(j.path))
        continue;
      seen.insert(j.path);
      if (j.path.contains("../") || j.url.isEmpty())
        throw Text::tr("Некорректный путь загрузки");
      if (!cachedJob(j))
        pending << j;
    }
    int total = pending.size();
    int finished = 0;
    QHash<QNetworkReply *, double> partial;
    qint64 received = 0;
    QElapsedTimer elapsed, throttle;
    elapsed.start();
    throttle.start();
    auto notify = [&](bool force) {
      if (progress && (force || throttle.elapsed() >= 120)) {
        throttle.restart();
        double units = finished;
        for (auto part : partial)
          units += part;
        progress(finished, total, received, elapsed.elapsed(),
                 finished == total ? 1000
                                   : qMin(999, int(1000 * units / total)));
      }
    };

    if (!total)
      return;
    report(Text::tr("Загрузка файлов  %1 / %2").arg(0).arg(total));
    notify(true);
    run(
        total,
        [&](int i, QEventLoop &loop) {
          auto p = net->get(request(pending[i].url));
          QObject::connect(
              p, &QNetworkReply::downloadProgress, &loop,
              [&, p, last = qint64(0)](qint64 bytes, qint64 size) mutable {
                if (size > 0)
                  partial[p] = qBound(0., double(bytes) / size, 1.);
                received += qMax(qint64(0), bytes - last);
                last = bytes;
                notify(false);
              });

          return p;
        },
        [&](int i, QNetworkReply *p, bool again) {
          partial.remove(p);
          const auto &j = pending[i];
          B data = p->readAll();
          if (p->error() || status(p) >= 400 || !valid(data, j.hash) ||
              !usable(j, data)) {
            if (again && (transient(p) || (!p->error() && status(p) < 400)))
              return true;
            throw QUrl(j.url).host() + "/" + QFileInfo(j.path).fileName() +
                " • " +
                (status(p) >= 400 ? "HTTP " + S::number(status(p))
                 : p->error()     ? p->errorString()
                                  : Text::tr("не совпала контрольная сумма"));
          }
          save(j.path, data);
          ++finished;
          notify(finished == total);
          return false;
        });
  }
  O file(S path, O meta) {
    fetch({{path, str(meta, "url"), str(meta, "sha1")}});
    return parse(read(path)).object();
  }
};
#include "catalog.h"
struct Launch {
  S java, dir, main;
  QStringList cp, extra, game;
  S index;
};
#include "loaders.h"
inline void addClient(Launch &l, const Version &v, const O &mc,
                      const S &client) {
  if (v.kind == "oldforge" && l.main == "net.minecraft.launchwrapper.Launch") {
    std::stable_partition(l.cp.begin(), l.cp.end(), [](const S &path) {
      return !QFileInfo(path).fileName().contains("OptiFine",
                                                  Qt::CaseInsensitive);
    });
    l.cp.prepend(absolute(client));
  } else
    l.cp << absolute(client);
  if (str(mc, "minecraftArguments").contains("--userProperties") &&
      !l.game.contains("--userProperties"))
    l.game << "--userProperties" << "{}";
}

Launch install(Net &n, Version v, const Runtime::Options &options) {
  auto absolute = [](S p) { return QFileInfo(p).absoluteFilePath(); };
  S base = "versions/" + v.id + "/";
  O mc = n.file(base + "version.json", v.meta);
  Launch l;
  l.dir = absolute(v.dir());
  if (!QDir().mkpath(l.dir))
    throw Text::tr("Ошибка записи ") + l.dir;
  if (!v.legacy.isEmpty())
    QDir().mkpath(l.dir + "/config");
  l.main = str(mc, "mainClass");
  QList<Job> jobs;
  auto add = [&](S path, O f) {
    jobs.append({path, str(f, "url"), str(f, "sha1")});
  };
  auto runtime = str(mc["javaVersion"].toObject(), "component");
  S rt = "runtime/" + runtime + "/";
  int required = mc.value("javaVersion")["majorVersion"].toInt();
  if (required <= 0 || runtime.isEmpty())
    throw Text::tr("В описании сборки нет версии Java.");
  n.report(Text::tr("Поиск Java %1…").arg(required));
  auto bundled = absolute(rt + "bin/java");
  l.java = Runtime::choose(options, required, bundled);
  if (l.java.isEmpty()) {
    n.report(Text::tr("Установка Java %1…").arg(required));
    O info = n.get("https://launchermeta.mojang.com/v1/products/java-runtime/"
                   "2ec0cc96c44e5a76b9c8b7c39df7210883d12871/all.json")
                 .object()["linux"][runtime][0]["manifest"]
                 .toObject();
    O files = n.file(rt + "manifest.json", info)["files"].toObject();
    if (files.empty())
      throw Text::tr("Java недоступна");
    for (auto k : files.keys())
      if (files.value(k)["type"] == "file")
        add(rt + k, files.value(k)["downloads"]["raw"].toObject());
    n.fetch(jobs);
    jobs.clear();
    for (auto k : files.keys()) {
      QFile f(rt + k);
      if (files.value(k)["executable"].toBool() &&
          !f.setPermissions(f.permissions() | QFile::ExeOwner))
        throw Text::tr("Ошибка прав Java");
      if (files.value(k)["type"] == "link" && !QFileInfo(rt + k).isSymLink()) {
        QDir().mkpath(QFileInfo(rt + k).path());
        QFile::link(files.value(k)["target"].toString(), rt + k);
      }
    }
    auto check = Runtime::inspect(bundled);
    if (!check.valid() || check.major != required)
      throw Text::tr("Загруженная Java не запускается. %1").arg(bundled);
    l.java = bundled;
    save(rt + ".ready", "ok");
  }
  S client = base + v.id + ".jar";
  if (!QFile::exists(client) && QFile::exists(base + "client.jar"))
    QFile::rename(base + "client.jar", client);
  add(client, mc.value("downloads")["client"].toObject());
  n.fetch(jobs);
  jobs.clear();
  if (v.kind == "vivecraft" || v.kind == "fabric-only") {
    S profile = v.dir() + "/fabric.json";
    auto isProfile = [](O obj) {
      return !str(obj, "mainClass").isEmpty() &&
             !obj["libraries"].toArray().isEmpty();
    };
    O fab = QJsonDocument::fromJson(read(profile)).object();
    if (!isProfile(fab)) {
      S url = "https://meta.fabricmc.net/v2/versions/loader/" + v.id;
      S loader;
      for (QJsonValue item : n.get(url).array())
        if (item["loader"]["stable"].toBool()) {
          loader = item["loader"]["version"].toString();
          break;
        }
      if (loader.isEmpty())
        throw Text::tr("Нет стабильного Fabric Loader");
      fab = n.get(url + "/" + loader + "/profile/json").object();
      if (!isProfile(fab))
        throw Text::tr("Некорректный ответ сервера");
      save(profile, QJsonDocument(fab).toJson());
    }

    l.main = str(fab, "mainClass");
    for (auto arg : fab.value("arguments")["jvm"].toArray())
      if (arg.isString())
        l.extra << arg.toString();
    for (QJsonValue x : fab["libraries"].toArray()) {
      auto f = x.toObject();
      auto a = str(f, "name").split(':');
      if (a.size() != 3)
        throw Text::tr("Неизвестная библиотека Fabric");
      S path = a[0].replace('.', '/') + "/" + a[1] + "/" + a[2] + "/" + a[1] +
               "-" + a[2] + ".jar";
      jobs.append({"libraries/" + path, str(f, "url") + path, str(f, "sha1")});
      l.cp << absolute("libraries/" + path);
    }
  }
  if (!v.mod.empty()) {
    O mod;
    for (QJsonValue x : v.mod["files"].toArray())
      if (x["primary"].toBool()) {
        mod = x.toObject();
        break;
      }
    if (mod.empty())
      throw Text::tr("Нет файла Vivecraft");
    jobs.append({v.dir() + "/mods/vivecraft.jar", str(mod, "url"),
                 mod.value("hashes")["sha512"].toString()});
  }
  if (!v.forge.isEmpty() || !v.legacy.isEmpty())
    configure(n, l, v, mc, client);
  QStringList natives;
  S nat = l.dir + "/natives";
  QDir().mkpath(nat);
  l.extra << "-Djava.library.path=" + nat
          << "-Dorg.lwjgl.system.SharedLibraryExtractPath=" + nat
          << "-Dlog4j2.formatMsgNoLookups=true";
  auto logging = mc.value("logging")["client"].toObject();
  if (logging.contains("file")) {
    O file = logging["file"].toObject();
    S cfg = base + str(file, "id");
    n.fetch({{cfg, str(file, "url"), str(file, "sha1")}});
    auto xml = read(cfg);
    if (xml.contains("<filters>")) {
      xml.replace("<filters>", R"xml(<filters>
        <RegexFilter regex="(?is).*(session id is|--accessToken).*" onMatch="DENY" onMismatch="NEUTRAL"/>)xml");
      cfg = base + "northvr-log.xml";
      save(cfg, xml);
    }
    l.extra << str(logging, "argument").replace("${path}", absolute(cfg));
  }
  for (QJsonValue x : mc["libraries"].toArray()) {
    auto rules = x["rules"].toArray();
    bool ok = rules.empty();
    for (QJsonValue r : rules) {
      auto os = r["os"];
      if (os.isUndefined() ||
          (os["name"] == "linux" &&
           (os["arch"].isUndefined() || os["arch"] == "x86_64")))
        ok = r["action"] == "allow";
    }
    if (!ok)
      continue;
    S classifier = x["natives"]["linux"].toString().replace("${arch}", "64");
    if (!classifier.isEmpty()) {
      auto native = x["downloads"]["classifiers"][classifier].toObject();
      if (!native.empty()) {
        S p = "libraries/" + str(native, "path");
        add(p, native);
        natives << p;
      }
    }
    auto f = x["downloads"]["artifact"].toObject();
    if (f.empty())
      continue;
    S path = "libraries/" + str(f, "path");
    if (!str(f, "url").isEmpty() || !QFile::exists(path))
      add(path, f);
    l.cp << absolute(path);
  }
  addClient(l, v, mc, client);
  O idx = mc["assetIndex"].toObject();
  l.index = str(idx, "id");
  O objects =
      n.file("assets/indexes/" + l.index + ".json", idx)["objects"].toObject();
  QSet<S> seen;
  for (QJsonValue x : objects) {
    S h = x["hash"].toString();
    if (seen.contains(h))
      continue;
    seen.insert(h);
    S path = h.left(2) + "/" + h;
    jobs.append({"assets/objects/" + path,
                 "https://resources.download.minecraft.net/" + path, h});
  }
  n.fetch(jobs);
  for (auto jar : natives)
    extractNatives(jar, nat);
  return l;
}
