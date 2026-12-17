#pragma once
#include "workspace_page.h"
#include "transfer.h"
#include "view.h"
#include <QtWidgets>
class TransferDialog : public WorkspacePage {
  public:
    using Loader = std::function<std::shared_ptr<Scene>(const QString &, bool)>;
    TransferDialog(QWidget *parent, QString model, std::shared_ptr<Scene> target, QStringList names,
                   Loader load);
    std::function<void(const std::vector<Clip> &)> create;
    void openSource(QString path);
    bool hasSource() const { return bool(source); }

  protected:
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;

  private:
    Loader load;
    QString path, folder, partPath, refPath;
    QStringList used;
    std::shared_ptr<Scene> source, target, calibration;
    std::unique_ptr<Transfer> map;
    TransferResult result;
    View *left, *right;
    QPushButton *play, *live, *bones, *original, *all, *proceed, *preset, *mirror, *addParts;
    QComboBox *profile, *clips, *issues;
    QSlider *time;
    QLineEdit *filter;
    QTableWidget *table;
    QLabel *status, *sourceTitle, *targetTitle, *clock, *reference;
    QTimer timer;
    QElapsedTimer elapsed;
    int refClip = -1;
    float refTime = 0;
    void attach(QString file, QString ref = {});
    void setup();
    void rows();
    void hideRows();
    void select(int row);
    void assign(int row, int node);
    void evaluate(bool frame = false);
    void preview();
    void setReference();
    void review();
    void mapping(bool save);
    void attempt(std::function<void()> action);
};
