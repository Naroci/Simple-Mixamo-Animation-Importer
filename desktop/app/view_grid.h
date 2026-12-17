#pragma once
#include "view.h"
#include <QWidget>
class QHBoxLayout;
class QGridLayout;
class QButtonGroup;
class ViewGrid : public QWidget {
  public:
    explicit ViewGrid(QWidget *parent = nullptr);
    View *main;
    void addControls(QHBoxLayout *bar);
    void enableControls(bool enabled);
    bool isQuad() const { return quad; }
    void setQuad(bool enabled);
    std::function<void(bool)> layoutChanged;
    void sync();
    void frameAll(int joint = -1);
    QList<View *> panes() const;

  private:
    QGridLayout *grid;
    QButtonGroup *controls = nullptr;
    View *sides[4]{};
    bool quad = false;
};
