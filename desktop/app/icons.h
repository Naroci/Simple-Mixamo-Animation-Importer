#pragma once
#include <QIcon>
enum class Icon {
    Open,
    Add,
    Save,
    Export,
    Clip,
    Rename,
    Delete,
    Orbit,
    Pan,
    Skeleton,
    Frame,
    Box,
    Lasso,
    Clock,
    Quad,
    Rotate,
    Scale,
    Mesh,
    Front,
    Chain,
    Transfer
};
QIcon lineIcon(Icon icon);
