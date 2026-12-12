#pragma once
#include "scene.h"
#include <QElapsedTimer>
#include <QJsonObject>
#include <QMainWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QUndoStack>
#include <memory>
class QListWidget;
class QPushButton;
class QLineEdit;
class QDoubleSpinBox;
class QCheckBox;
class QLabel;
class View;
class Timeline;
struct Entry {
    int index;
    QString name;
};
class Window : public QMainWindow {
  public:
    Window();
    void openModel(QString path);

  protected:
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

  private:
    void add(QStringList paths);
    void chooseAdd();
    bool save(bool exporting);
    bool discard();
    QJsonObject job(QJsonObject request, const QString &message);
    void edit(std::vector<Entry> next, int focus, const QString &label);
    void refresh(int focus);
    void select(bool autoPlay);
    void play(bool on);
    void seek(double time);
    void updateButtons();
    QString tempFile();
    QJsonObject mappingDialog(const QJsonObject &report, bool &accepted);
    QTemporaryDir temp;
    QString source, base;
    int serial = 0, current = -1;
    std::shared_ptr<Scene> scene;
    std::vector<Entry> entries;
    QUndoStack history;
    View *view;
    Timeline *timeline;
    QListWidget *list;
    QLineEdit *search;
    QPushButton *playButton, *loopButton, *addButton, *saveButton, *exportButton, *renameButton,
        *deleteButton;
    QDoubleSpinBox *speed;
    QLabel *clockLabel;
    QTimer timer;
    QElapsedTimer elapsed;
    bool busy = false;
};
