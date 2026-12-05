#include "../src/engine/editor/qt/QtLandscape.h"

#include <QApplication>
#include <QComboBox>
#include <QImage>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>

#include <cmath>
#include <iostream>
#include <stdexcept>

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

void clickTab(QTabWidget& tabs, int index) {
    auto* bar = tabs.tabBar();
    const auto at = bar->tabRect(index).center();
    const auto global = bar->mapToGlobal(at);
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(at), QPointF(global),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(at), QPointF(global),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(bar, &press);
    QApplication::sendEvent(bar, &release);
}

int main(int argc, char** argv) try {
    QApplication application(argc, argv);
    using namespace engine::editor;
    qt::LandscapePanel panel(nullptr);
    panel.setAttribute(Qt::WA_DontShowOnScreen);
    panel.resize(360, 580);
    panel.show();
    QApplication::processEvents();
    auto* tabs = panel.findChild<QTabWidget*>(QStringLiteral("LandscapeTabs"));
    auto* create = panel.findChild<QPushButton*>(QStringLiteral("CreateLandscape"));
    CHECK(tabs && create && tabs->count() == 3);
    CHECK(tabs->tabText(0) == QStringLiteral("Manage"));
    CHECK(!tabs->isEnabled() && !panel.brush());
    const EditorLandscapeInfo empty{.available=true,.columns=11,.rows=17,.spacing=.5f,.origin={8.5f,.45f,-31}};
    const EditorLandscapeInfo created{.available=true,.exists=true,.columns=11,.rows=17,.spacing=.5f};
    panel.refresh(empty,true);
    CHECK(tabs->isEnabled() && tabs->isTabEnabled(1) && tabs->isTabEnabled(2));
    auto* sculpt = panel.findChild<QComboBox*>(QStringLiteral("LandscapeSculptBrush"));
    auto* paint = panel.findChild<QComboBox*>(QStringLiteral("LandscapePaintLayer"));
    auto* sculptManage = panel.findChild<QPushButton*>(QStringLiteral("LandscapeSculptManage"));
    auto* paintManage = panel.findChild<QPushButton*>(QStringLiteral("LandscapePaintManage"));
    auto* status = panel.findChild<QLabel*>(QStringLiteral("LandscapeStatus"));
    CHECK(sculpt && paint && sculptManage && paintManage && status);

    clickTab(*tabs, 1);
    CHECK(tabs->currentIndex()==1 && !sculpt->isEnabled() && sculptManage->isVisible() && !panel.brush());
    CHECK(status->text().contains(QStringLiteral("Create or import a Landscape")));
    clickTab(*tabs, 2);
    CHECK(tabs->currentIndex()==2 && !paint->isEnabled() && paintManage->isVisible() && !panel.brush());
    paintManage->click();
    CHECK(tabs->currentIndex()==0 && create->isVisible());

    EditorLandscapeCreate request;
    panel.onCreate = [&](const EditorLandscapeCreate& params) {
        request=params;
        panel.refresh(created,true);
    };
    create->click();
    CHECK(request.columns==11 && request.rows==17 && request.spacing==.5f && request.origin[2]==-31);
    CHECK(!create->isVisible() && !panel.brush());
    clickTab(*tabs, 1);
    CHECK(tabs->currentIndex()==1 && sculpt->isEnabled() && !sculptManage->isVisible());
    const std::array sculptTools{engine::scene::LandscapeTool::Raise, engine::scene::LandscapeTool::Lower,
        engine::scene::LandscapeTool::Smooth, engine::scene::LandscapeTool::Flatten};
    CHECK(sculpt->count()==static_cast<int>(sculptTools.size()));
    for (int index=0; index<sculpt->count(); ++index) {
        sculpt->setCurrentIndex(index);
        CHECK(panel.brush() && panel.brush()->tool==sculptTools[index]);
    }
    clickTab(*tabs, 2);
    CHECK(tabs->currentIndex()==2 && paint->isEnabled() && !paintManage->isVisible());
    CHECK(panel.brush() && panel.brush()->tool==engine::scene::LandscapeTool::Sand);
    paint->setCurrentIndex(1);
    CHECK(panel.brush() && panel.brush()->tool==engine::scene::LandscapeTool::Gravel);
    panel.refresh(empty,true);
    CHECK(tabs->currentIndex()==2 && paintManage->isVisible() && !panel.brush());
    panel.refresh(created,true);
    CHECK(tabs->currentIndex()==2 && panel.brush() && panel.brush()->tool==engine::scene::LandscapeTool::Gravel);
    panel.refresh(created,false);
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
    std::cout<<"Landscape tab clicks, setup, sculpt and paint tools, and 16-bit heightmap import passed\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
