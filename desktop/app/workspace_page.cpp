#include "workspace_page.h"
#include <QtWidgets>

void WorkspacePage::waitForInput(QPushButton *cancel) {
    waiting = true;
    // File drops belong to the main window until this page has its model.
    setAcceptDrops(false);
    for (auto *widget : findChildren<QWidget *>()) {
        if (widget == cancel)
            continue;
        if (auto *button = qobject_cast<QPushButton *>(widget))
            button->setStyleSheet({});
        if (qobject_cast<QAbstractButton *>(widget) || qobject_cast<QComboBox *>(widget) ||
            qobject_cast<QLineEdit *>(widget) || qobject_cast<QAbstractSpinBox *>(widget) ||
            qobject_cast<QSlider *>(widget) || qobject_cast<QAbstractItemView *>(widget))
            widget->setEnabled(false);
    }
    setStyleSheet(styleSheet() + R"(
        QComboBox:disabled, QLineEdit:disabled, QDoubleSpinBox:disabled {color:#8d98a8;}
        QPushButton:disabled {color:#848e9e;background:#282d36;border-color:#3c424c;}
    )");
}
