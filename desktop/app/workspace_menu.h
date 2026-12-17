#pragma once
#include <QToolButton>
#include <array>
#include <functional>

class QFrame;
class QPushButton;

class WorkspaceMenu final : public QToolButton {
  public:
    explicit WorkspaceMenu(QWidget *parent);
    void setState(int current, bool hasModel, bool hasClip);
    std::function<void(int)> select;

  protected:
    void paintEvent(QPaintEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    bool eventFilter(QObject *, QEvent *) override;

  private:
    void showTiles();
    QFrame *popup;
    std::array<QPushButton *, 4> tiles;
    int active = 0;
};
