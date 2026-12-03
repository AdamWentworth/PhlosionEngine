#include "QtViewportImageComparison.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <stdexcept>

namespace engine::editor::qt {
namespace {

constexpr qint64 maxImagePixels = 4096ll * 4096ll;
constexpr unsigned differenceAmplification = 4;

bool supportedSize(QSize size) {
    return size.width() > 0 && size.height() > 0 && qint64(size.width()) * size.height() <= maxImagePixels;
}

enum class ImageView { Reference, Candidate, Wipe, Difference };

class ComparisonImage final : public QWidget {
public:
    explicit ComparisonImage(QWidget& parent) : QWidget(&parent) {
        setAccessibleName(QStringLiteral("Viewport image comparison"));
    }

    void present(const QImage& reference, const QImage& candidate, const QImage& difference,
                 ImageView view, int divider, bool actualSize) {
        image_ = view == ImageView::Difference ? difference : view == ImageView::Candidate ? candidate : reference;
        overlay_ = view == ImageView::Wipe ? candidate : QImage{};
        divider_ = divider;
        actualSize_ = actualSize;
        setMinimumSize(actualSize && !image_.isNull() ? image_.size() : QSize(1, 1));
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), palette().brush(QPalette::Base));
        if (image_.isNull()) return;
        const auto size = actualSize_ ? image_.size() : image_.size().scaled(this->size(), Qt::KeepAspectRatio);
        const QRect destination(QPoint((width() - size.width()) / 2, (height() - size.height()) / 2), size);
        painter.drawImage(destination, image_);
        if (overlay_.isNull()) return;
        const int split = destination.left() + size.width() * divider_ / 100;
        painter.save();
        painter.setClipRect(QRect(split, destination.top(), destination.right() + 1 - split, size.height()));
        painter.drawImage(destination, overlay_);
        painter.restore();
        if (divider_ > 0 && divider_ < 100) {
            painter.setPen(palette().color(QPalette::Highlight));
            painter.drawLine(split, destination.top(), split, destination.bottom());
        }
    }

private:
    QImage image_;
    QImage overlay_;
    int divider_ = 50;
    bool actualSize_ = false;
};

} // namespace

QImage readViewportPng(const QString& path) {
    QImageReader reader(path, "png");
    if (!supportedSize(reader.size())) {
        throw std::runtime_error(QStringLiteral("Could not read %1 as a PNG of at most 16,777,216 pixels.")
            .arg(QFileInfo(path).fileName()).toStdString());
    }
    auto image = reader.read();
    if (image.isNull() || !supportedSize(image.size())) {
        throw std::runtime_error(QStringLiteral("Could not read %1. %2")
            .arg(QFileInfo(path).fileName(), reader.errorString()).toStdString());
    }
    return image;
}

ViewportImageDifference compareViewportImagePixels(const QImage& reference, const QImage& candidate) {
    if (!supportedSize(reference.size()) || reference.size() != candidate.size()) {
        throw std::invalid_argument("Choose images with the same pixel dimensions and at most 16,777,216 pixels.");
    }
    const auto a = reference.convertToFormat(QImage::Format_RGBA8888);
    const auto b = candidate.convertToFormat(QImage::Format_RGBA8888);
    ViewportImageDifference result{QImage(a.size(), QImage::Format_Grayscale8)};
    if (a.isNull() || b.isNull() || result.amplified.isNull()) {
        throw std::runtime_error("There is insufficient memory to compare these images.");
    }
    quint64 totalError = 0;
    for (int y = 0; y < a.height(); ++y) {
        const auto* left = a.constScanLine(y);
        const auto* right = b.constScanLine(y);
        auto* difference = result.amplified.scanLine(y);
        for (int x = 0; x < a.width(); ++x, left += 4, right += 4) {
            unsigned pixelError = 0;
            for (int channel = 0; channel < 4; ++channel) {
                const auto error = static_cast<unsigned>(std::abs(int(left[channel]) - int(right[channel])));
                totalError += error;
                pixelError = std::max(pixelError, error);
            }
            result.changedPixels += pixelError > 0;
            result.maximumChannelError = std::max(pixelError, result.maximumChannelError);
            difference[x] = static_cast<uchar>(std::min(255u, pixelError * differenceAmplification));
        }
    }
    result.meanChannelError = static_cast<double>(totalError) / (4.0 * a.width() * a.height());
    return result;
}

void showViewportImageComparison(QWidget& parent, const QString& folder) {
    QDialog dialog(&parent);
    dialog.setWindowTitle(QStringLiteral("Compare Viewport Images"));
    dialog.resize(900, 690);
    QVBoxLayout layout(&dialog);
    auto* files = new QGridLayout;
    files->setColumnStretch(1, 1);
    std::array<QString, 2> paths;
    std::array<QImage, 2> images;
    ViewportImageDifference difference;
    auto* status = new QLabel(&dialog);
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    status->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    auto* scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    auto* canvas = new ComparisonImage(*scroll);
    scroll->setWidget(canvas);
    auto* controls = new QHBoxLayout;
    auto* mode = new QComboBox(&dialog);
    mode->setAccessibleName(QStringLiteral("Comparison view"));
    mode->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    mode->setMinimumContentsLength(15);
    auto* scale = new QComboBox(&dialog);
    scale->setAccessibleName(QStringLiteral("Image scale"));
    scale->addItems({QStringLiteral("Fit"), QStringLiteral("100%")});
    auto* divider = new QSlider(Qt::Horizontal, &dialog);
    divider->setAccessibleName(QStringLiteral("Wipe position"));
    divider->setRange(0, 100);
    divider->setValue(50);
    controls->addWidget(mode);
    controls->addWidget(scale);
    controls->addWidget(divider, 1);
    controls->addStretch(1);

    const auto paint = [&] {
        const auto view = static_cast<ImageView>(mode->currentData().toInt());
        divider->setVisible(view == ImageView::Wipe);
        canvas->present(images[0], images[1], difference.amplified, view, divider->value(), scale->currentIndex() == 1);
    };
    const auto refresh = [&] {
        const QSignalBlocker block(mode);
        const auto previous = mode->currentData();
        mode->clear();
        if (!images[0].isNull()) mode->addItem(QStringLiteral("Reference"), int(ImageView::Reference));
        if (!images[1].isNull()) mode->addItem(QStringLiteral("Candidate"), int(ImageView::Candidate));
        const bool comparable = !images[0].isNull() && images[0].size() == images[1].size();
        const bool both = !images[0].isNull() && !images[1].isNull();
        difference = {};
        try {
            if (comparable) {
                difference = compareViewportImagePixels(images[0], images[1]);
                mode->addItem(QStringLiteral("Wipe"), int(ImageView::Wipe));
                mode->addItem(QStringLiteral("Difference ×4"), int(ImageView::Difference));
                mode->setCurrentIndex(difference.changedPixels ? 3 : 2);
                const QLocale locale;
                const quint64 pixels = quint64(images[0].width()) * quint64(images[0].height());
                status->setText(QStringLiteral("%1 of %2 pixels differ · Mean RGBA error %3 · Maximum %4")
                    .arg(locale.toString(difference.changedPixels), locale.toString(pixels),
                         locale.toString(difference.meanChannelError, 'g', 6)).arg(difference.maximumChannelError));
            } else if (both) {
                status->setText(QStringLiteral("Images have different pixel dimensions. Open a matching pair to measure differences."));
            } else {
                status->clear();
            }
        } catch (const std::exception& error) {
            status->setText(QString::fromUtf8(error.what()));
        }
        if (!comparable && previous.isValid() && mode->findData(previous) >= 0) {
            mode->setCurrentIndex(mode->findData(previous));
        }
        mode->setEnabled(mode->count() > 1);
        paint();
    };
    for (std::size_t slot = 0; slot < images.size(); ++slot) {
        const auto title = slot == 0 ? QStringLiteral("Open &Reference…") : QStringLiteral("Open &Candidate…");
        auto* choose = new QPushButton(title, &dialog);
        auto* name = new QLabel(&dialog);
        name->setTextFormat(Qt::PlainText);
        files->addWidget(choose, int(slot), 0);
        files->addWidget(name, int(slot), 1);
        QObject::connect(choose, &QPushButton::clicked, &dialog, [&, slot, name] {
            const auto& previous = paths[slot].isEmpty() ? paths[1 - slot] : paths[slot];
            const auto path = QFileDialog::getOpenFileName(&dialog, QStringLiteral("Open Viewport Image"),
                previous.isEmpty() ? folder : QFileInfo(previous).absolutePath(), QStringLiteral("PNG images (*.png)"));
            if (path.isEmpty()) return;
            try {
                images[slot] = readViewportPng(path);
            } catch (const std::exception& error) {
                status->setText(QString::fromUtf8(error.what()));
                return;
            }
            paths[slot] = path;
            name->setText(QStringLiteral("%1 · %2 × %3").arg(QFileInfo(path).fileName())
                .arg(images[slot].width()).arg(images[slot].height()));
            name->setToolTip(path);
            refresh();
        });
    }
    layout.addLayout(files);
    layout.addLayout(controls);
    layout.addWidget(scroll, 1);
    layout.addWidget(status);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    layout.addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, paint);
    QObject::connect(scale, &QComboBox::currentIndexChanged, &dialog, paint);
    QObject::connect(divider, &QSlider::valueChanged, &dialog, paint);
    refresh();
    dialog.exec();
}

} // namespace engine::editor::qt
