#ifndef Q_MOC_RUN
#include <librsvg/rsvg.h>
#endif
#include <QtQuick>
#include <QOpenGLContext>
#include <xcb/xcb.h>
#include <sys/socket.h>
#include "resources.cpp"

extern "C" const char *noil_call(void *, const char *, const char *, int, int);

// Both models store only indices into the immutable catalog for a generation.
class Applications final : public QAbstractListModel {
    Q_OBJECT
    QList<int> rows;
    QJsonArray catalog;
public:
    int rowCount(const QModelIndex & = {}) const override { return rows.size(); }
    QHash<int,QByteArray> roleNames() const override {
        return {{Qt::UserRole,"appId"},{Qt::UserRole+1,"label"},{Qt::UserRole+2,"iconKey"}};
    }
    Q_INVOKABLE int at(int row) const { return rows.value(row,-1); }
    Q_INVOKABLE int locate(int id) const { return rows.indexOf(id); }
    QVariant data(const QModelIndex &index,int role) const override {
        int i=at(index.row());
        if (i<0) return {};
        if (role==Qt::UserRole) return i;
        auto entry=catalog.at(i).toArray();
        if (role==Qt::UserRole+1) return entry.at(0).toString();
        if (role==Qt::UserRole+2) return entry.at(1).toString();
        return {};
    }
    void reset(const QJsonArray &apps) {
        beginResetModel();
        catalog=apps;
        rows.clear();
        endResetModel();
    }
    void update(const QJsonArray &ids) {
        QList<int> next;
        for (auto value:ids) next.append(value.toInt());
        if (rows==next) return;
        QSet<int> keep(next.cbegin(),next.cend());
        for (int end=rows.size()-1;end>=0;) {
            if (keep.contains(rows[end])) { --end; continue; }
            int start=end;
            while (start>0 && !keep.contains(rows[start-1])) --start;
            beginRemoveRows({},start,end);
            rows.remove(start,end-start+1);
            endRemoveRows();
            end=start-1;
        }
        QSet<int> existing(rows.cbegin(),rows.cend());
        for (int i=0;i<next.size();) {
            if (rows.value(i,-1)==next[i]) { ++i; continue; }
            if (existing.contains(next[i])) {
                int from=rows.indexOf(next[i],i);
                beginMoveRows({},from,from,{},i);
                rows.move(from,i);
                endMoveRows();
                ++i;
            } else {
                int end=i;
                while (end+1<next.size() && !existing.contains(next[end+1])) ++end;
                beginInsertRows({},i,end);
                for (;i<=end;++i) rows.insert(i,next[i]);
                endInsertRows();
            }
        }
    }
};

class Icons final : public QQuickImageProvider {
public:
    // Some minimal i3 installations have no Qt SVG image plugin.
    static QImage svg(const QString &name, QSize size) {
        QString path=name;
        if (!QDir::isAbsolutePath(name))
            path=QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                    "icons/hicolor/scalable/apps/"+name+".svg");
        if (!path.endsWith(".svg")) return {};
        auto *handle=rsvg_handle_new_from_file(QFile::encodeName(path),nullptr);
        if (!handle) return {};
        QImage result(size,QImage::Format_ARGB32_Premultiplied);
        result.fill(Qt::transparent);
        auto *surface=cairo_image_surface_create_for_data(result.bits(),CAIRO_FORMAT_ARGB32,
            size.width(),size.height(),result.bytesPerLine());
        auto *cr=cairo_create(surface);
        RsvgRectangle box={0,0,double(size.width()),double(size.height())};
        bool ok=rsvg_handle_render_document(handle,cr,&box,nullptr);
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        g_object_unref(handle);
        return ok?result:QImage();
    }
    Icons(): QQuickImageProvider(Image,ForceAsynchronousImageLoading) {}
    QImage requestImage(const QString &key,QSize *size,const QSize &requested) override {
        const QString name=QUrl::fromPercentEncoding(key.mid(1).toUtf8());
        auto icon=QDir::isAbsolutePath(name)?QIcon(name):QIcon::fromTheme(name);
        auto image=icon.pixmap(requested.isValid()?requested:QSize(128,128)).toImage();
        if (image.isNull()) image=svg(name,requested.isValid()?requested:QSize(128,128));
        if (image.isNull()) {
            image=QImage(96,96,QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter p(&image);
            p.setRenderHint(QPainter::Antialiasing);
            p.setBrush(QColor("#7791bb"));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(5,5,86,86,22,22);
            p.setBrush(Qt::white);
            for (int x:{24,52}) for(int y:{24,52}) p.drawRoundedRect(x,y,20,20,5,5);
        }
        *size=image.size();
        return image;
    }
};

class Background final : public QQuickImageProvider {
public:
    QImage frame;
    Background(): QQuickImageProvider(Image) {}
    QImage requestImage(const QString &,QSize *size,const QSize &) override {
        *size=frame.size();
        return frame;
    }
};

class Backend final: public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap config READ config NOTIFY settingsChanged)
    Q_PROPERTY(Applications* apps READ apps CONSTANT)
    Q_PROPERTY(Applications* favorites READ favorites CONSTANT)
    Q_PROPERTY(bool software READ software CONSTANT)
    Q_PROPERTY(bool opened READ opened NOTIFY changed)
    Q_PROPERTY(int generation READ generation NOTIFY changed)
    Applications all,pins;
    void *state;
    QQuickView &view;
    Background *image;
    QJsonObject settings;
    xcb_connection_t *x;
    xcb_window_t previous=XCB_NONE;
    bool wanted=false, showing=false, pending=false;
    int serial=0;
    QTimer expiry;
    QString query;
    QJsonDocument call(const char *op, const QString &text={},int index=-1,int to=-1) {
        return QJsonDocument::fromJson(noil_call(state,op,text.toUtf8(),index,to));
    }
    xcb_window_t focus() {
        auto reply=xcb_get_input_focus_reply(x,xcb_get_input_focus(x),nullptr);
        auto id=reply?reply->focus:XCB_NONE;
        free(reply);
        return id;
    }
    void setFocus(xcb_window_t id) {
        xcb_set_input_focus(x,XCB_INPUT_FOCUS_POINTER_ROOT,id,XCB_CURRENT_TIME);
        xcb_flush(x);
    }
    bool grabbed=false;
    void acquireInput() {
        if(!showing || !view.isVisible() || !view.isExposed() || grabbed) return;
        setFocus(view.winId());
        grabbed=view.setKeyboardGrabEnabled(true);
    }
    bool eventFilter(QObject *watched,QEvent *event) override {
        if(watched==&view && event->type()==QEvent::Expose)
            QTimer::singleShot(0,this,[this]{acquireInput();});
        // On an empty workspace i3 may restore its EWMH support window as
        // the X focus. Keep grabbed input routed to the Quick search field.
        if (watched==&view && grabbed && event->type()==QEvent::KeyPress) {
            auto *key=static_cast<QKeyEvent *>(event);
            if(key->key()==Qt::Key_D && key->modifiers().testFlag(Qt::AltModifier)) {
                if(!key->isAutoRepeat()) command("toggle");
                return true;
            }
        }
        if(watched==&view && grabbed && !view.activeFocusItem() &&
           (event->type()==QEvent::KeyPress || event->type()==QEvent::KeyRelease)) {
            if(auto *field=view.rootObject()->findChild<QQuickItem *>("searchField")) {
                QCoreApplication::sendEvent(field,event);
                return true;
            }
        }
        return false;
    }
    void display(QJsonObject r) {
        pending=false;
        if (!wanted || view.isVisible()) return;
        QRect physical(r["x"].toInt(),r["y"].toInt(),r["width"].toInt(),r["height"].toInt());
        QScreen *screen=QGuiApplication::screenAt(physical.isValid()?physical.center():QCursor::pos());
        if (!screen) screen=QGuiApplication::primaryScreen();
        auto origin=screen->geometry().topLeft();
        auto scale=screen->devicePixelRatio();
        QRect area=screen->availableGeometry();
        if (!settings["preserve_i3bar"].toBool()) area=screen->geometry();
        else if (physical.isValid()) {
            QRect logical(origin+(physical.topLeft()-origin)/scale,physical.size()/scale);
            if (logical.intersects(screen->geometry())) area=logical.intersected(screen->geometry());
        }
        if (!settings["fullscreen"].toBool()) area.adjust(area.width()/10,area.height()/10,-area.width()/10,-area.height()/10);
        view.setScreen(screen);
        view.setGeometry(area);
        previous=focus();
        auto local=area.topLeft()-origin;
        auto frame=screen->grabWindow(0,local.x(),local.y(),area.width(),area.height()).toImage();
        int factor=settings["adaptive_quality"].toBool()?qMax(1,frame.width()/1200):1;
        if (software() && settings["background_blur"].toBool())
            factor=qMax(factor,settings["blur_radius"].toInt()/2);
        image->frame=factor>1?frame.scaled(qMax(1,frame.width()/factor),qMax(1,frame.height()/factor),Qt::IgnoreAspectRatio,Qt::SmoothTransformation):frame;
        ++serial;
        emit prepare();
        view.show();
        view.raise();
        // Some X11 platforms defer mapping until the first frame. Wait for
        // MapNotify before taking focus, particularly on empty i3 workspaces.
        showing=true;
        acquireInput();
        emit changed();
    }
public:
    Backend(void *s,QQuickView &v,int ipc,int events):state(s),view(v),image(new Background) {
        settings=call("config").object();
        view.installEventFilter(this);
        auto native=qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
        x=native->connection();
        view.engine()->addImageProvider("icons",new Icons);
        view.engine()->addImageProvider("desktop",image);
        expiry.setSingleShot(true);
        connect(&expiry,&QTimer::timeout,qApp,&QCoreApplication::quit);
        auto commands=new QSocketNotifier(ipc,QSocketNotifier::Read,this);
        connect(commands,&QSocketNotifier::activated,this,[this,ipc]{
            char buffer[32];
            auto n=recv(ipc,buffer,sizeof buffer,MSG_DONTWAIT);
            if(n>0) command(QString::fromLatin1(buffer,n));
        });
        auto worker=new QSocketNotifier(events,QSocketNotifier::Read,this);
        connect(worker,&QSocketNotifier::activated,this,[this]{
            auto event=call("event").object();
            if (event.contains("area")) display(event["area"].toObject());
            if (event.contains("apps")) {
                settings=event["config"].toObject();
                emit settingsChanged();
                all.reset(event["apps"].toArray());
                pins.reset(event["apps"].toArray());
                pins.update(event["pins"].toArray());
                filter(query);
                emit ready();
            }
            if (event.contains("launched")) command("hide");
            if (event.contains("error")) emit failed(event["error"].toString());
        });
    }
    Q_INVOKABLE QPoint pointer() const { return view.mapFromGlobal(QCursor::pos()); }
    Q_INVOKABLE void filter(const QString &text) {
        query=text;
        all.update(call("search",text).array());
    }
    Q_INVOKABLE void pin(int i,int to) {
        pins.update(call(to<0?"pin":"move",{},i,to).array());
    }
    Q_INVOKABLE void launch(int i) { if(i>=0) call("launch",{},i); }
    Q_INVOKABLE void command(const QString &cmd) {
        if(cmd=="reload"){call("reload");return;}
        if(cmd!="toggle" && cmd!="show" && cmd!="hide")return;
        wanted=cmd=="toggle"?!wanted:cmd=="show";
        if (wanted) {
            expiry.stop();
            if (!view.isVisible()) {
                if (!pending){pending=true;call("geometry");}
                return;
            }
        }
        if(showing!=wanted){showing=wanted;emit changed();}
        if(!wanted && !view.isVisible())expiry.start(60000);
    }
    Q_INVOKABLE void dismissed(){
        if(wanted)return;
        if(grabbed) view.setKeyboardGrabEnabled(false);
        grabbed=false;
        if(focus()==view.winId())setFocus(previous);
        view.hide();
        query.clear();
        image->frame={};
        expiry.start(60000);
    }
    QVariantMap config() const {return settings.toVariantMap();}
    Applications *apps(){return &all;}
    Applications *favorites(){return &pins;}
    bool opened() const{return showing;}
    int generation() const{return serial;}
    bool software() const{return QQuickWindow::sceneGraphBackend()=="software";}
signals:
    void settingsChanged();
    void prepare();
    void changed();
    void ready();
    void failed(QString message);
};

extern "C" int noil_run(void *state,int ipc,int events) {
    QElapsedTimer clock;
    clock.start();
    int argc=1;
    char name[]="Noili3AppLauncher";
    char *argv[]={name,nullptr};
    QGuiApplication app(argc,argv);
    app.setQuitOnLastWindowClosed(false);
    app.setApplicationDisplayName("NOIL i3 App Launcher");
    if (!app.nativeInterface<QNativeInterface::QX11Application>()) return 1;
    QIcon::setFallbackThemeName("AdwaitaLegacy");
    QIcon::setFallbackSearchPaths({"/usr/share/pixmaps"});
    auto cfg=QJsonDocument::fromJson(noil_call(state,"config","",-1,-1)).object();
    if (!cfg["hardware_acceleration"].toBool() || !QOpenGLContext().create())
        QQuickWindow::setSceneGraphBackend("software");
    QQuickView view;
    view.setFlags(Qt::FramelessWindowHint|Qt::X11BypassWindowManagerHint|Qt::Tool);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setColor(QColor("#10151e"));
    Backend backend(state,view,ipc,events);
    view.setInitialProperties({{"backend",QVariant::fromValue(&backend)}});
    view.setSource(QUrl("qrc:/qml/Main.qml"));
    if(view.status()!=QQuickView::Ready)return 1;
    if(qEnvironmentVariableIsSet("NOIL_TRACE"))
        QObject::connect(&view,&QQuickWindow::frameSwapped,&app,[&]{qInfo()<<"frame_us"<<clock.nsecsElapsed()/1000;});
    backend.command("show");
    int status=app.exec();
    view.setSource(QUrl());
    return status;
}
#include "quick.moc"
