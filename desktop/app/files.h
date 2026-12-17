#pragma once
#include <QStringList>
class QWidget;
class QFileDialog;
inline const QString modelFormats = "Character files (*.fbx *.FBX *.glb *.GLB *.gltf *.GLTF)";
QStringList chooseFiles(QWidget *parent, const QString &title, const QString &folder, bool multiple = false,
                        const QString &filter = modelFormats);
bool runPicker(QFileDialog &dialog);
void rememberModel(const QString &path);
