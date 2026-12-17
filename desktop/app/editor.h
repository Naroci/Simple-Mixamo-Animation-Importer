#pragma once
#include "workspace_page.h"
#include "tracks.h"
#include <optional>
#include "move_gizmo.h"
#include <QtWidgets>
class ViewGrid;
class Editor : public WorkspacePage {
  public:
    Editor(QWidget *parent, std::shared_ptr<Scene> model, Clip initial, QStringList used,
           bool corrections = false);
    std::function<void(const Clip &)> create;
    ViewGrid *views() const { return grid; }
    bool canUndo() const { return !undo.empty(); }
    bool canRedo() const { return !redo.empty(); }
    void step(bool forward) { history(forward); }
    std::function<void()> historyChanged;

  protected:
    void keyPressEvent(QKeyEvent *) override;

  private:
    struct Draft {
        Clip clip;
        std::map<TrackId, QVector4D> pending;
    };
    struct StoredKey {
        KeyId id;
        QVector4D value, in, out;
        QString mode;
    };
    std::shared_ptr<Scene> scene;
    QStringList used;
    Draft draft;
    std::optional<Clip> original;
    Poses baseline;
    std::vector<Draft> undo, redo;
    QList<StoredKey> clipboard;
    Poses pose, startPose;
    std::map<TrackId, QVector4D> beforeDrag;
    QSet<int> selection;
    int tool = 1, axis = -1;
    ViewGrid *grid;
    View *view;
    Tracks *tracks;
    QDoubleSpinBox *fields[3][3], *values[3], *length, *fps, *pole;
    QPushButton *diamonds[3], *tools[3], *loop, *automatic, *play, *direct;
    QComboBox *space;
    QLineEdit *name;
    QLabel *jointName, *position, *propertyName, *notice;
    QTimer timer;
    QElapsedTimer elapsed;
    std::unique_ptr<MoveGizmo> handle;
    QPointF press;
    View *dragView = nullptr;
    QQuaternion axes;
    void build();
    void pick(TrackId id, bool single = true);
    void refresh(bool follow = false);
    bool settle();
    bool seek(float t);
    void insert(TrackId id);
    void commitPending();
    void record();
    void history(bool forward);
    void editValue(int prop, int axis, double number);
    void setPlaying(bool on);
    void keyCommand(QString command, float shift = 0);
    void matchFirst();
    void finish();
    void addTrack();
    void addKey(TrackId id, QVector4D value);
    void setTool(int k);
    void drag(QPointF pos);
    void endDrag(bool cancel);
    bool eventOnView(View &pane, QEvent *event);
    MoveGizmo gizmo(View &pane) const;
    QVector3D display(TrackId id) const;
};
