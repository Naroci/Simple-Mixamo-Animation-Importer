#include "window.h"
#include "combine_panel.h"
#include "timeline.h"
#include "view.h"
#include <QtWidgets>
#include <QJsonArray>

void Window::beginCombination() {
    if (composing || busy || !scene || current < 0)
        return;
    originalClip = current;
    originalTime = timeline->seconds;
    wasPlaying = timer.isActive();
    play(false);
    QList<std::pair<int, QString>> choices;
    for (const auto &e : entries)
        choices.append({e.index, e.name});
    composer->begin(choices, current);
    composing = true;
    view->editingMask = true;
    navigationTools->hide();
    maskTools->show();
    maskTools->raise();
    auto *split = qobject_cast<QSplitter *>(sidePages->parentWidget());
    normalPaneSizes = split->sizes();
    split->setSizes({split->width() * 71 / 100, split->width() * 29 / 100});
    sidePages->setCurrentWidget(composer);
    for (auto *a : historyActions)
        removeAction(a);
    view->drawing = [this](bool begin) {
        if (begin) {
            resumeAfterPick = timer.isActive();
            play(false);
        } else if (resumeAfterPick) {
            resumeAfterPick = false;
            play(true);
        }
    };
    view->setToolTip("Drag to select · Shift adds · Ctrl removes · Middle-drag or Alt-drag orbits");
    updateCombination();
    updateButtons();
    play(true);
}
void Window::updateMask() {
    if (!composing)
        return;
    QString hint = "Add a motion, then select its bones on the character.";
    if (composer->hasActiveLayer()) {
        if (view->selectionTool == View::SelectionTool::Point)
            hint = view->meshMask ? "Click the surface to add or remove a bone."
                                  : "Click bones to add or remove them.";
        else
            hint = view->meshMask ? "Draw around the area to select its bones."
                                  : "Draw around the bones to select them.";
    }
    composer->setHint(hint);
    view->selectedBones = composer->activeBones();
    maskTools->setEnabled(composer->hasActiveLayer());
    if (!composer->hasActiveLayer())
        view->picked = {};
    else if (!view->picked) {
        view->picked = [this](QSet<int> hits, Qt::KeyboardModifiers mods, bool point) {
            if (composer->includeChildren()) {
                QSet<int> descendants = hits;
                for (int j : scene->order)
                    if (descendants.contains(scene->nodes[j].parent))
                        descendants.insert(j);
                for (const auto &skin : scene->skins)
                    for (int j : skin.joints)
                        if (descendants.contains(j))
                            hits.insert(j);
            }
            composer->applySelection(hits, mods, point);
        };
    }
    view->refreshMask();
}
void Window::updateCombination() {
    if (!composing)
        return;
    int next = composer->baseClip();
    if (next != current) {
        current = next;
        timeline->seconds = 0;
    }
    combined = combineClips(scene->clips, next, composer->layers());
    combined.name = composer->clipName();
    view->changeClip(&combined);
    timeline->duration = combined.duration;
    timeline->name = combined.name;
    updateMask();
    seek(timeline->seconds);
}
void Window::leaveCombination() {
    play(false);
    composing = false;
    view->editingMask = false;
    view->picked = {};
    view->drawing = {};
    view->selectedBones.clear();
    view->refreshMask();
    view->setToolTip("Drag to orbit · Shift-drag to pan · Scroll to zoom · Double-click to frame");
    maskTools->hide();
    navigationTools->show();
    sidePages->setCurrentIndex(0);
    for (auto *a : historyActions)
        addAction(a);
    qobject_cast<QSplitter *>(sidePages->parentWidget())->setSizes(normalPaneSizes);
    refresh(originalClip);
    seek(originalTime);
    play(wasPlaying);
    combined = {};
}
void Window::createCombination() {
    if (!composing || busy)
        return;
    if (combined.channels.empty()) {
        QMessageBox::information(this, "Create Clip", "This combination contains no animated tracks.");
        return;
    }
    for (const auto &entry : entries)
        if (!entry.name.compare(combined.name, Qt::CaseInsensitive)) {
            QMessageBox::information(this, "Create Clip", "A clip already uses this name.");
            return;
        }
    auto output = tempFile();
    try {
        QScopedValueRollback guard(busy, true);
        QTemporaryFile samples(temp.filePath("clip-XXXXXX"));
        if (!samples.open())
            throw std::runtime_error("Cannot create a temporary animation file");
        auto tracks = writeClipTracks(samples, combined);
        if (!samples.flush())
            throw std::runtime_error("Cannot finish staging the combined animation");
        samples.close();
        job({{"operation", "combine"},
             {"base", base},
             {"output", output},
             {"samples", samples.fileName()},
             {"name", combined.name},
             {"tracks", tracks}},
            "Creating " + combined.name + "…");
        int index = scene->clips.size();
        auto next = entries;
        next.push_back({index, combined.name});
        scene->clips.push_back(std::move(combined));
        auto previous = base;
        base = output;
        QFile::remove(previous);
        leaveCombination();
        search->clear();
        edit(std::move(next), index, "Create combined clip");
        play(true);
    } catch (const std::exception &e) {
        QFile::remove(output);
        QMessageBox::warning(this, "Create Clip", QString::fromUtf8(e.what()));
    }
}
