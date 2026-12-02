#pragma once

#include <QString>

class QComboBox;
class QFormLayout;
class QWidget;

namespace scrism::form {

// Adds a row whose label is drawn in the muted color.
void addRow(QFormLayout* layout, const QString& label, QWidget* field);
QFormLayout* makeForm(QWidget* parent);

void fillMaxSize(QComboBox* box); // "Original" + preset sizes, data = pixels
void fillFps(QComboBox* box);     // data = frames per second
void fillBitrate(QComboBox* box); // data = Mbps

// Selects the item with this data value, adding it first if it is not listed.
void selectValue(QComboBox* box, int value, const QString& customText);
int currentValue(const QComboBox* box);

} // namespace scrism::form
