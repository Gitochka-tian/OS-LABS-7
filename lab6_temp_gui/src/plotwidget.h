#pragma once
#include <QWidget>
#include <QVector>
#include <QPointF>

class PlotWidget : public QWidget {
    Q_OBJECT
public:
    explicit PlotWidget(QWidget* parent=nullptr);

    void setSeries(const QVector<QPointF>& pts); // x=ts_ms, y=temp
    void clear();

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QVector<QPointF> pts_;
};
