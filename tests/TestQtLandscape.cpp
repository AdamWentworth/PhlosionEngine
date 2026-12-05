#include "../src/engine/editor/qt/QtLandscape.h"

#include <QApplication>
#include <QComboBox>
#include <QImage>
#include <QPushButton>
#include <QTabWidget>
#include <QTemporaryDir>

#include <cmath>
#include <iostream>
#include <stdexcept>

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

int main(int argc, char** argv) try {
    QApplication application(argc, argv);
    using namespace engine::editor;
    qt::LandscapePanel panel(nullptr);
    auto* tabs = panel.findChild<QTabWidget*>(QStringLiteral("LandscapeTabs"));
    auto* create = panel.findChild<QPushButton*>(QStringLiteral("CreateLandscape"));
    CHECK(tabs && create && tabs->count() == 3);
    CHECK(tabs->tabText(0) == QStringLiteral("Manage"));
    CHECK(!tabs->isEnabled() && !panel.brush());
    panel.refresh({.available=true,.columns=11,.rows=17,.spacing=.5f,.origin={8.5f,.45f,-31}},true);
    CHECK(tabs->isEnabled() && !tabs->isTabEnabled(1));
    EditorLandscapeCreate request;
    panel.onCreate = [&](const EditorLandscapeCreate& params) { request=params; };
    create->click();
    CHECK(request.columns==11 && request.rows==17 && request.spacing==.5f && request.origin[2]==-31);
    panel.refresh({.available=true,.exists=true,.columns=11,.rows=17,.spacing=.5f},true);
    CHECK(tabs->isTabEnabled(1) && tabs->isTabEnabled(2) && !panel.brush());
    tabs->setCurrentIndex(1);
    auto* sculpt = panel.findChild<QComboBox*>(QStringLiteral("LandscapeSculptBrush"));
    CHECK(sculpt && sculpt->count()==4 && panel.brush()->tool==engine::scene::LandscapeTool::Raise);
    sculpt->setCurrentIndex(3);
    CHECK(panel.brush()->tool==engine::scene::LandscapeTool::Flatten);
    tabs->setCurrentIndex(2);
    auto* paint = panel.findChild<QComboBox*>(QStringLiteral("LandscapePaintLayer"));
    CHECK(paint && panel.brush()->tool==engine::scene::LandscapeTool::Sand);
    paint->setCurrentIndex(1);
    CHECK(panel.brush()->tool==engine::scene::LandscapeTool::Gravel);
    panel.refresh({.available=true,.exists=true,.columns=11,.rows=17,.spacing=.5f},false);
    CHECK(!tabs->isEnabled() && !panel.brush());

    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const auto path=tmp.filePath(QStringLiteral("heightmap.png"));
    QImage image(2,2,QImage::Format_Grayscale16);
    auto* upper=reinterpret_cast<quint16*>(image.scanLine(0));
    auto* lower=reinterpret_cast<quint16*>(image.scanLine(1));
    upper[0]=0;upper[1]=32768;lower[0]=65535;lower[1]=16384;
    CHECK(image.save(path));
    QString error;
    const auto imported=qt::loadLandscapeHeightmap(path,10,error);
    CHECK(imported && imported->columns==2 && imported->rows==2 && imported->heights.size()==4);
    CHECK(imported->heights[0]==0 && imported->heights[2]==10);
    CHECK(std::abs(imported->heights[1]-5)<.0002f);
    CHECK(!qt::loadLandscapeHeightmap(tmp.filePath(QStringLiteral("missing.png")),10,error) && !error.isEmpty());
    std::cout<<"Landscape Manage, Sculpt, Paint, and 16-bit heightmap import passed\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
