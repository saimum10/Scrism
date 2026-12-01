#include "FormHelpers.h"

#include "core/Settings.h"

#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QObject>

namespace scrism::form {

QFormLayout* makeForm(QWidget* parent) {
    auto* layout = new QFormLayout();
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setHorizontalSpacing(16);
    layout->setVerticalSpacing(10);
    layout->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    // In a narrow window a long label moves above its field instead of squeezing it.
    layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    Q_UNUSED(parent);
    return layout;
}

void addRow(QFormLayout* layout, const QString& label, QWidget* field) {
    auto* name = new QLabel(label);
    name->setObjectName(QStringLiteral("Muted"));
    name->setMinimumWidth(150); // keeps the fields of different cards aligned
    if (auto* box = qobject_cast<QComboBox*>(field)) {
        box->setMinimumWidth(200);
        box->setMaximumWidth(280);
    }
    layout->addRow(name, field);
}

void fillMaxSize(QComboBox* box) {
    box->clear();
    for (int size : presets::kMaxSizes) {
        box->addItem(size == 0 ? QObject::tr("Original") : QObject::tr("%1 px").arg(size), size);
    }
}

void fillFps(QComboBox* box) {
    box->clear();
    for (int fps : presets::kFps) {
        box->addItem(QObject::tr("%1 fps").arg(fps), fps);
    }
}

void fillBitrate(QComboBox* box) {
    box->clear();
    for (int mbps : presets::kBitratesMbps) {
        box->addItem(QObject::tr("%1 Mbps").arg(mbps), mbps);
    }
}

void selectValue(QComboBox* box, int value, const QString& customText) {
    int index = box->findData(value);
    if (index < 0) {
        box->addItem(customText, value);
        index = box->count() - 1;
    }
    box->setCurrentIndex(index);
}

int currentValue(const QComboBox* box) {
    return box->currentData().toInt();
}

} // namespace scrism::form
