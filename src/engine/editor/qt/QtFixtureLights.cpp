#include "QtLinearColor.h"
#include "QtFixtureLights.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <string_view>
#include <unordered_set>

namespace engine::editor::qt {
namespace {

QString number(float value) {
    return QString::number(value, 'g', 5);
}

QString change(float before, float after) {
    return before == after ? number(before) : number(before) + QStringLiteral(" → ") + number(after);
}

QString rgb(const SceneLightValues& v) {
    return QStringLiteral("%1, %2, %3").arg(number(v.color[0]), number(v.color[1]), number(v.color[2]));
}

} // namespace

bool editFixtureLights(QWidget& owner, IEditorProjectRuntime& runtime, const EditorFixtureLightTools& tools,
                       std::span<const char* const> selection, std::vector<std::string>& select) {
    select.clear();
    std::vector<SceneFixtureLight> lights;
    if (!tools.inspect(&runtime, &lights) || lights.empty()) {
        QMessageBox::information(&owner, QStringLiteral("Fixture Lights"), QStringLiteral("This scene has no editable lights."));
        return false;
    }
    std::unordered_set<std::string_view> selected(selection.begin(), selection.end());
    QDialog dialog(&owner);
    dialog.setWindowTitle(QStringLiteral("Fixture Lights"));
    dialog.resize(915, 520);
    QVBoxLayout layout(&dialog);
    QHBoxLayout filters;
    QCheckBox scoped(QStringLiteral("Selected fixtures only"), &dialog);
    scoped.setChecked(!selected.empty());
    scoped.setEnabled(!selected.empty());
    filters.addWidget(&scoped);
    QLineEdit search(&dialog);
    search.setAccessibleName(QStringLiteral("Find fixture lights"));
    search.setPlaceholderText(QStringLiteral("Filter by fixture, emitter, light, type or ID"));
    search.setClearButtonEnabled(true);
    filters.addWidget(&search, 1);
    QPushButton all(QStringLiteral("Check Visible"), &dialog), none(QStringLiteral("Clear Visible"), &dialog);
    filters.addWidget(&all);
    filters.addWidget(&none);
    layout.addLayout(&filters);

    QTreeWidget table(&dialog);
    table.setAccessibleName(QStringLiteral("Fixture lights"));
    table.setHeaderLabels({QStringLiteral("Light"), QStringLiteral("Fixture"), QStringLiteral("Type"),
                           QStringLiteral("Intensity"), QStringLiteral("Range"), QStringLiteral("Linear RGB")});
    table.setUniformRowHeights(true);
    table.setRootIsDecorated(false);
    table.header()->setStretchLastSection(false);
    table.header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table.header()->setSectionResizeMode(0, QHeaderView::Interactive);
    table.setColumnWidth(0, 298);
    layout.addWidget(&table, 1);
    std::vector<bool> matches;
    QStringList keywords;
    for (const auto& light : lights) {
        const auto id = QString::fromStdString(light.id);
        const auto name = QString::fromStdString(light.name);
        const auto type = QString::fromStdString(light.type);
        auto* item = new QTreeWidgetItem(&table, {name, light.owners.empty() ? QStringLiteral("—") :
            QString::fromStdString(light.owners.back().name), type});
        bool match = selected.contains(light.id);
        QStringList links;
        for (const auto& link : light.owners) {
            match |= selected.contains(link.id);
            links << QString::fromStdString(link.name + " · " + link.id);
        }
        matches.push_back(match);
        item->setCheckState(0, match ? Qt::Checked : Qt::Unchecked);
        if (!light.enabled) item->setText(2, type + QStringLiteral(" (hidden)"));
        item->setToolTip(0, id);
        item->setToolTip(1, links.join(QLatin1Char('\n')));
        keywords << QStringList{id, name, type, item->toolTip(1)}.join(QLatin1Char(' '));
    }

    QLabel summary(&dialog);
    summary.setTextFormat(Qt::PlainText);
    summary.setWordWrap(true);
    layout.addWidget(&summary);
    QHBoxLayout controls;
    QDoubleSpinBox gain(&dialog), reach(&dialog);
    const auto percent = [&](const QString& label, QDoubleSpinBox& field, int low) {
        field.setAccessibleName(label);
        field.setRange(low, 400);
        field.setValue(100);
        field.setDecimals(2);
        field.setSingleStep(5);
        field.setSuffix(QStringLiteral(" %"));
        field.setKeyboardTracking(false);
        controls.addWidget(new QLabel(label, &dialog));
        controls.addWidget(&field);
    };
    percent(QStringLiteral("Intensity"), gain, 0);
    percent(QStringLiteral("Range"), reach, 1);
    controls.addStretch();
    QCheckBox color(QStringLiteral("Set linear RGB"), &dialog);
    controls.addWidget(&color);
    std::array<QDoubleSpinBox, 3> channels;
    for (std::size_t i = 0; i < channels.size(); ++i) {
        auto& channel = channels[i];
        const auto label = QStringLiteral("RGB").mid(static_cast<int>(i), 1);
        channel.setPrefix(label + QLatin1Char(' '));
        channel.setAccessibleName(label);
        channel.setRange(0, 1);
        channel.setDecimals(4);
        channel.setSingleStep(.025);
        channel.setValue(1);
        channel.setEnabled(false);
        channel.setKeyboardTracking(false);
        controls.addWidget(&channel);
    }
    QPushButton pick(QStringLiteral("Pick…"), &dialog);
    pick.setToolTip(QStringLiteral("Choose a color or double-click a light's RGB cell to copy it"));
    controls.addWidget(&pick);
    layout.addLayout(&controls);

    QHBoxLayout comparison;
    QComboBox preview(&dialog);
    preview.setAccessibleName(QStringLiteral("Light preview"));
    preview.addItems({QStringLiteral("Adjusted lights"), QStringLiteral("Saved lights"),
                      QStringLiteral("Checked lights off")});
    comparison.addWidget(new QLabel(QStringLiteral("Preview"), &dialog));
    comparison.addWidget(&preview);
    QPushButton reset(QStringLiteral("Reset Adjustments"), &dialog);
    comparison.addWidget(&reset);
    comparison.addStretch();
    QPushButton locate(QStringLiteral("Select Lights"), &dialog), emitters(QStringLiteral("Select Emitters"), &dialog);
    locate.setToolTip(QStringLiteral("Discard the preview and select the checked light actors in the Outliner"));
    emitters.setToolTip(QStringLiteral("Discard the preview and select the checked lights' immediate parents"));
    comparison.addWidget(&locate);
    comparison.addWidget(&emitters);
    layout.addLayout(&comparison);
    QLabel error(&dialog);
    error.setTextFormat(Qt::PlainText);
    error.setWordWrap(true);
    layout.addWidget(&error);
    QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    auto* save = buttons.button(QDialogButtonBox::Save);
    save->setText(QStringLiteral("Save Lights"));
    layout.addWidget(&buttons);

    std::vector<SceneFixtureLightEdit> edits;
    bool staged = false;
    auto cancel = [&] {
        if (staged) tools.preview(&runtime, {}, nullptr);
        staged = false;
    };
    const auto rollback = qScopeGuard(cancel);
    auto checked = [&](int i) {
        auto* item = table.topLevelItem(i);
        return !item->isHidden() && item->checkState(0) == Qt::Checked;
    };
    auto refresh = [&] {
        cancel();
        const QSignalBlocker stop(&table);
        const auto filter = search.text().trimmed();
        const bool adjusted = preview.currentIndex() == 0;
        const bool muted = preview.currentIndex() == 2;
        edits.clear();
        int active = 0, visible = 0, linked = 0;
        for (int i = 0; i < table.topLevelItemCount(); ++i) {
            const auto& light = lights[i];
            auto* row = table.topLevelItem(i);
            row->setHidden((scoped.isChecked() && !matches[i]) || !keywords[i].contains(filter, Qt::CaseInsensitive));
            if (row->isHidden()) continue;
            ++visible;
            auto v = light.values;
            if (checked(i)) {
                ++active;
                if (!light.owners.empty()) ++linked;
                if (muted) v.intensity = 0;
                if (adjusted) {
                    v.intensity *= static_cast<float>(gain.value() / 100);
                    v.range *= static_cast<float>(reach.value() / 100);
                    if (color.isChecked()) {
                        for (std::size_t c = 0; c < channels.size(); ++c) v.color[c] = static_cast<float>(channels[c].value());
                    }
                }
                if (v != light.values) edits.push_back({light, v});
            }
            row->setText(3, change(light.values.intensity, v.intensity));
            row->setText(4, change(light.values.range, v.range));
            row->setText(5, rgb(v));
            row->setIcon(5, swatch(displayColor(v.color)));
            row->setToolTip(5, QStringLiteral("Saved RGB  ") + rgb(light.values));
        }
        summary.setText(scoped.isChecked() && !visible && filter.isEmpty() ?
            QStringLiteral("The selection has no linked lights. Clear Selected fixtures only to browse the scene.") :
            QStringLiteral("%1 of %2 visible lights checked. Only checked rows shown here are affected.").arg(active).arg(visible));
        locate.setEnabled(active > 0);
        emitters.setEnabled(linked > 0 && linked == active);
        gain.setEnabled(adjusted);
        reach.setEnabled(adjusted);
        pick.setEnabled(adjusted);
        color.setEnabled(adjusted);
        for (auto& channel : channels) channel.setEnabled(adjusted && color.isChecked());
        std::string reason;
        if (!edits.empty()) {
            staged = tools.preview(&runtime, edits, &reason);
            if (!staged && reason.empty()) reason = "The project rejected these adjustments.";
        }
        save->setEnabled(adjusted && staged);
        error.setText(QString::fromStdString(reason));
        error.setVisible(!reason.empty());
    };

    auto mark = [&](Qt::CheckState state) {
        const QSignalBlocker stop(&table);
        for (int i = 0; i < table.topLevelItemCount(); ++i) {
            auto* row = table.topLevelItem(i);
            if (!row->isHidden()) row->setCheckState(0, state);
        }
        refresh();
    };
    auto reveal = [&](bool owners) {
        std::unordered_set<std::string_view> unique;
        for (int i = 0; i < table.topLevelItemCount(); ++i) {
            if (!checked(i)) continue;
            const auto& light = lights[i];
            const auto& id = owners ? light.owners.front().id : light.id;
            if (unique.insert(id).second) select.push_back(id);
        }
        dialog.reject();
    };
    QObject::connect(&locate, &QPushButton::clicked, &dialog, [&] { reveal(false); });
    QObject::connect(&emitters, &QPushButton::clicked, &dialog, [&] { reveal(true); });
    QObject::connect(&all, &QPushButton::clicked, &dialog, [&] { mark(Qt::Checked); });
    QObject::connect(&none, &QPushButton::clicked, &dialog, [&] { mark(Qt::Unchecked); });
    QObject::connect(&reset, &QPushButton::clicked, &dialog, [&] {
        const QSignalBlocker a(&gain), b(&reach), c(&color), d(&preview);
        gain.setValue(100);
        reach.setValue(100);
        color.setChecked(false);
        preview.setCurrentIndex(0);
        refresh();
    });
    auto loadColor = [&](const std::array<float, 3>& values) {
        const QSignalBlocker block(&color);
        color.setChecked(true);
        for (std::size_t i = 0; i < channels.size(); ++i) {
            const QSignalBlocker stop(&channels[i]);
            channels[i].setValue(values[i]);
        }
        refresh();
    };
    QObject::connect(&table, &QTreeWidget::itemDoubleClicked, &dialog, [&](QTreeWidgetItem* row, int column) {
        if (column == 5 && color.isEnabled()) loadColor(lights[table.indexOfTopLevelItem(row)].values.color);
    });
    QObject::connect(&pick, &QPushButton::clicked, &dialog, [&] {
        auto start = lights.front().values.color;
        for (int i = 0; i < table.topLevelItemCount(); ++i) {
            if (checked(i)) { start = lights[i].values.color; break; }
        }
        if (color.isChecked()) {
            for (std::size_t i = 0; i < channels.size(); ++i) start[i] = static_cast<float>(channels[i].value());
        }
        const auto chosen = QColorDialog::getColor(displayColor(start), &dialog, QStringLiteral("Choose light color"));
        if (chosen.isValid()) loadColor(linearColor(chosen));
    });
    QObject::connect(&scoped, &QCheckBox::toggled, &dialog, refresh);
    QObject::connect(&search, &QLineEdit::textChanged, &dialog, refresh);
    QObject::connect(&table, &QTreeWidget::itemChanged, &dialog, refresh);
    QObject::connect(&preview, &QComboBox::currentIndexChanged, &dialog, refresh);
    QObject::connect(&gain, &QDoubleSpinBox::valueChanged, &dialog, refresh);
    QObject::connect(&reach, &QDoubleSpinBox::valueChanged, &dialog, refresh);
    QObject::connect(&color, &QCheckBox::toggled, &dialog, refresh);
    for (auto& channel : channels) QObject::connect(&channel, &QDoubleSpinBox::valueChanged, &dialog, refresh);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        gain.interpretText();
        reach.interpretText();
        for (auto& channel : channels) channel.interpretText();
        if (!save->isEnabled() || preview.currentIndex() != 0 || !staged) return;
        cancel();
        std::string reason;
        if (tools.apply(&runtime, edits, &reason)) dialog.accept();
        else {
            save->setEnabled(false);
            error.setText(QString::fromStdString(reason));
            error.show();
        }
    });
    refresh();
    return dialog.exec() == QDialog::Accepted;
}

} // namespace engine::editor::qt
