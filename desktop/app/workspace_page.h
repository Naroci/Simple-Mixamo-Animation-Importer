#pragma once
#include <QDialog>

class WorkspacePage : public QDialog {
  public:
    const int workspaceMode;
    bool waitingForInput() const { return waiting; }

  protected:
    WorkspacePage(QWidget *parent, int mode) : QDialog(parent), workspaceMode(mode) {
        setWindowFlags(Qt::Widget);
    }
    void waitForInput(QPushButton *cancel);

  private:
    bool waiting = false;
};
