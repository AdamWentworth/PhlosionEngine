#include "engine/editor/EditorBuildProfile.h"
#include "engine/editor/EditorProjectPluginContract.h"
#include "engine/render/Camera3D.h"
#include "engine/render/D3D12RenderBackend.h"
#include "engine/render/VulkanRenderBackend.h"

#include <glm/gtc/type_ptr.hpp>

#include <QApplication>
#include <QCommandLineParser>
#include <QDockWidget>
#include <QEvent>
#include <QLabel>
#include <QLibrary>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPalette>
#include <QPlatformSurfaceEvent>
#include <QPointer>
#include <QStatusBar>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWindow>

#include <windows.h>

#include <bit>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {

using namespace engine::editor;

class Project {
public:
    explicit Project(const std::filesystem::path& path) {
        std::string error;
        std::filesystem::path scenePath;
        std::filesystem::path pluginPath;
        if (!loadProjectDescriptor(path, descriptor, &error)
            || !resolveStartupScenePath(path, descriptor, scenePath, &error)
            || !resolveEditorPluginPath(path, descriptor, PHLOSION_EDITOR_BUILD_CONFIGURATION, pluginPath, &error)) {
            throw std::runtime_error(error);
        }
        library_.setFileName(QString::fromStdWString(pluginPath.wstring()));
        if (!library_.load()) {
            throw std::runtime_error(library_.errorString().toStdString());
        }
        const auto getContract = std::bit_cast<EditorProjectPluginContractFn>(
            library_.resolve(kEditorProjectPluginContractSymbol));
        const auto* contract = getContract ? getContract() : nullptr;
        if (!validateEditorProjectPluginContract(contract, PHLOSION_EDITOR_BUILD_CONFIGURATION, error)) {
            throw std::runtime_error(error);
        }
        runtime_ = Runtime(contract->createRuntime(), contract->destroyRuntime);
        if (!runtime_) {
            throw std::runtime_error("The editor plugin failed to create a runtime.");
        }
        descriptorPath_ = path.generic_string();
        projectRoot_ = path.parent_path().generic_string();
        scenePath_ = scenePath.generic_string();
        const EditorProjectOpenContext context{
            .descriptor = &descriptor,
            .descriptorPath = descriptorPath_.c_str(),
            .projectRoot = projectRoot_.c_str(),
            .startupScenePath = scenePath_.c_str()
        };
        if (!runtime_->open(context, &error)) {
            throw std::runtime_error(error);
        }
    }

    ~Project() {
        runtime_.reset();
        library_.unload();
    }

    IEditorProjectRuntime& runtime() { return *runtime_; }

    ProjectDescriptor descriptor;

private:
    using Runtime = std::unique_ptr<IEditorProjectRuntime, DestroyEditorProjectRuntimeFn>;
    QLibrary library_;
    std::string descriptorPath_;
    std::string projectRoot_;
    std::string scenePath_;
    Runtime runtime_{nullptr, nullptr};
};

class SceneViewport final : public QWindow {
public:
    SceneViewport(IEditorProjectRuntime& runtime, bool useVulkan, QLabel& status, int frameLimit)
        : runtime_(runtime), useVulkan_(useVulkan), status_(&status), frameLimit_(frameLimit) {
        setTitle(QStringLiteral("Scene"));
        camera_.setPosition({0.0f, 2.0f, 6.0f});
        camera_.lookAt({0.0f, 0.0f, 0.0f});
        timer_.setInterval(16);
        connect(&timer_, &QTimer::timeout, this, &SceneViewport::renderFrame);
    }

private:
    void exposeEvent(QExposeEvent*) override {
        if (isExposed()) {
            if (!timer_.isActive()) {
                timer_.start();
            }
        } else {
            timer_.stop();
            releasePointer();
        }
    }

    bool event(QEvent* event) override {
        if (event->type() == QEvent::PlatformSurface
            && static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType()
                == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
            timer_.stop();
            releasePointer();
            renderer_.reset();
        } else if (event->type() == QEvent::WindowDeactivate) {
            releasePointer();
        }
        return QWindow::event(event);
    }

    void focusInEvent(QFocusEvent*) override {
        focused_ = true;
        updateStatus();
    }

    void focusOutEvent(QFocusEvent*) override {
        focused_ = false;
        releasePointer();
        updateStatus();
    }

    void mousePressEvent(QMouseEvent* event) override {
        requestActivate();
        if (event->button() == Qt::RightButton && !pointerCaptured_) {
            if (setMouseGrabEnabled(true)) {
                showPointerCapture(true);
            }
        }
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::RightButton) {
            releasePointer();
        }
    }

    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Escape && pointerCaptured_) {
            releasePointer();
        } else {
            QWindow::keyPressEvent(event);
        }
    }

    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override {
        if (static_cast<const MSG*>(message)->message == WM_CAPTURECHANGED && pointerCaptured_) {
            showPointerCapture(false);
        }
        return QWindow::nativeEvent(type, message, result);
    }

    void releasePointer() {
        if (pointerCaptured_) {
            showPointerCapture(false);
            setMouseGrabEnabled(false);
        }
    }

    void showPointerCapture(bool captured) {
        pointerCaptured_ = captured;
        updateStatus();
        std::cout << "[Qt Scene] mouse capture=" << (captured ? "acquired" : "released")
                  << '\n' << std::flush;
    }

    void updateStatus() {
        if (!status_) {
            return;
        }
        const auto input = pointerCaptured_ ? QStringLiteral("Mouse captured")
            : focused_ ? QStringLiteral("Scene focused") : QStringLiteral("Scene unfocused");
        status_->setText(QStringLiteral("%1   ·   %2 × %3 px   ·   %4%   ·   %5")
            .arg(useVulkan_ ? QStringLiteral("Vulkan") : QStringLiteral("D3D12"))
            .arg(pixelSize_.width()).arg(pixelSize_.height())
            .arg(qRound(devicePixelRatio() * 100.0)).arg(input));
    }

    void renderFrame() {
        try {
            const auto hwnd = reinterpret_cast<HWND>(winId());
            RECT client{};
            if (!GetClientRect(hwnd, &client) || client.right <= 0 || client.bottom <= 0) {
                return;
            }
            const QSize size(static_cast<int>(client.right), static_cast<int>(client.bottom));
            const auto position = camera_.getPosition();
            const auto direction = camera_.getDirection();
            const auto target = camera_.getTarget();
            if (!renderer_) {
                const engine::render::Win32RenderWindow window{hwnd};
                if (useVulkan_) {
                    renderer_ = std::make_unique<VulkanRenderBackend>(window, size.width(), size.height(), true);
                } else {
                    renderer_ = std::make_unique<D3D12RenderBackend>(window, size.width(), size.height(), true);
                }
                runtime_.prewarm(*renderer_, {glm::value_ptr(position), glm::value_ptr(direction), glm::value_ptr(target)});
            } else if (size != pixelSize_) {
                renderer_->onResize(size.width(), size.height());
            }
            if (size != pixelSize_ || pixelRatio_ != devicePixelRatio()) {
                pixelSize_ = size;
                pixelRatio_ = devicePixelRatio();
                camera_.setAspectRatio(static_cast<float>(size.width()) / static_cast<float>(size.height()));
                updateStatus();
                std::cout << "[Qt Scene] renderer=" << renderer_->backendId()
                          << " pixels=" << size.width() << 'x' << size.height()
                          << " scale=" << pixelRatio_ << '\n' << std::flush;
            }
            const glm::mat4 viewProjection = camera_.getProjectionMatrix() * camera_.getViewMatrix();
            runtime_.update(0.0f);
            renderer_->beginFrame(0.02f, 0.02f, 0.02f, 1.0f);
            renderer_->beginWorldSceneColorPass(size.width(), size.height());
            runtime_.render({
                .renderer = renderer_.get(),
                .viewProjectionMatrix4x4 = glm::value_ptr(viewProjection),
                .surfaceWidth = size.width(),
                .surfaceHeight = size.height(),
                .cameraWorldPosition3 = glm::value_ptr(position),
                .cameraForward3 = glm::value_ptr(direction),
                .cameraTarget3 = glm::value_ptr(target)
            });
            renderer_->endWorldSceneColorPass();
            renderer_->endFrame();
            if (frameLimit_ > 0 && ++framesRendered_ >= frameLimit_) {
                timer_.stop();
                QCoreApplication::quit();
            }
        } catch (const std::exception& error) {
            timer_.stop();
            std::cerr << "[Qt Scene] " << error.what() << '\n';
            QCoreApplication::exit(1);
        }
    }

    IEditorProjectRuntime& runtime_;
    bool useVulkan_;
    QPointer<QLabel> status_;
    const int frameLimit_;
    QTimer timer_;
    Camera3D camera_{45.0f, 1.0f, 0.1f, 1'000.0f};
    std::unique_ptr<IRenderBackend> renderer_;
    QSize pixelSize_;
    qreal pixelRatio_ = 0.0;
    int framesRendered_ = 0;
    bool focused_ = false;
    bool pointerCaptured_ = false;
};

void configureWindow(QMainWindow& window, Project& project, bool useVulkan, int frameLimit) {
    window.setWindowTitle(QStringLiteral("Phlosion Editor — %1")
        .arg(QString::fromStdString(project.descriptor.displayName)));
    window.resize(1100, 720);

    auto* hierarchy = new QDockWidget(QStringLiteral("Hierarchy"), &window);
    hierarchy->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    auto* tree = new QTreeWidget(hierarchy);
    tree->setHeaderHidden(true);
    tree->setMinimumWidth(200);
    const auto& descriptor = project.descriptor;
    auto* scene = new QTreeWidgetItem(tree, {QString::fromStdString(descriptor.startupSceneId)});
    for (const auto& entry : descriptor.scenes) {
        if (entry.sceneId == descriptor.startupSceneId) {
            scene->setText(0, QString::fromStdString(entry.displayName));
            break;
        }
    }
    auto& runtime = project.runtime();
    for (std::size_t index = 0; index < runtime.layoutObjectCount(); ++index) {
        const auto object = runtime.layoutObject(index);
        if (object.stableId && *object.stableId) {
            auto* item = new QTreeWidgetItem(scene, {
                QString::fromUtf8(object.displayName ? object.displayName : object.stableId)
            });
            item->setData(0, Qt::UserRole, QString::fromUtf8(object.stableId));
        }
    }
    tree->expandAll();
    QObject::connect(tree, &QTreeWidget::currentItemChanged, tree, [&runtime](QTreeWidgetItem* item) {
        const auto id = item ? item->data(0, Qt::UserRole).toString().toUtf8() : QByteArray{};
        runtime.selectLayoutObject(id.isEmpty() ? nullptr : id.constData());
    });
    hierarchy->setWidget(tree);
    window.addDockWidget(Qt::LeftDockWidgetArea, hierarchy);
    window.resizeDocks({hierarchy}, {240}, Qt::Horizontal);

    auto* status = new QLabel(QStringLiteral("Starting Scene viewport…"));
    window.statusBar()->addPermanentWidget(status);
    window.statusBar()->showMessage(QStringLiteral("Hold the right mouse button in Scene to capture"));
    auto* central = new QWidget;
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* heading = new QLabel(QStringLiteral("Scene"), central);
    heading->setContentsMargins(12, 7, 12, 7);
    layout->addWidget(heading);
    auto* viewport = QWidget::createWindowContainer(new SceneViewport(runtime, useVulkan, *status, frameLimit), central);
    viewport->setMinimumSize(240, 160);
    viewport->setFocusPolicy(Qt::StrongFocus);
    layout->addWidget(viewport, 1);
    window.setCentralWidget(central);
}

} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("Phlosion Qt Editor"));
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Phlosion native Scene viewport prototype"));
    parser.addHelpOption();
    const QCommandLineOption projectOption(QStringLiteral("project"), QStringLiteral("Project descriptor"), QStringLiteral("path"));
    const QCommandLineOption rendererOption(QStringLiteral("renderer"), QStringLiteral("D3D12 or Vulkan renderer"), QStringLiteral("name"), QStringLiteral("d3d12"));
    const QCommandLineOption framesOption(QStringLiteral("frames"), QStringLiteral("Exit after presenting this many frames"), QStringLiteral("count"));
    parser.addOptions({projectOption, rendererOption, framesOption});
    parser.process(application);

    try {
        const auto renderer = parser.value(rendererOption);
        if (renderer != QStringLiteral("d3d12") && renderer != QStringLiteral("vulkan")) {
            throw std::runtime_error("Choose --renderer=d3d12 or --renderer=vulkan.");
        }
        int frameLimit = 0;
        if (parser.isSet(framesOption)) {
            bool parsed = false;
            frameLimit = parser.value(framesOption).toInt(&parsed);
            if (!parsed || frameLimit <= 0) {
                throw std::runtime_error("--frames must be a positive integer.");
            }
        }
        const auto path = parser.isSet(projectOption)
            ? std::filesystem::path(parser.value(projectOption).toStdWString())
            : std::filesystem::path(QCoreApplication::applicationDirPath().toStdWString())
                / ".." / "PublicAssetFixture.phlosion.project.json";
        Project project(std::filesystem::absolute(path).lexically_normal());
        application.setStyle(QStringLiteral("Fusion"));
        auto palette = application.palette();
        palette.setColor(QPalette::Window, QColor(QStringLiteral("#22252b")));
        palette.setColor(QPalette::Base, QColor(QStringLiteral("#181b21")));
        palette.setColor(QPalette::WindowText, QColor(QStringLiteral("#ece9e1")));
        palette.setColor(QPalette::Text, QColor(QStringLiteral("#ece9e1")));
        palette.setColor(QPalette::Highlight, QColor(QStringLiteral("#a9693f")));
        palette.setColor(QPalette::HighlightedText, Qt::white);
        application.setPalette(palette);

        QMainWindow window;
        configureWindow(window, project, renderer == QStringLiteral("vulkan"), frameLimit);
        window.show();
        return application.exec();
    } catch (const std::exception& error) {
        std::cerr << "[Phlosion Qt Editor] " << error.what() << '\n';
        return 1;
    }
}
