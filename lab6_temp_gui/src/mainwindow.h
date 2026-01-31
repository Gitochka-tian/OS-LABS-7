#pragma once
#include <QMainWindow>
#include <QNetworkAccessManager>
#include <QDateTime>

class QLabel;
class QPushButton;
class QDateTimeEdit;
class PlotWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent=nullptr);

private slots:
    void refreshAll();

private:
    void fetchCurrent();
    void fetchStats();
    void fetchSamples();

    QNetworkAccessManager net_;
    QString baseUrl_;

    QLabel* curLabel_;
    QLabel* avgLabel_;
    QLabel* rangeLabel_;
    QLabel* statusLabel_;

    QDateTimeEdit* fromEdit_;
    QDateTimeEdit* toEdit_;
    QPushButton* refreshBtn_;

    PlotWidget* plot_;
};
