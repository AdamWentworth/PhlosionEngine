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

#include <algorithm>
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

    EditorLandscapePaintEdit last{};
    panel.onPaintEdit = [&](const auto& edit) { last = edit; };
    EditorLandscapePaintInfo material{};
    panel.refreshPaint(material);
    panel.refresh(created,true,QString{});
    auto* choice=panel.findChild<QComboBox*>(QStringLiteral("LandscapePaintMaterial"));
    auto* blend=panel.findChild<QComboBox*>(QStringLiteral("LandscapePaintBlend"));
    CHECK(choice&&choice->isEnabled()&&!panel.brush());
    CHECK(status->text().contains(QStringLiteral("Choose a material")));
    choice->setCurrentIndex(2);
    choice->activated(2);
    CHECK(last.operation==EditorLandscapePaintOperation::Material&&last.material==EditorLandscapePaintMaterial::Custom);
    material.material=EditorLandscapePaintMaterial::Custom;
    material.layers={{{"Dirt",{210,187,149},false,false},{"Grass",{96,141,77},false,false}}};
    panel.refreshPaint(material);
    panel.refresh(created,true,QStringLiteral("Custom two-layer material"));
    CHECK(paint->itemText(1)==QStringLiteral("Grass")&&panel.brush());
    CHECK(panel.brush(true)->tool==engine::scene::LandscapeTool::Sand);
    blend->activated(1);
    CHECK(last.operation==EditorLandscapePaintOperation::Blend&&last.blend==engine::scene::LandscapeBlend::Height);
    const auto buttons=panel.findChildren<QPushButton*>();
    const auto fill=std::find_if(buttons.begin(),buttons.end(),[](const auto* button) {
        return button->text()==QStringLiteral("Fill Layer");
    });
    CHECK(fill!=buttons.end()&&(*fill)->isEnabled());
    (*fill)->click();
    CHECK(last.operation==EditorLandscapePaintOperation::Fill&&last.layer==1);

    const std::array library{
        engine::scene::LandscapeMaterialChoice{"sand", "Loose Sand"},
        engine::scene::LandscapeMaterialChoice{"pebbles", "Gravel"},
        engine::scene::LandscapeMaterialChoice{"soil", "Cracked Ground"},
    };
    material.material=EditorLandscapePaintMaterial::None;
    panel.refreshPaint(material,{.catalog=library});
    CHECK(choice->count()==4);
    choice->activated(3);
    CHECK(last.material==EditorLandscapePaintMaterial::ProjectMaterials);
    material.material=EditorLandscapePaintMaterial::ProjectMaterials;
    panel.refreshPaint(material,{.catalog=library});
    CHECK(!panel.brush()&&paint->count()==3);
    panel.refreshPaint(material,{.catalog=library,.assigned={"sand","pebbles","soil"}});
    panel.refresh(created,true,QStringLiteral("Project Landscape Materials"));
    paint->setCurrentIndex(2);
    CHECK(paint->itemText(2).contains(QStringLiteral("Cracked Ground")));
    CHECK(panel.brush()->tool==engine::scene::LandscapeTool::PaintLayerTwo);
    CHECK(panel.brush(true)->tool==engine::scene::LandscapeTool::EraseLayerTwo);
    CHECK(blend->itemText(1)==QStringLiteral("Microblend"));
    auto* surface=panel.findChild<QComboBox*>(QStringLiteral("LandscapeLayerProjectMaterial"));
    CHECK(surface&&surface->isVisible()&&surface->currentData().toString()==QStringLiteral("soil"));
    std::string assigned;
    panel.onPaintEdit=[&](const auto& edit) { last=edit; assigned=edit.name?edit.name:""; };
    surface->activated(surface->findData(QStringLiteral("pebbles")));
    CHECK(last.operation==EditorLandscapePaintOperation::ProjectMaterial&&last.layer==2&&assigned=="pebbles");

    const std::array recipes{engine::scene::LandscapeMaterialChoice{"outskirt-terrain","Outskirt Terrain"}};
    std::array<EditorLandscapeTarget,8> stack{};
    for(auto& target:stack) target={"target","Base","sand"};
    stack[7]={"asphalt-patches","Asphalt Patches","soil",engine::scene::LandscapeBlend::Height,true};
    panel.refreshPaint(material,{}, {.catalog=library,.recipes=recipes,.targets=stack,.recipe="outskirt-terrain"});
    CHECK(choice->currentText()==QStringLiteral("Outskirt Terrain")&&paint->count()==8);
    choice->activated(choice->currentIndex());
    CHECK(last.operation==EditorLandscapePaintOperation::AssignRecipe&&assigned=="outskirt-terrain");
    paint->setCurrentIndex(7);
    CHECK(paint->currentText()==QStringLiteral("Asphalt Patches"));
    CHECK(panel.brush()->tool==engine::scene::landscapeTargetTool(engine::scene::LandscapeTool::ProjectPaint,7));
    CHECK(panel.brush(true)->tool==engine::scene::landscapeTargetTool(engine::scene::LandscapeTool::ProjectErase,7));
    CHECK(surface->currentData().toString()==QStringLiteral("soil"));

    auto* importPalette=panel.findChild<QPushButton*>(QStringLiteral("LandscapeImportPalette"));
    auto* importSurface=panel.findChild<QPushButton*>(QStringLiteral("LandscapeImportSurface"));
    auto* exportPalette=panel.findChild<QPushButton*>(QStringLiteral("LandscapeExportPalette"));
    CHECK(importPalette&&importSurface&&exportPalette&&!importPalette->isVisible()&&!exportPalette->isVisible());
    material.material=EditorLandscapePaintMaterial::None;
    panel.refreshPaint(material,{},{},true);
    CHECK(importPalette->isVisible()&&importSurface->isVisible()&&choice->count()==4);
    choice->activated(3);
    CHECK(last.material==EditorLandscapePaintMaterial::ProjectMaterials);
    material.material=EditorLandscapePaintMaterial::ProjectMaterials;
    const std::array<EditorLandscapeTarget,1> unassigned{{{"base","Base",""}}};
    panel.refreshPaint(material,{}, {.targets=unassigned},true);
    CHECK(paint->count()==1&&!panel.brush()&&!exportPalette->isEnabled());
    panel.refreshPaint(material,{}, {.catalog=library,.recipes=recipes,.targets=stack,.recipe="outskirt-terrain"},true);
    CHECK(exportPalette->isVisible()&&exportPalette->isEnabled());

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
