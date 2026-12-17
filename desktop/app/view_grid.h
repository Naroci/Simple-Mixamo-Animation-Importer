#pragma once
#include "view.h"
#include <QWidget>
class QHBoxLayout;
class QGridLayout;
class ViewGrid : public QWidget {
  public:
    explicit ViewGrid(QWidget *parent = nullptr);
    View *main;
    void addControls(QHBoxLayout *bar);
    void setQuad(bool enabled);
    void sync();
    void frameAll(int joint = -1);
    QList<View *> panes() const;

  private:
    QGridLayout *grid;
    View *sides[4]{};
    bool quad = false;
};
