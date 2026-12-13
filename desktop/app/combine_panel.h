#pragma once
#include "scene.h"
#include <QFrame>
#include <functional>
class QComboBox;
class QLineEdit;
class QLabel;
class QCheckBox;
class QListWidget;
class QListWidgetItem;
class QPushButton;

class CombinePanel : public QFrame {
  public:
    explicit CombinePanel(QWidget *parent = nullptr);
    void begin(const QList<std::pair<int, QString>> &clips, int initial);
    int baseClip() const;
    QString clipName() const;
    std::vector<MotionLayer> layers() const;
    bool hasActiveLayer() const;
    QSet<int> activeBones() const;
    bool includeChildren() const;
    void applySelection(QSet<int> joints, Qt::KeyboardModifiers modifiers, bool point);
    void setHint(const QString &text);
    std::function<void()> changed, activeChanged, renamed, cancel, create;

  private:
    void addMotion(int clip, QString label);
    void removeMotion(int row);
    void refreshRows();
    void updateDefaultName();
    void updateCreate();
    QComboBox *base;
    QListWidget *motions;
    QCheckBox *children;
    QLineEdit *name;
    QLabel *hint;
    QPushButton *createButton;
    QList<std::pair<int, QString>> available;
    bool customName = false;
};
