#include "QtPerformanceComparison.h"

#include "engine/editor/EditorPerformanceReport.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>

namespace engine::editor::qt {
namespace {

constexpr std::array channelNames{"Frame time", "Viewport CPU", "Game update CPU", "GPU", "Present wait"};
constexpr std::array statistics{"p50", "p95", "p99", "Maximum"};
static_assert(channelNames.size() == static_cast<std::size_t>(PerformanceChannel::Count));

double statistic(const PerformanceMetric& metric, int index) {
    return std::array{metric.p50Ms, metric.p95Ms, metric.p99Ms, metric.maxMs}.at(static_cast<std::size_t>(index));
}

QString timing(const PerformanceMetric& metric, int column) {
    const auto value = statistic(metric, column);
    return metric.samples ? QStringLiteral("%1 ms").arg(value, 0, 'f', value > 0 && value < .01 ? 4 : 2) : QStringLiteral("—");
}

QString timingChange(double base, double current) {
    const auto difference = current - base;
    const auto signedNumber = [](double value, int digits) {
        return (value > 0 ? QStringLiteral("+") : QString{}) + QString::number(value, 'f', digits);
    };
    auto text = signedNumber(difference, difference && std::abs(difference) < .01 ? 4 : 2) + QStringLiteral(" ms");
    if (base > 0) {
        text += QStringLiteral(" (%1%)").arg(signedNumber(difference * 100 / base, 1));
    }
    return text;
}

QString contextText(const nlohmann::json& context, const char* name) {
    const auto value = context.find(name);
    return value != context.end() && value->is_string() ? QString::fromStdString(value->get<std::string>()) : QStringLiteral("—");
}

struct OpenRecording {
    QString path;
    PerformanceReport report;
};

class TimingChart final : public QWidget {
public:
    explicit TimingChart(QWidget& parent) : QWidget(&parent) {
        setMinimumHeight(175);
        setAccessibleName(QStringLiteral("Recorded frame timing timeline"));
    }

    void showTimings(const PerformanceReport* baseline, const PerformanceReport* comparison, int row) {
        baseline_ = baseline;
        comparison_ = comparison;
        channel_ = static_cast<PerformanceChannel>(std::max(0, row));
        setAccessibleDescription(QStringLiteral("%1 across the capture time. Baseline and comparison use the same axes.")
            .arg(QString::fromLatin1(channelNames.at(static_cast<std::size_t>(channel_)))));
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), palette().base());
        painter.setPen(palette().text().color());
        const auto index = static_cast<std::size_t>(channel_);
        const auto firstMax = baseline_ ? baseline_->summaries[index].maxMs : 0;
        const auto secondMax = comparison_ ? comparison_->summaries[index].maxMs : 0;
        if ((!baseline_ || !baseline_->summaries[index].samples) && (!comparison_ || !comparison_->summaries[index].samples)) {
            painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("No timing samples for this channel."));
            return;
        }
        const QRect chart = rect().adjusted(70, 27, -20, -27);
        const auto seconds = std::max(baseline_ ? baseline_->seconds : 0, comparison_ ? comparison_->seconds : 0);
        const auto maximum = std::max({firstMax, secondMax, 0.1});
        for (int tick = 0; tick <= 2; ++tick) {
            const auto y = chart.bottom() - chart.height() * tick / 2;
            painter.setPen(palette().midlight().color());
            painter.drawLine(chart.left(), y, chart.right(), y);
            painter.setPen(palette().text().color());
            painter.drawText(QRect(3, y - 10, 61, 20), Qt::AlignRight | Qt::AlignVCenter,
                             QStringLiteral("%1 ms").arg(maximum * tick / 2, 0, 'f', 1));
        }
        painter.drawText(chart.left(), chart.bottom() + 20, QStringLiteral("0 s"));
        const auto end = QStringLiteral("%1 s").arg(seconds, 0, 'f', 1);
        painter.drawText(chart.right() - painter.fontMetrics().horizontalAdvance(end), chart.bottom() + 20, end);
        const auto baselineColor = palette().mid().color();
        const auto comparisonColor = palette().highlight().color();
        drawRun(painter, chart, baseline_, seconds, maximum, baselineColor, Qt::DashLine);
        drawRun(painter, chart, comparison_, seconds, maximum, comparisonColor, Qt::SolidLine);
        const auto legend = [&](int x, const QString& label, const QColor& color, Qt::PenStyle style) {
            painter.setPen(QPen(color, 2, style));
            painter.drawLine(x, 13, x + 18, 13);
            painter.setPen(palette().text().color());
            painter.drawText(x + 23, 17, label);
        };
        if (baseline_) legend(chart.left(), QStringLiteral("Baseline"), baselineColor, Qt::DashLine);
        if (comparison_) legend(chart.left() + 105, QStringLiteral("Comparison"), comparisonColor, Qt::SolidLine);
    }

private:
    void drawRun(QPainter& painter, const QRect& chart, const PerformanceReport* report,
                 double seconds, double maximum, const QColor& color, Qt::PenStyle style) const {
        if (!report || chart.width() < 2) {
            return;
        }
        // Retain the slowest sample in each pixel column so short stalls stay visible.
        std::vector<double> peaks(static_cast<std::size_t>(chart.width()), -1);
        double elapsed = 0;
        for (const auto& sample : report->frames) {
            if (const auto value = performanceTiming(sample, channel_)) {
                const auto x = static_cast<std::size_t>(std::min(elapsed / seconds, 1.0) * (peaks.size() - 1));
                peaks[x] = std::max(peaks[x], *value);
            }
            elapsed += sample.frameMs / 1000;
        }
        QPainterPath curve;
        painter.setPen(QPen(color, 2, style));
        for (std::size_t x = 0; x < peaks.size(); ++x) {
            if (peaks[x] >= 0) {
                const QPointF point(chart.left() + static_cast<double>(x), chart.bottom() - peaks[x] / maximum * chart.height());
                if (curve.elementCount() == 0) {
                    curve.moveTo(point);
                    painter.drawPoint(point);
                } else {
                    curve.lineTo(point);
                }
            }
        }
        painter.drawPath(curve);
    }

    const PerformanceReport* baseline_ = nullptr;
    const PerformanceReport* comparison_ = nullptr;
    PerformanceChannel channel_ = PerformanceChannel::Frame;
};

} // namespace

void comparePerformanceRecordings(QWidget& parent, const QString& folder, const QString& lastRecording) {
    QDialog dialog(&parent);
    dialog.setWindowTitle(QStringLiteral("Compare Performance Recordings"));
    dialog.resize(740, 555);
    QVBoxLayout layout(&dialog);
    auto* files = new QGridLayout;
    std::array<std::optional<OpenRecording>, 2> recordings;
    std::array<QLabel*, 2> fileNames{};
    auto* format = new QComboBox(&dialog);
    format->setAccessibleName(QStringLiteral("Timing statistic"));
    for (const auto* name : statistics) format->addItem(QString::fromLatin1(name));
    format->setCurrentIndex(1);
    auto* setup = new QLabel(&dialog);
    setup->setTextFormat(Qt::PlainText);
    setup->setWordWrap(true);
    auto* launch = new QLabel(&dialog);
    launch->setAccessibleName(QStringLiteral("Startup timing comparison"));
    launch->setTextFormat(Qt::PlainText);
    launch->setWordWrap(true);
    auto* chart = new TimingChart(dialog);
    auto* table = new QTableWidget(static_cast<int>(channelNames.size()), 4, &dialog);
    table->setHorizontalHeaderLabels({QStringLiteral("Timing"), QStringLiteral("Baseline"), QStringLiteral("Comparison"), QStringLiteral("Change")});
    table->setAccessibleName(QStringLiteral("Recording timing comparison"));
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setMinimumHeight(178);
    for (std::size_t row = 0; row < channelNames.size(); ++row) {
        table->setItem(static_cast<int>(row), 0, new QTableWidgetItem(QString::fromLatin1(channelNames[row])));
        for (int col = 1; col < table->columnCount(); ++col) table->setItem(static_cast<int>(row), col, new QTableWidgetItem);
    }
    table->selectRow(0);
    auto* swap = new QPushButton(QStringLiteral("Swap"), &dialog);
    auto* status = new QLabel(&dialog);
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    const auto refresh = [&] {
        for (std::size_t slot = 0; slot < recordings.size(); ++slot) {
            const auto& entry = recordings[slot];
            const auto label = fileNames[slot];
            label->setToolTip(entry ? QDir::toNativeSeparators(entry->path) : QString{});
            label->setText(entry ? QStringLiteral("%1\n%2 · %3 · %4 frames")
                .arg(QFileInfo(entry->path).fileName(), contextText(entry->report.context, "view"),
                     contextText(entry->report.context, "backend")).arg(entry->report.frames.size())
                : QStringLiteral("Choose a recording"));
        }
        static constexpr std::array fields{"project", "scene", "view", "scenario", "backend", "gpu_name",
            "viewport_width", "viewport_height", "build_configuration", "playing", "fixed_delta_seconds",
            "animation_index", "graphics_quality", "lighting_profile", "material_debug_view"};
        QStringList differences;
        if (recordings[0] && recordings[1]) {
            const auto& [baseline, comparison] = recordings;
            for (const auto* field : fields) {
                if (baseline->report.context.value(field, nlohmann::json{}) != comparison->report.context.value(field, nlohmann::json{})) {
                    differences.push_back(QString::fromLatin1(field).replace(u'_', u' '));
                }
            }
            if (baseline->report.startingSetup != comparison->report.startingSetup) differences.push_back(QStringLiteral("starting setup"));
        }
        setup->setText(differences.isEmpty() ? QString{} : QStringLiteral("Recorded setup differs in %1.").arg(differences.join(QStringLiteral(", "))));
        setup->setVisible(!differences.isEmpty());
        QStringList launchTimings;
        const auto compareLaunchTiming = [&](const QString& label, std::optional<double> PerformanceReport::*field) {
            const auto before = recordings[0] ? recordings[0]->report.*field : std::nullopt;
            const auto after = recordings[1] ? recordings[1]->report.*field : std::nullopt;
            if (!before && !after) return;
            const auto display = [](std::optional<double> value) {
                return value ? QStringLiteral("%1 ms").arg(*value, 0, 'f', 2) : QStringLiteral("—");
            };
            auto line = QStringLiteral("%1 · %2 → %3").arg(label, display(before), display(after));
            if (before && after) line += QStringLiteral(" · %1").arg(timingChange(*before, *after));
            launchTimings.push_back(line);
        };
        compareLaunchTiming(QStringLiteral("First viewport frame"), &PerformanceReport::firstPresentMs);
        compareLaunchTiming(QStringLiteral("Renderer initialization"), &PerformanceReport::rendererInitMs);
        compareLaunchTiming(QStringLiteral("Scene prewarm"), &PerformanceReport::scenePrewarmMs);
        compareLaunchTiming(QStringLiteral("Content discovery"), &PerformanceReport::catalogDiscoveryMs);
        compareLaunchTiming(QStringLiteral("Catalog publish"), &PerformanceReport::catalogPublishMs);
        const auto game = [&](std::size_t index) -> const RecordedGamePreparation* {
            return recordings[index] && recordings[index]->report.gamePreparation
                ? &*recordings[index]->report.gamePreparation : nullptr;
        };
        const auto* before = game(0);
        const auto* after = game(1);
        if (before || after) {
            const auto display = [](const RecordedGamePreparation* value) {
                if (!value) return QStringLiteral("—");
                const auto source = value->initializationMs
                    ? QStringLiteral("%1 ms initialization").arg(*value->initializationMs, 0, 'f', 2)
                    : QStringLiteral("reused preview");
                return QStringLiteral("%1 ms (%2, %3 / %4)").arg(value->durationMs, 0, 'f', 2)
                    .arg(source, QString::fromStdString(value->scene), QString::fromStdString(value->scenario));
            };
            auto line = QStringLiteral("Game preparation · %1 → %2").arg(display(before), display(after));
            if (before && after && before->scene == after->scene && before->scenario == after->scenario &&
                before->initializationMs.has_value() == after->initializationMs.has_value() &&
                recordings[0]->report.context.value("project", nlohmann::json{}) ==
                recordings[1]->report.context.value("project", nlohmann::json{})) {
                line += QStringLiteral(" · %1").arg(timingChange(before->durationMs, after->durationMs));
            }
            launchTimings.push_back(line);
        }
        launch->setText(launchTimings.join(u'\n'));
        launch->setVisible(!launchTimings.isEmpty());
        swap->setEnabled(recordings[0].has_value() && recordings[1].has_value());
        const auto read = [&](std::size_t index, std::size_t row) {
            return recordings[index] ? recordings[index]->report.summaries[row] : PerformanceMetric{};
        };
        for (std::size_t row = 0; row < channelNames.size(); ++row) {
            const auto baseline = read(0, row), current = read(1, row);
            const auto column = format->currentIndex();
            table->item(static_cast<int>(row), 1)->setText(timing(baseline, column));
            table->item(static_cast<int>(row), 2)->setText(timing(current, column));
            table->item(static_cast<int>(row), 3)->setText(baseline.samples && current.samples
                ? timingChange(statistic(baseline, column), statistic(current, column)) : QStringLiteral("—"));
        }
        chart->showTimings(recordings[0] ? &recordings[0]->report : nullptr,
                           recordings[1] ? &recordings[1]->report : nullptr, table->currentRow());
    };
    const auto load = [&](std::size_t slot, const QString& path) {
        if (path.isEmpty()) {
            return;
        }
        try {
            recordings[slot] = OpenRecording{path, readPerformanceReport(QFileInfo(path).filesystemFilePath())};
            status->clear();
            refresh();
        } catch (const std::exception& error) {
            status->setText(QStringLiteral("Could not open %1. %2").arg(QFileInfo(path).fileName(), QString::fromUtf8(error.what())));
        }
    };
    for (std::size_t slot = 0; slot < recordings.size(); ++slot) {
        auto* choose = new QPushButton(slot ? QStringLiteral("Open &Comparison…") : QStringLiteral("Open &Baseline…"), &dialog);
        fileNames[slot] = new QLabel(&dialog);
        fileNames[slot]->setTextFormat(Qt::PlainText);
        fileNames[slot]->setWordWrap(true);
        files->addWidget(choose, static_cast<int>(slot), 0);
        files->addWidget(fileNames[slot], static_cast<int>(slot), 1);
        QObject::connect(choose, &QPushButton::clicked, &dialog, [&, slot] {
            load(slot, QFileDialog::getOpenFileName(&dialog, QStringLiteral("Open Performance Recording"),
                recordings[slot] ? QFileInfo(recordings[slot]->path).absolutePath() : folder, QStringLiteral("Performance recording (*.json)")));
        });
    }
    files->setColumnStretch(1, 1);
    files->addWidget(swap, 0, 2);
    files->addWidget(format, 1, 2);
    layout.addLayout(files);
    layout.addWidget(setup);
    layout.addWidget(launch);
    layout.addWidget(table);
    layout.addWidget(chart, 1);
    layout.addWidget(status);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    layout.addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(swap, &QPushButton::clicked, &dialog, [&] { std::swap(recordings[0], recordings[1]); refresh(); });
    QObject::connect(format, &QComboBox::currentIndexChanged, &dialog, refresh);
    QObject::connect(table, &QTableWidget::currentCellChanged, &dialog, refresh);
    refresh();
    load(0, lastRecording);
    dialog.exec();
}

} // namespace engine::editor::qt
