#include <QtQuick>
#include <sys/socket.h>
#include <sys/prctl.h>
#include <signal.h>
#include "resources.cpp"

static QVariantMap receiveState() {
    QByteArray raw(131072, Qt::Uninitialized);
    const auto n = recv(0, raw.data(), raw.size(), 0);
    if (n <= 0) return {};
    raw.resize(n);
    return QJsonDocument::fromJson(raw).object().toVariantMap();
}

static QString readValue(const QString &file) {
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readLine()).trimmed() : QString();
}

static QVariantMap indicators() {
    QVariantMap values;
    QDir power("/sys/class/power_supply");
    for (const auto &entry : power.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto base = power.filePath(entry) + "/";
        if (readValue(base+"type") != "Battery" || readValue(base+"scope") == "Device") continue;
        bool valid;
        int capacity = readValue(base+"capacity").toInt(&valid);
        if (!valid) continue;
        values["battery"] = qBound(0,capacity,100);
        values["charging"] = readValue(base+"status") == "Charging";
        break;
    }
    QDir net("/sys/class/net");
    for (const auto &entry : net.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (entry == "lo") continue;
        bool up = readValue(net.filePath(entry)+"/operstate") == "up";
        values["link"] = up;
        if (up) break;
    }
    return values;
}

extern "C" int run_view(const char *previewConfig) {
    const bool preview = previewConfig != nullptr;
    QVariantMap state;
    if (preview) {
        state["cfg"] = QJsonDocument::fromJson(previewConfig).object().toVariantMap();
    } else {
        const auto parent = getppid();
        if (parent == 1 || prctl(PR_SET_PDEATHSIG, SIGKILL) || parent != getppid()) return 1;
        state = receiveState();
        if (!state["parent"].toUInt()) return 1;
        // Guard geometry and pointer positions are native root pixels.
        qputenv("QT_QPA_PLATFORM","xcb");
        qputenv("QT_ENABLE_HIGHDPI_SCALING","0");
        qputenv("QT_SCALE_FACTOR","1");
        qunsetenv("QT_SCREEN_SCALE_FACTORS");
    }
    int argc = 1;
    char name[] = "noili3-lock";
    char *argv[] = {name,nullptr};
    QGuiApplication app(argc,argv);
    std::unique_ptr<QWindow> cover;
    QQuickView view;
    view.setColor(QColor("#061124"));
    view.setFlags(Qt::Window | Qt::WindowDoesNotAcceptFocus);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    if (preview) {
        view.setTitle("NOIL Alpine preview — no input");
        view.resize(1280,720);
    } else {
        cover.reset(QWindow::fromWinId(state["parent"].toUInt()));
        if (!cover) return 2;
        view.setParent(cover.get());
    }
    auto config = state["cfg"].toMap();
    auto local = [](const QVariant &v) {
        return v.toString().isEmpty() ? QUrl("qrc:/assets/alpine.png") : QUrl::fromLocalFile(v.toString());
    };
    config["wallpaper"] = local(config["wallpaper"]);
    auto files = config["wallpapers"].toMap();
    for (auto it=files.begin();it!=files.end();++it) it.value()=local(it.value());
    config["wallpapers"] = files;
    view.setInitialProperties({{"cfg",config},{"preview",preview},{"systemStatus",indicators()},
        {"software",QQuickWindow::sceneGraphBackend()=="software"}});
    view.setSource(QUrl("qrc:/qml/Main.qml"));
    if (view.status()!=QQuickView::Ready) return 3;
    auto root=view.rootObject();
    QVariantMap lastScreen;
    auto update = [&](const QVariantMap &data) {
        auto screen=data["screen"].toMap();
        if (screen != lastScreen) {
            view.setGeometry(0,0,screen["width"].toInt(),screen["height"].toInt());
            root->setProperty("screenInfo",screen);
            lastScreen=screen;
        }
        root->setProperty("keyboard",data["status"]);
        root->setProperty("dots",data["dots"]);
        root->setProperty("phase",data["phase"]);
    };
    if (!preview) {
        update(state);
        auto notifier=new QSocketNotifier(0,QSocketNotifier::Read,&view);
        QObject::connect(notifier,&QSocketNotifier::activated,&view,[&]{
            auto next=receiveState();
            if (next.isEmpty()) app.exit(4);
            else update(next);
        });
    }
    QTimer status;
    QObject::connect(&status,&QTimer::timeout,&view,[&]{root->setProperty("systemStatus",indicators());});
    status.start(30000);
    view.show();
    return app.exec();
}
