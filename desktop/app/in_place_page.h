#pragma once
#include "workspace_page.h"
#include "view_grid.h"
#include <QtWidgets>
class Timeline;
class InPlacePage : public WorkspacePage {
  public:
    InPlacePage(QWidget *parent, std::shared_ptr<Scene> model, QList<QPair<int, QString>> clips, int current);
    ViewGrid *grid;
    std::function<void(const Clip &)> create;

  private:
    std::shared_ptr<Scene> scene;
    QStringList used;
    int hips;
    Clip draft;
    QComboBox *sources, *anchors, *mode;
    QPushButton *axes[3], *compare, *play, *loop, *publish;
    QLineEdit *name;
    QLabel *hint, *clock;
    Timeline *timeline;
    QTimer timer;
    QElapsedTimer elapsed;
    void resetSource();
    void calculate();
    void seek(double seconds);
};
