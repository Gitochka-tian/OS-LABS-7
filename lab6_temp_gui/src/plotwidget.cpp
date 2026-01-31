#include "plotwidget.h"
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

PlotWidget::PlotWidget(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(240);
}

void PlotWidget::setSeries(const QVector<QPointF>& pts) {
    pts_ = pts;
    update();
}

void PlotWidget::clear() {
    pts_.clear();
    update();
}

void PlotWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), Qt::white);

    p.setRenderHint(QPainter::Antialiasing, true);

    const int W = width();
    const int H = height();
    const int L = 50, R = 10, T = 10, B = 30;

    // axes box
    QRect box(L, T, W - L - R, H - T - B);
    p.setPen(QPen(Qt::black, 1));
    p.drawRect(box);

    if (pts_.isEmpty()) {
        p.drawText(box.adjusted(8,8,-8,-8), Qt::AlignLeft|Qt::AlignTop, "no data");
        return;
    }

    double xmin = pts_.first().x(), xmax = pts_.first().x();
    double ymin = pts_.first().y(), ymax = pts_.first().y();
    for (auto &pt : pts_) {
        xmin = qMin(xmin, pt.x()); xmax = qMax(xmax, pt.x());
        ymin = qMin(ymin, pt.y()); ymax = qMax(ymax, pt.y());
    }
    if (qFuzzyCompare(ymin, ymax)) { ymax = ymin + 1.0; }
    if (qFuzzyCompare(xmin, xmax)) { xmax = xmin + 1.0; }

    auto mapX = [&](double x){
        return box.left() + (x - xmin) * box.width() / (xmax - xmin);
    };
    auto mapY = [&](double y){
        return box.bottom() - (y - ymin) * box.height() / (ymax - ymin);
    };

    // grid labels (min/max)
    p.setPen(QPen(Qt::gray, 1, Qt::DashLine));
    p.drawLine(box.left(), mapY(ymin), box.right(), mapY(ymin));
    p.drawLine(box.left(), mapY(ymax), box.right(), mapY(ymax));

    p.setPen(Qt::black);
    p.drawText(5, mapY(ymax)+4, QString::number(ymax, 'f', 2));
    p.drawText(5, mapY(ymin)+4, QString::number(ymin, 'f', 2));

    // polyline
    QPainterPath path;
    path.moveTo(mapX(pts_[0].x()), mapY(pts_[0].y()));
    for (int i=1;i<pts_.size();++i)
        path.lineTo(mapX(pts_[i].x()), mapY(pts_[i].y()));

    p.setPen(QPen(Qt::blue, 2));
    p.drawPath(path);
}
