#pragma once
#include "pose.h"
#include <QMap>
#include <QJsonObject>

struct Pairing {
    int source = -1, target = -1;
    QString role;
    bool locked = false;
};
struct TransferResult {
    Clip clip;
    struct Issue {
        float begin, end, peak, time;
    };
    std::vector<Issue> issues;
};
class Transfer {
  public:
    Scene &from, &to;
    Transfer(Scene &from, Scene &to);
    bool arms = false, mirror = false, usp = false;
    float scale = 1, shoulder = .35f;
    int sourceClip = -1;
    float sourceTime = 0;
    std::vector<Pairing> pairs;
    QSet<int> destinations, parts;
    Poses reference;
    QMap<int, Pose> offsets;
    void match();
    void calibrate(Scene *model, int clip, float seconds);
    TransferResult bake(int clip);
    QString signature() const;
    QJsonObject save() const;
    bool restore(const QJsonObject &data);

  private:
    QSet<int> sources;
};
