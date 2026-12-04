#include "QtAssetThumbnail.h"

#include "engine/assets/phlosion/PhlosionMeshAsset.h"
#include "engine/assets/phlosion/PhlosionSceneArchive.h"
#include "engine/models/PhlosionModelObject.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QSaveFile>

#include <ktx.h>
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <span>

namespace engine::editor::qt {
namespace {

constexpr int kThumbnailExtent = 160;
constexpr qint64 kMaxThumbnailSourceBytes = 32 * 1024 * 1024;
constexpr std::size_t kMaxPreviewIndices = 270'000;

QString suffix(const WorkspaceAsset& asset) {
    return QFileInfo(QString::fromStdString(asset.thumbnailPath.empty() ? asset.path : asset.thumbnailPath)).suffix().toLower();
}

QByteArray readThumbnailFile(const std::filesystem::path& path) {
    QFile file(QFileInfo(path).filePath());
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > kMaxThumbnailSourceBytes) return {};
    return file.read(kMaxThumbnailSourceBytes + 1);
}

QImage loadImage(const std::filesystem::path& path, int extent) {
    QImageReader reader(QFileInfo(path).filePath());
    reader.setAutoTransform(true);
    const auto size = reader.size();
    if (!size.isValid() || size.width() > 8192 || size.height() > 8192) return {};
    reader.setScaledSize(size.scaled(extent, extent, Qt::KeepAspectRatio));
    return reader.read();
}

QImage scaledImageFromRgba(const unsigned char* pixels, int width, int height, int extent) {
    const QImage image(pixels, width, height, QImage::Format_RGBA8888);
    const auto scaled = image.size().scaled(extent, extent, Qt::KeepAspectRatio);
    return scaled == image.size() ? image.copy() : image.scaled(scaled, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

QImage loadJpeg(const std::filesystem::path& path, int extent) {
    const auto bytes = readThumbnailFile(path);
    if (bytes.isEmpty() || bytes.size() > kMaxThumbnailSourceBytes) return {};
    const auto* data = reinterpret_cast<const unsigned char*>(bytes.constData());
    const auto length = static_cast<int>(bytes.size());
    int width = 0;
    int height = 0;
    int channels = 0;
    if (!stbi_info_from_memory(data, length, &width, &height, &channels) || width > 8192 || height > 8192) return {};
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
        stbi_load_from_memory(data, length, &width, &height, &channels, STBI_rgb_alpha), stbi_image_free);
    return pixels ? scaledImageFromRgba(pixels.get(), width, height, extent) : QImage{};
}

QImage loadKtx(const std::filesystem::path& path, int extent) {
    const auto bytes = readThumbnailFile(path);
    if (bytes.isEmpty() || bytes.size() > kMaxThumbnailSourceBytes) return {};
    ktxTexture2* raw = nullptr;
    if (ktxTexture2_CreateFromMemory(reinterpret_cast<const ktx_uint8_t*>(bytes.constData()),
            static_cast<ktx_size_t>(bytes.size()), KTX_TEXTURE_CREATE_NO_FLAGS, &raw) != KTX_SUCCESS || !raw) return {};
    const std::unique_ptr<ktxTexture2, decltype(&ktxTexture2_Destroy)> texture(raw, ktxTexture2_Destroy);
    constexpr std::uint32_t rgba8Unorm = 37;
    constexpr std::uint32_t rgba8Srgb = 43;
    if (raw->numDimensions != 2 || raw->numLayers != 1 || raw->numFaces != 1 ||
        (raw->vkFormat != rgba8Unorm && raw->vkFormat != rgba8Srgb) ||
        raw->baseWidth > 4096 || raw->baseHeight > 4096 || raw->numLevels == 0) return {};
    const auto maxLevel = raw->numLevels - 1;
    std::uint32_t level = 0;
    auto width = raw->baseWidth;
    auto height = raw->baseHeight;
    while (level < maxLevel && std::max(width, height) > static_cast<unsigned>(extent * 2)) {
        width = std::max(1u, width / 2);
        height = std::max(1u, height / 2);
        ++level;
    }
    auto* base = ktxTexture(raw);
    ktx_size_t offset = 0;
    if (ktxTexture_LoadImageData(base, nullptr, 0) != KTX_SUCCESS ||
        ktxTexture_GetImageOffset(base, level, 0, 0, &offset) != KTX_SUCCESS) return {};
    const auto size = ktxTexture_GetDataSize(base);
    const auto* pixels = ktxTexture_GetData(base);
    if (!width || !height || !pixels || offset > size || static_cast<ktx_size_t>(width) * height * 4 > size - offset) return {};
    return scaledImageFromRgba(pixels + offset, static_cast<int>(width), static_cast<int>(height), extent);
}

std::filesystem::path authoredThumbnail(const std::filesystem::path& root, const WorkspaceAsset& asset) {
    if (asset.id.empty() || asset.id.find_first_of(":\\") != std::string::npos) return {};
    const auto id = QFileInfo(QString::fromStdString(asset.id)).filesystemFilePath();
    if (id.has_root_path() || std::ranges::any_of(id, [](const auto& component) { return component == ".."; })) return {};
    auto image = root / "content/thumbnails" / id;
    image += ".png";
    return image;
}

bool readStaticMesh(const std::filesystem::path& path, bool embedded, assets::phlosion::MeshAsset& mesh) {
    using namespace assets::phlosion;
    const auto file = readThumbnailFile(path);
    if (file.isEmpty() || file.size() > kMaxThumbnailSourceBytes) return false;
    const std::vector<std::uint8_t> bytes(file.begin(), file.end());
    const MeshAssetLimits limits{.maxVertices = 200'000, .maxIndices = kMaxPreviewIndices};
    if (!embedded) return decodeMeshAsset(bytes, mesh, limits);
    CookedArchiveInfo archive;
    if (!inspectCookedArchive(bytes, CookedArchiveKind::Prefab, archive)) return false;
    const auto entry = std::ranges::find_if(archive.files, [](const auto& file) { return file.virtualPath.ends_with(".phmesh"); });
    PrefabArchiveStore store;
    std::vector<std::uint8_t> geometry;
    return entry != archive.files.end() && store.loadBytes(bytes) && store.readBytes(entry->virtualPath, geometry)
        && decodeMeshAsset(geometry, mesh, limits);
}

struct PreviewTriangle {
    std::array<QPointF, 3> points;
    float depth;
    QColor color;
};

template<typename Position, typename Color>
QImage drawMesh(std::span<const std::uint32_t> indices, std::size_t vertexCount, Position position, Color color) {
    if (indices.empty() || indices.size() > kMaxPreviewIndices || indices.size() % 3 != 0) return {};
    const auto forward = glm::normalize(glm::vec3(0.65f, 0.42f, 1.0f));
    const auto right = glm::normalize(glm::cross(glm::vec3(0, 1, 0), forward));
    const auto up = glm::cross(forward, right);
    const auto light = glm::normalize(glm::vec3(-0.3f, 0.9f, 0.8f));
    std::vector<PreviewTriangle> triangles;
    triangles.reserve(indices.size() / 3);
    double minX = std::numeric_limits<double>::infinity();
    double minY = minX;
    double maxX = -minX;
    double maxY = -minX;
    for (std::size_t face = 0; face < indices.size() / 3; ++face) {
        std::array<glm::vec3, 3> vertices;
        for (std::size_t corner = 0; corner < 3; ++corner) {
            const auto index = indices[face * 3 + corner];
            if (index >= vertexCount) return {};
            vertices[corner] = position(index, face);
            const auto value = vertices[corner];
            if (!std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z)) return {};
        }
        const auto normal = glm::cross(vertices[1] - vertices[0], vertices[2] - vertices[0]);
        if (!(glm::dot(normal, normal) > 0.0f)) continue;
        const float shade = 0.42f + 0.58f * std::abs(glm::dot(glm::normalize(normal), light));
        PreviewTriangle triangle{{}, glm::dot((vertices[0] + vertices[1] + vertices[2]) / 3.0f, forward), color(face, shade)};
        for (std::size_t corner = 0; corner < 3; ++corner) {
            const auto vertex = vertices[corner];
            const double x = glm::dot(vertex, right);
            const double y = -glm::dot(vertex, up);
            triangle.points[corner] = {x, y};
            minX = std::min(minX, x);
            minY = std::min(minY, y);
            maxX = std::max(maxX, x);
            maxY = std::max(maxY, y);
        }
        triangles.push_back(std::move(triangle));
    }
    const auto extent = std::max(maxX - minX, maxY - minY);
    if (triangles.empty() || !std::isfinite(extent) || extent <= 0.0) return {};
    const auto scale = (kThumbnailExtent - 30.0) / extent;
    const QPointF origin(kThumbnailExtent * 0.5, kThumbnailExtent * 0.5);
    const QPointF center((minX + maxX) * 0.5, (minY + maxY) * 0.5);
    std::ranges::sort(triangles, {}, &PreviewTriangle::depth);
    QImage image(kThumbnailExtent, kThumbnailExtent, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    for (const auto& triangle : triangles) {
        const QPointF points[]{origin + (triangle.points[0] - center) * scale,
                               origin + (triangle.points[1] - center) * scale,
                               origin + (triangle.points[2] - center) * scale};
        painter.setPen(QPen(triangle.color, 0.5));
        painter.setBrush(triangle.color);
        painter.drawConvexPolygon(points, 3);
    }
    return image;
}

QColor shadedColor(glm::vec3 base, float shade) {
    if (!std::isfinite(base.x) || !std::isfinite(base.y) || !std::isfinite(base.z)) base = {0.6f, 0.7f, 0.8f};
    const auto color = glm::clamp(base * shade, glm::vec3(0.0f), glm::vec3(1.0f));
    return QColor::fromRgbF(color.r, color.g, color.b);
}

} // namespace

QImage loadAssetImage(const std::filesystem::path& projectRoot, const WorkspaceAsset& asset, int extent) {
    const auto extension = suffix(asset);
    const auto& previewPath = asset.thumbnailPath.empty() ? asset.path : asset.thumbnailPath;
    const auto path = (projectRoot / QFileInfo(QString::fromStdString(previewPath)).filesystemFilePath()).lexically_normal();
    if (extension == u"ktx2") return loadKtx(path, extent);
    if (extension == u"jpg" || extension == u"jpeg") return loadJpeg(path, extent);
    if (extension == u"png") return loadImage(path, extent);
    return {};
}

QImage loadAssetThumbnail(const std::filesystem::path& projectRoot, const WorkspaceAsset& asset) {
    if (const auto authored = authoredThumbnail(projectRoot, asset); !authored.empty()) {
        if (auto image = loadImage(authored, kThumbnailExtent); !image.isNull()) return image;
    }
    const auto extension = suffix(asset);
    if (extension != u"phmesh" && extension != u"phlo") return loadAssetImage(projectRoot, asset, kThumbnailExtent);
    const auto path = projectRoot / QFileInfo(QString::fromStdString(asset.path)).filesystemFilePath();
    models::MeshData model;
    if (extension == u"phlo" && models::loadModelPreviewGeometry(path, model)) {
        return drawMesh(model.indices, model.vertices.size(), [&](auto index, auto face) {
            const auto vertex = model.vertices[index].position;
            const int node = face < model.triangleNodeIndex.size() ? model.triangleNodeIndex[face] : -1;
            if (node >= 0 && static_cast<std::size_t>(node) < model.bindNodeGlobals.size()) {
                return glm::vec3(model.bindNodeGlobals[node] * glm::vec4(vertex, 1));
            }
            return vertex;
        }, [&](auto face, float shade) {
            return shadedColor(face < model.triangleBaseColors.size() ? model.triangleBaseColors[face]
                                                                    : glm::vec3(0.66f, 0.76f, 0.87f), shade);
        });
    }
    assets::phlosion::MeshAsset mesh;
    if (!readStaticMesh(path, extension == u"phlo", mesh)) return {};
    return drawMesh(mesh.indices, mesh.vertices.size(), [&](auto index, auto) {
        const auto& xyz = mesh.vertices[index].position;
        return glm::vec3(xyz[0], xyz[1], xyz[2]);
    }, [](auto, float shade) { return shadedColor({0.64f, 0.75f, 0.85f}, shade); });
}

QImage loadCachedAssetThumbnail(const std::filesystem::path& projectRoot, const WorkspaceAsset& asset,
                               const QString& cacheDirectory) {
    if (cacheDirectory.isEmpty()) return loadAssetThumbnail(projectRoot, asset);
    const auto name = QCryptographicHash::hash(QByteArray::fromStdString(asset.id), QCryptographicHash::Sha256).toHex();
    const auto path = QDir(cacheDirectory).filePath(QString::fromLatin1(name) + QStringLiteral(".png"));
    const auto stamp = [](const QFileInfo& file) {
        return file.isFile() ? QStringLiteral("%1:%2").arg(file.size()).arg(file.lastModified().toMSecsSinceEpoch())
                             : QStringLiteral("missing");
    };
    const auto& previewPath = asset.thumbnailPath.empty() ? asset.path : asset.thumbnailPath;
    const auto source = previewPath.find("://") == std::string::npos
        ? QFileInfo(projectRoot / QFileInfo(QString::fromStdString(previewPath)).filesystemFilePath()) : QFileInfo{};
    const QFileInfo authored(authoredThumbnail(projectRoot, asset));
    const auto revision = QStringLiteral("1\n%1\n%2\n%3")
        .arg(QString::fromStdString(previewPath), stamp(source), stamp(authored));
    QImageReader reader(path, "png");
    const auto size = reader.size();
    if (size.isValid() && size.width() <= kThumbnailExtent && size.height() <= kThumbnailExtent) {
        auto image = reader.read();
        if (!image.isNull() && image.text(QStringLiteral("source_revision")) == revision) return image;
    }
    auto image = loadAssetThumbnail(projectRoot, asset);
    if (!image.isNull() && QDir().mkpath(cacheDirectory)) {
        image.setText(QStringLiteral("source_revision"), revision);
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly) && image.save(&file, "PNG")) file.commit();
    }
    return image;
}

} // namespace engine::editor::qt
