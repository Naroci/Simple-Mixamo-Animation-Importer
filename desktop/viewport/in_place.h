#pragma once
#include "scene.h"

enum class FixMode { Lock, RemoveTravel };
int motionAnchor(const Scene &scene, const Clip &clip);
Clip inPlace(const Scene &scene, const Clip &clip, int anchor, FixMode mode, QVector3D axes);
