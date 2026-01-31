#include "mainwindow.h"
#include "plotwidget.h"

#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QDateTimeEdit>
#include <QLineEdit>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QUrlQuery>

static int64_t to_ms(const QDateTime& dt) {
    return dt.toMSecsSinceEpoch();
}

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    baseUrl_ = "http://127.0.0.1:8090";

    auto* root = new QWidget(this);
    auto* v = new QVBoxLayout(root);

    auto* top = new QHBoxLayout();
    auto* title = new QLabel("<b>Lab6 Temp GUI</b>");
    top->addWidget(title);
    top->addStretch(1);
    v->addLayout(top);

    auto* row1 = new QHBoxLayout();
    curLabel_ = new QLabel("Current: -");
    avgLabel_ = new QLabel("Avg(period): -");
    row1->addWidget(curLabel_);
    row1->addSpacing(20);
    row1->addWidget(avgLabel_);
    row1->addStretch(1);
    v->addLayout(row1);

    auto* row2 = new QHBoxLayout();
    fromEdit_ = new QDateTimeEdit(QDateTime::currentDateTime().addSecs(-3600));
    toEdit_   = new QDateTimeEdit(QDateTime::currentDateTime());
    fromEdit_->setDisplayFormat("yyyy-MM-dd HH:mm:ss");
    toEdit_->setDisplayFormat("yyyy-MM-dd HH:mm:ss");
    fromEdit_->setCalendarPopup(true);
    toEdit_->setCalendarPopup(true);

    refreshBtn_ = new QPushButton("Refresh");
    connect(refreshBtn_, &QPushButton::clicked, this, &MainWindow::refreshAll);

    row2->addWidget(new QLabel("From:"));
    row2->addWidget(fromEdit_);
    row2->addWidget(new QLabel("To:"));
    row2->addWidget(toEdit_);
    row2->addWidget(refreshBtn_);
    row2->addStretch(1);
    v->addLayout(row2);

    rangeLabel_ = new QLabel("Range: -");
    v->addWidget(rangeLabel_);

    plot_ = new PlotWidget();
    v->addWidget(plot_);

    statusLabel_ = new QLabel("<span style='color:#666'>status: idle</span>");
    v->addWidget(statusLabel_);

    setCentralWidget(root);
    resize(900, 520);

    refreshAll();
}

void MainWindow::refreshAll() {
    const auto from = fromEdit_->dateTime();
    const auto to   = toEdit_->dateTime();
    if (from >= to) {
        statusLabel_->setText("<span style='color:red'>status: bad range (from >= to)</span>");
        return;
    }
    rangeLabel_->setText(QString("Range ms: from=%1 to=%2")
                         .arg(to_ms(from)).arg(to_ms(to)));
    statusLabel_->setText("<span style='color:#666'>status: requesting...</span>");
    fetchCurrent();
    fetchStats();
    fetchSamples();
}

void MainWindow::fetchCurrent() {
    QUrl url(baseUrl_ + "/current");
    auto* r = net_.get(QNetworkRequest(url));
    connect(r, &QNetworkReply::finished, this, [this, r](){
        const auto body = r->readAll();
        r->deleteLater();
        auto doc = QJsonDocument::fromJson(body);
        if (!doc.isObject()) {
            curLabel_->setText("Current: (bad json)");
            return;
        }
        auto o = doc.object();
        double t = o.value("temperature").toDouble();
        qint64 ts = (qint64)o.value("ts_ms").toDouble();
        curLabel_->setText(QString("Current: %1 °C   ts_ms=%2").arg(t,0,'f',2).arg(ts));
    });
}

void MainWindow::fetchStats() {
    QUrl url(baseUrl_ + "/stats");
    QUrlQuery q;
    q.addQueryItem("from_ms", QString::number(to_ms(fromEdit_->dateTime())));
    q.addQueryItem("to_ms",   QString::number(to_ms(toEdit_->dateTime())));
    url.setQuery(q);

    auto* r = net_.get(QNetworkRequest(url));
    connect(r, &QNetworkReply::finished, this, [this, r](){
        const auto body = r->readAll();
        r->deleteLater();
        auto doc = QJsonDocument::fromJson(body);
        if (!doc.isObject()) {
            avgLabel_->setText("Avg(period): (bad json)");
            return;
        }
        auto o = doc.object();
        int n = o.value("n").toInt();
        double avg = o.value("avg").toDouble();
        double mn  = o.value("min").toDouble();
        double mx  = o.value("max").toDouble();
        avgLabel_->setText(QString("Avg(period): %1 °C  n=%2  min=%3  max=%4")
                           .arg(avg,0,'f',2).arg(n).arg(mn,0,'f',2).arg(mx,0,'f',2));
        statusLabel_->setText("<span style='color:green'>status: ok</span>");
    });
}

void MainWindow::fetchSamples() {
    QUrl url(baseUrl_ + "/samples");
    QUrlQuery q;
    q.addQueryItem("from_ms", QString::number(to_ms(fromEdit_->dateTime())));
    q.addQueryItem("to_ms",   QString::number(to_ms(toEdit_->dateTime())));
    q.addQueryItem("limit",   "600");
    url.setQuery(q);

    auto* r = net_.get(QNetworkRequest(url));
    connect(r, &QNetworkReply::finished, this, [this, r](){
        const auto body = r->readAll();
        r->deleteLater();
        auto doc = QJsonDocument::fromJson(body);
        if (!doc.isObject()) {
            plot_->clear();
            return;
        }
        auto o = doc.object();
        auto arr = o.value("points").toArray();
        QVector<QPointF> pts;
        pts.reserve(arr.size());
        for (auto v : arr) {
            auto pair = v.toArray();
            if (pair.size() != 2) continue;
            double ts = pair[0].toDouble();
            double tv = pair[1].toDouble();
            pts.push_back(QPointF(ts, tv));
        }
        plot_->setSeries(pts);
    });
}
