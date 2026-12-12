#pragma once
#include <QWidget>
#include <functional>
class Timeline : public QWidget {
  public:
    explicit Timeline(QWidget *parent = nullptr);
    QString name;
    double duration = 0, seconds = 0;
    std::function<void(double)> seek;

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;

  private:
    void scrub(double x);
};
