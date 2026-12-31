#pragma once
S absolute(S p) { return QFileInfo(p).absoluteFilePath(); }
B unpack(S jar, S entry) {
  QProcess p;
  p.start("unzip", {"-p", absolute(jar), entry});
  if (!p.waitForFinished(60000) || p.exitCode() > 1)
    throw Text::tr("Не удалось прочитать %1 из %2").arg(entry, jar);
  B bytes = p.readAllStandardOutput();
  if (bytes.isEmpty())
    throw Text::tr("Нет %1 в %2").arg(entry, jar);
  return bytes;
}
void runJava(Net &n, S java, QStringList args, S log) {
  QProcess p;
  p.setProcessChannelMode(QProcess::MergedChannels);
  p.setStandardOutputFile(log);
  p.start(java, args);
  if (!p.waitForStarted())
    throw p.errorString();
  try {
    while (!p.waitForFinished(1500) && p.state() != QProcess::NotRunning)
      n.report(Text::tr("Установка • ") + log);
  } catch (...) {
    p.kill();
    p.waitForFinished();
    throw;
  }
  if (p.exitStatus() != QProcess::NormalExit || p.exitCode())
    throw Text::tr("Ошибка установки. Журнал ") + absolute(log);
}
S optiJar(Net &n, S name) {
  if (!name.contains(
          QRegularExpression("^(preview_)?OptiFine_[A-Za-z0-9._]+[.]jar$")))
    throw Text::tr("Некорректное имя OptiFine");
  S path = "installers/" + name;
  if (!read(path).startsWith("PK")) {
    S host = "https://optifine.net/";
    S html = S::fromUtf8(webText(n, host + "adloadx?f=" + name));
    auto m =
        QRegularExpression("downloadx[?]f=" + QRegularExpression::escape(name) +
                           "&(?:amp;)?x=([A-Za-z0-9]+)")
            .match(html);
    if (!m.hasMatch())
      throw Text::tr("OptiFine недоступен. Поместите %1 в %2")
          .arg(name, absolute("installers"));
    B jar = webText(n, host + "downloadx?f=" + name + "&x=" + m.captured(1));
    if (!jar.startsWith("PK"))
      throw Text::tr("Сайт OptiFine не выдал ") + name;
    save(path, jar);
  }
  unpack(path, "optifine/OptiFineTweaker.class");
  return path;
}
void forgeInstall(Net &n, Launch &l, S id, S number) {
  S tag = id + "-" + number;
  if (!tag.contains(QRegularExpression("^[0-9.]+-[0-9.]+$")))
    throw Text::tr("Неверная версия Forge");
  S path = "installers/forge-" + tag + "-installer.jar";
  S url = "https://maven.minecraftforge.net/net/minecraftforge/forge/" + tag +
          "/forge-" + tag + "-installer.jar";
  S marker = path + ".done";
  S output = "libraries/net/minecraftforge/forge/" + tag + "/forge-" + tag +
             "-client.jar";
  auto state = read(marker);
  if (state == "ok" && QFileInfo(output).size() > 0) {
    save(marker, "client");
    state = "client";
  }
  if (state.isEmpty() || QFileInfo(path).size() <= 0 ||
      (state == "client" && QFileInfo(output).size() <= 0)) {
    S hash = S::fromLatin1(webText(n, url + ".sha1")).trimmed().left(40);
    if (hash.size() != 40)
      throw Text::tr("Нет контрольной суммы Forge");
    n.fetch({{path, url, hash}});
    if (!QFile::exists("launcher_profiles.json"))
      save("launcher_profiles.json", R"({"profiles":{}})");
    runJava(n, l.java,
            {"-jar", absolute(path), "--installClient", QDir::currentPath()},
            path + ".log");
    save(marker, QFileInfo(output).size() > 0 ? "client" : "ok");
  }
}
void arguments(Launch &l, O profile, S id) {
  l.main = str(profile, "mainClass");
  for (QJsonValue arg : profile.value("arguments")["jvm"].toArray()) {
    if (!arg.isString())
      continue;
    S s = arg.toString();
    s.replace("${library_directory}", absolute("libraries"))
        .replace("${classpath_separator}", ":")
        .replace("${version_name}", id)
        .replace("${natives_directory}", l.dir + "/natives");
    l.extra << s;
  }
  for (QJsonValue arg : profile.value("arguments")["game"].toArray())
    if (arg.isString())
      l.game << arg.toString();
  auto matches = QRegularExpression("--tweakClass\\s+(\\S+)")
                     .globalMatch(str(profile, "minecraftArguments"));
  while (matches.hasNext())
    l.game << "--tweakClass" << matches.next().captured(1);
}
S mavenPath(S name) {
  auto a = name.split(':');
  if (a.size() < 3 || name.contains(".."))
    throw Text::tr("Неверная библиотека ") + name;
  return a[0].replace('.', '/') + "/" + a[1] + "/" + a[2] + "/" + a[1] + "-" +
         a[2] + (a.size() > 3 ? "-" + a[3] : "") + ".jar";
}
void configure(Net &n, Launch &l, Version v, O &mc, S client) {
  O profile;
  if (v.legacy.isEmpty()) {
    forgeInstall(n, l, v.id, v.forge);
    S jar = "installers/forge-" + v.id + "-" + v.forge + "-installer.jar";
    profile = parse(unpack(jar, "version.json")).object();
    if (!v.opti.isEmpty()) {
      S src = optiJar(n, v.opti);
      save(l.dir + "/mods/OptiFine.jar", read(src));
    }
  } else {
    S jar = "installers/vivecraft-" + v.id + ".jar";
    n.fetch({{jar, v.legacy, {}}});
    bool forge = v.kind == "oldforge";
    profile = parse(unpack(jar, forge ? "version-forge.json" : "version.json"))
                  .object();
    if (profile["inheritsFrom"] != v.id)
      throw Text::tr("Версия архива Vivecraft не совпала");
    save(v.dir() + "/vivecraft.jar", unpack(jar, "version.jar"));
    QProcess entries;
    entries.start("unzip", {"-Z1", absolute(jar)});
    if (!entries.waitForFinished() || entries.exitCode() > 1)
      throw Text::tr("Ошибка распаковки ") + jar;
    auto files = entries.readAllStandardOutput().split('\n');
    for (const B &entry : files) {
      if (!entry.startsWith("linux64/") || !entry.endsWith(".so") ||
          entry.count('/') != 1)
        continue;
      save(v.dir() + "/" + S::fromUtf8(entry), unpack(jar, S::fromUtf8(entry)));
    }
    if (QFile::exists(l.dir + "/linux64/libopenvr_api.so"))
      l.extra << "-Djna.library.path=" + l.dir + "/linux64";
  }
  arguments(l, profile, v.id);
  if (v.kind == "oldforge") {
    int i = l.game.indexOf("--fml.forgeVersion");
    if (i >= 0)
      forgeInstall(n, l, v.id, l.game.value(i + 1));
  }
  A libs;
  QSet<S> replace;
  QHash<S, O> originals;
  for (QJsonValue lib : mc["libraries"].toArray())
    originals.insert(lib["name"].toString(), lib.toObject());
  for (QJsonValue x : profile["libraries"].toArray()) {
    O f = x.toObject();
    S name = str(f, "name");
    if (name.startsWith("com.mtbs3d:minecrift:")) {
      l.cp << l.dir + "/vivecraft.jar";
      continue;
    }
    if (name.startsWith("optifine:OptiFine:")) {
      S build = name.section(':', 2, 2);
      bool patch = build.endsWith("_LIB");
      if (patch)
        build.chop(4);
      S jar = optiJar(n, (build.contains("_pre") ? S("preview_") : S()) +
                             "OptiFine_" + build + ".jar");
      S dest = v.dir() + "/optifine-lib.jar";
      if (patch) {
        const S stamp = dest + ".sha1";
        B hash = read(stamp);
        if (hash.size() != 40 || !valid(read(dest), hash)) {
          QTemporaryDir tmp(v.dir() + "/.patch-XXXXXX");
          if (!tmp.isValid())
            throw Text::tr("Ошибка записи ") + dest;
          S output = tmp.filePath("optifine.jar");
          runJava(n, l.java,
                  {"-cp", jar, "optifine.Patcher", client, jar, output},
                  dest + ".log");
          unpack(output, "optifine/OptiFineTweaker.class");
          auto bytes = read(output);
          save(dest, bytes);
          save(stamp, H::hash(bytes, H::Sha1).toHex());
        }
      }
      l.cp << absolute(patch ? dest : jar);
      continue;
    }
    if (name.startsWith("net.minecraftforge:forge:") && !v.legacy.isEmpty()) {
      S ver = name.section(':', 2, 2);
      if (v.id.startsWith("1.16") || v.id.startsWith("1.18") ||
          v.id.startsWith("1.19")) {
        forgeInstall(n, l, v.id, ver.section('-', 1));
      } else {
        name += ":universal";
        f["name"] = name;
      }
    }
    if (!f.contains("downloads") && originals.contains(name)) {
      auto original = originals.value(name);
      for (const auto &key : original.keys())
        if (!f.contains(key))
          f.insert(key, original.value(key));
    }
    if (f.contains("natives") &&
        !f.value("downloads")["classifiers"].isObject()) {
      S classifier =
          f.value("natives")["linux"].toString().replace("${arch}", "64");
      if (!classifier.isEmpty()) {
        S path = mavenPath(name + ":" + classifier);
        S repo = str(f, "url").replace("http://", "https://");
        if (repo.isEmpty())
          repo = "https://libraries.minecraft.net/";
        if (!repo.endsWith('/'))
          repo += "/";
        f["downloads"] =
            O{{"classifiers",
               O{{classifier, O{{"path", path}, {"url", repo + path}}}}}};
      }
    }
    if (!f.value("downloads")["artifact"].isObject() &&
        !f.contains("natives")) {
      S p = mavenPath(name), url = str(f, "url");
      url.replace("http://", "https://")
          .replace("files.minecraftforge.net/maven/",
                   "maven.minecraftforge.net/");
      if (url.isEmpty())
        url = "https://libraries.minecraft.net/";
      if (!url.endsWith('/'))
        url += "/";
      if (name.startsWith("net.minecraftforge:"))
        url = "https://maven.minecraftforge.net/";
      f["downloads"] = O{{"artifact", O{{"path", p}, {"url", url + p}}}};
    }
    libs.append(f);
    replace.insert(name.section(':', 0, 1));
  }
  for (QJsonValue x : mc["libraries"].toArray())
    if (!replace.contains(x["name"].toString().section(':', 0, 1)))
      libs.append(x);
  mc["libraries"] = libs;
}
void extractNatives(S jar, S dest) {
  QProcess p;
  p.start("unzip", {"-Z1", jar});
  if (!p.waitForFinished())
    throw Text::tr("Ошибка распаковки ") + jar;
  for (S k : S::fromUtf8(p.readAllStandardOutput()).split('\n')) {
    if (!k.endsWith(".so") || k.contains("arm") || k.contains("i386"))
      continue;
    save(dest + "/" + QFileInfo(k).fileName(), unpack(jar, k));
  }
}
