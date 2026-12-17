#pragma once
#include "pose.h"
#include <QAbstractScrollArea>
#include <functional>
#include <map>
#include <set>
struct TrackId {
    int node = -1, property = -1;
    auto operator<=>(const TrackId &) const = default;
};
struct KeyId {
    TrackId track;
    float time;
    auto operator<=>(const KeyId &) const = default;
};
inline constexpr Property paths[] = {Property::Translation, Property::Rotation, Property::Scale};
inline const QStringList properties = {"Position", "Rotation", "Scale"};
int propertyIndex(Property path);
Channel *findChannel(Clip &clip, TrackId id);
Channel &addChannel(Clip &clip, TrackId id);
class Tracks : public QAbstractScrollArea {
  public:
    Tracks(Scene &scene, Clip &clip);
    TrackId current;
    std::set<KeyId> keys;
    QSet<int> expanded, selected;
    QString filter;
    bool onlySelected = false;
    float seconds = 0, zoom = 1, snap = 1;
    void rebuild(bool follow = false);
    float snapped(float t) const;
    void chooseProperty(int node, QPoint global);
    std::function<bool(float)> seek;
    std::function<void(TrackId)> choose, insert;
    std::function<void(TrackId, QString)> interpolation;
    std::function<void(float)> moveKeys;
    std::function<void(QString)> command;

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void scrollContentsBy(int, int) override;

  private:
    Scene &scene;
    Clip &clip;
    QList<TrackId> rows;
    int nameWidth() const;
    float pixelsPerSecond() const;
    int x(float t) const;
    float timeAt(int x) const;
    std::set<float> times(TrackId id) const;
    int start = 0;
    float delta = 0;
    bool dragging = false, scrubbing = false;
    static constexpr int rowHeight = 36;
};
