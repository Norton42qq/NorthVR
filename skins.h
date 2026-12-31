#pragma once
#include "auth.h"
#include <QtWidgets>

class SkinView final : public QWidget {
  using V = QVector3D;
  QPointF last;
  float yaw = -24, pitch = 10;

public:
  QImage skin;
  bool slim = false, outer = true;
  SkinView() {
    setMinimumSize(270, 365);
    setCursor(Qt::OpenHandCursor);
  }
  void mousePressEvent(QMouseEvent *e) override {
    last = e->position();
    setCursor(Qt::ClosedHandCursor);
  }
  void mouseReleaseEvent(QMouseEvent *) override {
    setCursor(Qt::OpenHandCursor);
  }
  void mouseMoveEvent(QMouseEvent *e) override {
    auto d = e->position() - last;
    last = e->position();
    yaw += d.x() * .7;
    pitch = qBound(-80.f, float(pitch - d.y() * .5), 80.f);
    update();
  }
  void paintEvent(QPaintEvent *) override {
    QPainter paint(this);
    paint.fillRect(rect(), palette().base());
    if (skin.isNull())
      return;
    int W = width(), H = height();
    QImage img(W, H, QImage::Format_RGB32);
    img.fill(palette().base().color());
    QVector<float> depth(W * H, -1000.f);
    float scale = qMin(W / 25.f, H / 38.f);
    QMatrix4x4 rotation;
    rotation.rotate(pitch, 1, 0, 0);
    rotation.rotate(yaw, 0, 1, 0);
    auto project = [&](V p) {
      return rotation.map(p) * scale + V(W / 2.f, H / 2.f, 0);
    };
    auto face = [&](V pos, V dx, V dy, int u, int v, int w, int h,
                    float brightness) {
      V p = project(pos), a = project(pos + dx) - p, b = project(pos + dy) - p;
      float det = a.x() * b.y() - b.x() * a.y();
      if (det < .001f)
        return;
      auto end = p + a + b;
      int L = qMax(0, int(std::floor(std::min(
                          {p.x(), p.x() + a.x(), p.x() + b.x(), end.x()}))));
      int R = qMin(W, int(std::ceil(std::max(
                          {p.x(), p.x() + a.x(), p.x() + b.x(), end.x()}))));
      int T = qMax(0, int(std::floor(std::min(
                          {p.y(), p.y() + a.y(), p.y() + b.y(), end.y()}))));
      int B = qMin(H, int(std::ceil(std::max(
                          {p.y(), p.y() + a.y(), p.y() + b.y(), end.y()}))));
      for (int y = T; y < B; y++)
        for (int x = L; x < R; x++) {
          float X = x + .5f - p.x(), Y = y + .5f - p.y();
          float s = (X * b.y() - Y * b.x()) / det,
                t = (Y * a.x() - X * a.y()) / det;
          if (s < 0 || s >= 1 || t < 0 || t >= 1)
            continue;
          float z = p.z() + s * a.z() + t * b.z();
          auto &old = depth[y * W + x];
          if (z <= old)
            continue;
          auto c = skin.pixel(u + qMin(w - 1, int(s * w)),
                              v + qMin(h - 1, int(t * h)));
          if (!qAlpha(c))
            continue;
          old = z;
          auto under = img.pixel(x, y);
          float alpha = qAlpha(c) / 255.f;
          auto channel = [&](int fg, int bg) {
            return int(fg * brightness * alpha + bg * (1 - alpha));
          };
          img.setPixel(x, y,
                       qRgb(channel(qRed(c), qRed(under)),
                            channel(qGreen(c), qGreen(under)),
                            channel(qBlue(c), qBlue(under))));
        }
    };
    auto box = [&](float x, float y, int w, int h, int d, int u, int v,
                   float grow = 0) {
      V X(w + 2 * grow, 0, 0), Y(0, h + 2 * grow, 0), Z(0, 0, d + 2 * grow);
      V f(x - w * .5f - grow, y - 16 - grow, d * .5f + grow);
      face(f, X, Y, u + d, v + d, w, h, 1);
      face(f + X - Z, -X, Y, u + 2 * d + w, v + d, w, h, .9);
      face(f - Z, Z, Y, u, v + d, d, h, .78);
      face(f + X, -Z, Y, u + d + w, v + d, d, h, .84);
      face(f - Z, X, Z, u + d, v, w, d, 1);
      face(f + Y, X, -Z, u + d + w, v, w, d, .65);
    };
    int arm = slim ? 3 : 4;
    float offset = 4 + arm * .5f;
    box(0, 0, 8, 8, 8, 0, 0);
    box(0, 8, 8, 12, 4, 16, 16);
    box(-offset, 8, arm, 12, 4, 40, 16);
    box(offset, 8, arm, 12, 4, 32, 48);
    box(-2, 20, 4, 12, 4, 0, 16);
    box(2, 20, 4, 12, 4, 16, 48);
    if (outer) {
      box(0, 0, 8, 8, 8, 32, 0, .5);
      box(0, 8, 8, 12, 4, 16, 32, .25);
      box(-offset, 8, arm, 12, 4, 40, 32, .25);
      box(offset, 8, arm, 12, 4, 48, 48, .25);
      box(-2, 20, 4, 12, 4, 0, 32, .25);
      box(2, 20, 4, 12, 4, 0, 48, .25);
    }
    paint.drawImage(0, 0, img);
  }
};
inline QImage skinImage(B data) {
  QBuffer buf(&data);
  buf.open(QIODevice::ReadOnly);
  QImageReader reader(&buf, "PNG");
  if (reader.size() != QSize(64, 64) && reader.size() != QSize(64, 32))
    return {};
  auto src = reader.read().convertToFormat(QImage::Format_ARGB32);
  if (src.isNull() || src.height() == 64)
    return src;
  QImage result(64, 64, QImage::Format_ARGB32);
  result.fill(Qt::transparent);
  QPainter p(&result);
  p.drawImage(0, 0, src);
  for (int i : {0, 1}) {
    int u = i ? 40 : 0, x = i ? 32 : 16;
    auto copy = [&](int a, int b, int y, int h) {
      p.drawImage(x + b, 48 + y,
                  src.copy(u + a, 16 + y, 4, h).mirrored(true, false));
    };
    copy(4, 4, 0, 4);
    copy(8, 8, 0, 4);
    copy(0, 8, 4, 12);
    copy(8, 0, 4, 12);
    copy(4, 4, 4, 12);
    copy(12, 12, 4, 12);
  }
  p.end();
  return result;
}
class SkinDialog final : public QDialog {
  Account player;
  QNetworkAccessManager net;
  SkinView *view = new SkinView;
  QLabel *status = new QLabel;
  QComboBox *model = new QComboBox;
  QPushButton *apply = new QPushButton(Text::tr("Применить"));
  QPushButton *reset = new QPushButton(Text::tr("Сбросить скин"));
  QPushButton *load = new QPushButton(Text::tr("Открыть PNG"));
  QPushButton *reload = new QPushButton(Text::tr("Текущий скин"));
  QPushButton *download = new QPushButton(Text::tr("Сохранить PNG"));
  bool writing = false;
  QNetworkRequest request(S suffix = {}) {
    QNetworkRequest r(
        QUrl("https://api.minecraftservices.com/minecraft/profile" + suffix));
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                   QNetworkRequest::ManualRedirectPolicy);
    r.setRawHeader("Authorization", "Bearer " + player.token.toLatin1());
    return r;
  }
  void state(S message, bool busy = false) {
    status->setText(message);
    for (auto button : {load, reload, reset})
      button->setEnabled(!busy);
    model->setEnabled(!busy);
    apply->setEnabled(!busy && !view->skin.isNull());
    download->setEnabled(!busy && !view->skin.isNull());
  }
  using Send = std::function<QNetworkReply *()>;
  void watch(Send send, std::function<void(B)> done, int attempt = 0) {
    auto reply = send();
    connect(
        reply, &QNetworkReply::finished, this,
        [this, reply, send, done, attempt] {
          reply->deleteLater();
          int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute)
                         .toInt();
          auto host = reply->url().host();
          bool dns =
              !code && reply->error() == QNetworkReply::HostNotFoundError;
          bool read = reply->operation() == QNetworkAccessManager::GetOperation;
          bool transient =
              reply->error() == QNetworkReply::TemporaryNetworkFailureError ||
              reply->error() == QNetworkReply::RemoteHostClosedError ||
              reply->error() == QNetworkReply::TimeoutError || code == 502 ||
              code == 503 || code == 504;
          if (attempt < 2 && (dns || (read && transient))) {
            state(Text::tr("Нет связи с %1. Повтор подключения…").arg(host),
                  true);
            QTimer::singleShot(attempt == 0 ? 1000 : 3500, this,
                               [this, send, done, attempt] {
                                 watch(send, done, attempt + 1);
                               });
            return;
          }
          writing = false;
          if (dns) {
            state(Text::tr("Не удалось найти %1. Проверьте подключение и "
                           "повторите попытку.")
                      .arg(host));
            return;
          }
          if (!code) {
            state(reply->errorString());
            return;
          }
          if (reply->error() || code < 200 || code >= 300) {
            state(Text::tr("Ошибка запроса (%1). %2")
                      .arg(code)
                      .arg(reply->errorString()));
            return;
          }
          done(reply->readAll());
        });
  }
  void showImage(B bytes, S text) {
    auto image = skinImage(bytes);
    if (image.isNull()) {
      state(Text::tr("Нужен PNG размером 64×64 или 64×32."));
      return;
    }
    view->skin = image;
    view->update();
    state(text);
  }
  void current() {
    state(Text::tr("Загрузка скина…"), true);
    watch([this] { return net.get(request()); },
          [this](B data) {
            auto profile = QJsonDocument::fromJson(data).object();
            if (str(profile, "id") != player.id) {
              state(Text::tr("Профиль изменился. Войдите снова."));
              return;
            }
            for (QJsonValue entry : profile["skins"].toArray()) {
              if (entry["state"] != "ACTIVE")
                continue;
              QUrl url(entry["url"].toString());
              if (url.host() != "textures.minecraft.net" ||
                  !url.userInfo().isEmpty() || url.port() != -1)
                continue;
              url.setScheme("https");
              bool slim = entry["variant"] == "SLIM";
              watch([this, url] { return net.get(QNetworkRequest(url)); },
                    [this, slim](B png) {
                      model->setCurrentIndex(slim ? 1 : 0);
                      showImage(png, Text::tr("Текущий скин"));
                    });
              return;
            }
            view->skin = {};
            view->update();
            state(Text::tr("Пользовательский скин не установлен."));
          });
  }
  B png() {
    B bytes;
    QBuffer out(&bytes);
    out.open(QIODevice::WriteOnly);
    view->skin.save(&out, "PNG");
    return bytes;
  }
  void change(bool clear) {
    if (!player.active()) {
      state(Text::tr("Войдите снова."));
      return;
    }
    if (QMessageBox::question(this, windowTitle(),
                              (clear ? Text::tr("Сбросить скин игрока %1?")
                                     : Text::tr("Применить этот скин для %1?"))
                                  .arg(player.name),
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes)
      return;
    writing = true;
    state(Text::tr("Обновление скина…"), true);
    if (clear) {
      watch([this] { return net.deleteResource(request("/skins/active")); },
            [this](B) {
              if (changed)
                changed({});
              current();
            });
      return;
    }
    watch(
        [this] {
          auto parts = new QHttpMultiPart(QHttpMultiPart::FormDataType);
          QHttpPart variant, file;
          variant.setRawHeader("Content-Disposition",
                               "form-data; name=\"variant\"");
          variant.setBody(view->slim ? "slim" : "classic");
          file.setRawHeader("Content-Disposition",
                            "form-data; name=\"file\"; filename=\"skin.png\"");
          file.setRawHeader("Content-Type", "image/png");
          file.setBody(png());
          parts->append(variant);
          parts->append(file);
          auto reply = net.post(request("/skins"), parts);
          parts->setParent(reply);
          return reply;
        },
        [this](B) {
          if (changed)
            changed(view->skin);
          state(Text::tr("Скин изменён."));
        });
  }
  void reject() override {
    if (!writing)
      QDialog::reject();
  }

public:
  std::function<void(QImage)> changed;
  SkinDialog(QWidget *parent, Account a) : QDialog(parent), player(a) {
    setWindowTitle(Text::tr("Скины") + " - " + a.name);
    resize(620, 450);
    net.setTransferTimeout(20000);
    auto layout = new QHBoxLayout(this);
    layout->addWidget(view, 3);
    auto side = new QVBoxLayout;
    layout->addLayout(side, 2);
    auto title = new QLabel(a.name);
    auto font = title->font();
    font.setBold(true);
    font.setPointSize(15);
    title->setFont(font);
    side->addWidget(title);
    auto hint = new QLabel(Text::tr("Вращайте модель мышью."));
    hint->setWordWrap(true);
    side->addWidget(hint);
    model->addItems(
        {Text::tr("Обычные руки (Classic)"), Text::tr("Тонкие руки (Slim)")});
    side->addWidget(model);
    auto layer = new QCheckBox(Text::tr("Показать второй слой"));
    layer->setChecked(true);
    side->addWidget(layer);
    connect(layer, &QCheckBox::toggled, this, [this](bool on) {
      view->outer = on;
      view->update();
    });
    connect(model, &QComboBox::currentIndexChanged, this, [this](int i) {
      view->slim = i == 1;
      view->update();
    });
    side->addSpacing(12);
    for (auto button : {load, download, reload, reset})
      side->addWidget(button);
    side->addStretch();
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    side->addWidget(status);
    side->addWidget(apply);
    connect(load, &QPushButton::clicked, this, [this] {
      auto path = QFileDialog::getOpenFileName(this, Text::tr("Открыть PNG"),
                                               {}, "PNG (*.png *.PNG)");
      if (path.isEmpty())
        return;
      QFile f(path);
      if (!f.open(QIODevice::ReadOnly)) {
        state(f.errorString());
        return;
      }
      showImage(f.read(1024 * 1024), QFileInfo(path).fileName());
    });
    connect(download, &QPushButton::clicked, this, [this] {
      auto path = QFileDialog::getSaveFileName(
          this, Text::tr("Сохранить PNG"), player.name + ".png", "PNG (*.png)");
      if (path.isEmpty())
        return;
      try {
        save(path, png());
      } catch (const S &e) {
        state(e);
      }
    });
    connect(reload, &QPushButton::clicked, this, &SkinDialog::current);
    connect(reset, &QPushButton::clicked, this, [this] { change(true); });
    connect(apply, &QPushButton::clicked, this, [this] { change(false); });
    current();
  }
};

inline QPixmap headPixmap(QImage skin, S name) {
  QImage face(8, 8, QImage::Format_ARGB32);
  auto hash = H::hash(name.toUtf8(), H::Sha256);
  int hue = quint8(hash.at(0)) * 360 / 256;
  face.fill(QColor::fromHsv(hue, 115, 220));
  QPainter p(&face);
  if (skin.width() == 64 && skin.height() >= 32) {
    p.drawImage(0, 0, skin.copy(8, 8, 8, 8));
    p.drawImage(0, 0, skin.copy(40, 8, 8, 8));
  } else {
    p.fillRect(0, 0, 8, 2, QColor::fromHsv(hue, 155, 100));
    for (int x : {1, 5}) {
      p.fillRect(x, 4, 2, 1, Qt::white);
      p.fillRect(x == 1 ? 2 : 5, 4, 1, 1, Qt::black);
    }
    p.fillRect(3, 6, 2, 1, QColor::fromHsv(hue, 160, 130));
  }
  p.end();
  return QPixmap::fromImage(
      face.scaled(48, 48, Qt::IgnoreAspectRatio, Qt::FastTransformation));
}
