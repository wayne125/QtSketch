// src/app/render/ChemImageProvider.cpp
#include "ChemImageProvider.h"
#include "ChemImageDepictionInternal.h"
#include "molecule/DocumentState.h"
#include "molecule/EditableMolecule.h"
#include "indigo.h"

#include <QCryptographicHash>
#include <QHash>
#include <QList>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QThreadPool>
#include <QUrlQuery>
#include <algorithm>
#include <atomic>
#include <memory>

namespace {

struct StoredStructure {
    QString data;
    bool isFunctionalGroup = false;
    bool pinned = false;
    int batchRefCount = 0;
};

QString computeStructureKey(const QString& data, bool isFunctionalGroup) {
    const QString trimmed = data.trimmed();
    if (trimmed.isEmpty()) return QString();
    QByteArray payload;
    payload.reserve(trimmed.size() + 8);
    payload.append(isFunctionalGroup ? "FG:" : "MOL:");
    payload.append(trimmed.toUtf8());
    return QString::fromLatin1(
        QCryptographicHash::hash(payload, QCryptographicHash::Sha1).toHex().left(20));
}

QMutex g_storeMutex;
QHash<QString, StoredStructure> g_structureStore;

QMutex g_imageCacheMutex;
QHash<QString, QImage> g_imageCache;
QList<QString> g_imageCacheOrder;
constexpr int kMaxCachedImages = 1200;
std::atomic<bool> g_shuttingDown{false};

QThreadPool& providerThreadPool() {
    static QThreadPool pool;
    static const bool configured = []() {
        pool.setMaxThreadCount(3);
        pool.setExpiryTimeout(15000);
        return true;
    }();
    (void)configured;
    return pool;
}

// Separate 1-thread lane for high-cyclomatic polycyclic cages or very large payloads so
// expensive depictions can never occupy all 3 threads of providerThreadPool().
QThreadPool& heavyDepictionThreadPool() {
    static QThreadPool pool;
    static const bool configured = []() {
        pool.setMaxThreadCount(1);
        pool.setExpiryTimeout(15000);
        return true;
    }();
    (void)configured;
    return pool;
}

bool looksLikeHeavyOrCagePayload(const QString& data) {
    if (data.size() > 8192) return true;
    const QString trimmed = data.trimmed();
    if (trimmed.isEmpty()) return false;
    if (!trimmed.contains(QLatin1Char('\n'))) {
        int ringTokens = 0;
        bool inBracket = false;
        for (int i = 0; i < trimmed.size(); ++i) {
            const QChar ch = trimmed[i];
            if (ch == QLatin1Char('[')) { inBracket = true; continue; }
            if (ch == QLatin1Char(']')) { inBracket = false; continue; }
            if (inBracket) continue;
            if (ch == QLatin1Char('%') && i + 2 < trimmed.size() &&
                trimmed[i + 1].isDigit() && trimmed[i + 2].isDigit()) {
                ++ringTokens;
                i += 2;
            } else if (ch.isDigit()) {
                ++ringTokens;
            }
        }
        return (ringTokens / 2) > 8;
    }
    const QStringList lines = data.split(QLatin1Char('\n'));
    if (lines.size() > 3) {
        const QString& counts = lines[3];
        if (counts.size() >= 6) {
            bool okA = false, okB = false;
            const int atoms = counts.left(3).trimmed().toInt(&okA);
            const int bonds = counts.mid(3, 3).trimmed().toInt(&okB);
            if (okA && okB && atoms > 0 && (bonds - atoms + 1) > 8) {
                return true;
            }
        }
    }
    return false;
}

struct ScopedIndigoSession {
    unsigned long long id = 0;
    ScopedIndigoSession() : id(indigoAllocSessionId()) {
        indigoSetSessionId(id);
    }
    ~ScopedIndigoSession() {
        if (id != 0) indigoReleaseSessionId(id);
    }
};

QImage computeOrFetchCachedDepiction(const QString& rawId, const QSize& requestedSize) {
    QString key = rawId;
    bool darkMode = false;
    const int qIdx = key.indexOf(QLatin1Char('?'));
    if (qIdx >= 0) {
        const QUrlQuery query(key.mid(qIdx + 1));
        darkMode = (query.queryItemValue(QStringLiteral("dark")) == QLatin1String("1"));
        key = key.left(qIdx);
    }

    const QSize effSize(requestedSize.width() > 0 ? requestedSize.width() : 288,
                        requestedSize.height() > 0 ? requestedSize.height() : 176);
    const QString cacheKey = QStringLiteral("%1|%2x%3|%4")
                                 .arg(key)
                                 .arg(effSize.width())
                                 .arg(effSize.height())
                                 .arg(darkMode ? 1 : 0);

    {
        QMutexLocker lock(&g_imageCacheMutex);
        const auto it = g_imageCache.constFind(cacheKey);
        if (it != g_imageCache.constEnd()) {
            return it.value();
        }
    }

    StoredStructure stored;
    bool found = false;
    {
        QMutexLocker lock(&g_storeMutex);
        const auto it = g_structureStore.constFind(key);
        if (it != g_structureStore.constEnd()) {
            stored = it.value();
            found = true;
        }
    }

    if (found && !stored.data.isEmpty()) {
        QImage image = ChemImageProvider::renderStructureImage(
            stored.data, stored.isFunctionalGroup, effSize, darkMode);
        if (!image.isNull()) {
            // Re-check under store-then-cache lock order so a concurrent releaseStructures()
            // cannot be followed by an in-flight worker repopulating g_imageCache.
            QMutexLocker storeLock(&g_storeMutex);
            if (g_structureStore.contains(key)) {
                QMutexLocker cacheLock(&g_imageCacheMutex);
                if (!g_imageCache.contains(cacheKey)) {
                    if (g_imageCacheOrder.size() >= kMaxCachedImages) {
                        const QString oldest = g_imageCacheOrder.takeFirst();
                        g_imageCache.remove(oldest);
                    }
                    g_imageCache.insert(cacheKey, image);
                    g_imageCacheOrder.append(cacheKey);
                }
            }
        }
        return image;
    }

    QImage empty(effSize, QImage::Format_ARGB32_Premultiplied);
    empty.fill(Qt::transparent);
    return empty;
}

class ChemAsyncImageResponse;

struct ResponseBridge {
    QMutex mutex;
    ChemAsyncImageResponse* owner = nullptr;
    std::atomic<bool> cancelled{false};
};

class ChemAsyncImageResponse final : public QQuickImageResponse {
public:
    ChemAsyncImageResponse() : m_bridge(std::make_shared<ResponseBridge>()) {
        m_bridge->owner = this;
    }

    ~ChemAsyncImageResponse() override {
        m_bridge->cancelled.store(true, std::memory_order_release);
        QMutexLocker lock(&m_bridge->mutex);
        m_bridge->owner = nullptr;
    }

    void cancel() override {
        m_bridge->cancelled.store(true, std::memory_order_release);
    }

    QQuickTextureFactory* textureFactory() const override {
        QMutexLocker lock(&m_imageMutex);
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }

    void completeFromWorker(QImage img) {
        if (m_finished) return;
        m_finished = true;
        if (!m_bridge->cancelled.load(std::memory_order_acquire)) {
            QMutexLocker lock(&m_imageMutex);
            m_image = std::move(img);
        }
        emit finished();
    }

    std::shared_ptr<ResponseBridge> bridge() const { return m_bridge; }

private:
    std::shared_ptr<ResponseBridge> m_bridge;
    mutable QMutex m_imageMutex;
    QImage m_image;
    bool m_finished = false;
};

} // namespace

ChemImageProvider::ChemImageProvider() = default;

QQuickImageResponse* ChemImageProvider::requestImageResponse(const QString& id,
                                                             const QSize& requestedSize) {
    auto* response = new ChemAsyncImageResponse();
    if (g_shuttingDown.load(std::memory_order_acquire)) {
        QMetaObject::invokeMethod(
            response,
            [response]() { response->completeFromWorker(QImage()); },
            Qt::QueuedConnection);
        return response;
    }
    std::shared_ptr<ResponseBridge> bridge = response->bridge();

    QString key = id;
    const int qIdx = key.indexOf(QLatin1Char('?'));
    if (qIdx >= 0) key = key.left(qIdx);

    bool routeToHeavy = false;
    {
        QMutexLocker lock(&g_storeMutex);
        const auto it = g_structureStore.constFind(key);
        if (it != g_structureStore.constEnd()) {
            routeToHeavy = looksLikeHeavyOrCagePayload(it->data);
        }
    }

    QThreadPool& pool = routeToHeavy ? heavyDepictionThreadPool() : providerThreadPool();
    pool.start([bridge, id, requestedSize]() {
        QImage img;
        if (!g_shuttingDown.load(std::memory_order_acquire) &&
            !bridge->cancelled.load(std::memory_order_acquire)) {
            img = computeOrFetchCachedDepiction(id, requestedSize);
        }
        if (g_shuttingDown.load(std::memory_order_acquire) ||
            bridge->cancelled.load(std::memory_order_acquire)) {
            img = QImage();
        }
        QMutexLocker lock(&bridge->mutex);
        if (!bridge->owner) return;
        ChemAsyncImageResponse* owner = bridge->owner;
        QMetaObject::invokeMethod(
            owner,
            [owner, img = std::move(img)]() mutable {
                owner->completeFromWorker(std::move(img));
            },
            Qt::QueuedConnection);
    });
    return response;
}

void ChemImageProvider::shutdown() {
    g_shuttingDown.store(true, std::memory_order_release);
    providerThreadPool().waitForDone();
    heavyDepictionThreadPool().waitForDone();
}

QString ChemImageProvider::internStructure(const QString& data, bool isFunctionalGroup) {
    const QString key = computeStructureKey(data, isFunctionalGroup);
    if (key.isEmpty()) return QString();

    QMutexLocker lock(&g_storeMutex);
    auto it = g_structureStore.find(key);
    if (it == g_structureStore.end()) {
        g_structureStore.insert(key, StoredStructure{data, isFunctionalGroup, /*pinned=*/true, /*batchRefCount=*/0});
    } else {
        it->pinned = true;
    }
    return key;
}

QString ChemImageProvider::retainStructure(const QString& data, bool isFunctionalGroup) {
    const QString key = computeStructureKey(data, isFunctionalGroup);
    if (key.isEmpty()) return QString();

    QMutexLocker lock(&g_storeMutex);
    auto it = g_structureStore.find(key);
    if (it == g_structureStore.end()) {
        g_structureStore.insert(key, StoredStructure{data, isFunctionalGroup, /*pinned=*/false, /*batchRefCount=*/1});
    } else {
        ++(it->batchRefCount);
    }
    return key;
}

void ChemImageProvider::releaseStructures(const QStringList& keys) {
    if (keys.isEmpty()) return;
    QMutexLocker storeLock(&g_storeMutex);
    QStringList evictedKeys;
    for (const QString& key : keys) {
        auto it = g_structureStore.find(key);
        if (it == g_structureStore.end()) continue;
        if (it->batchRefCount > 0) --(it->batchRefCount);
        if (it->batchRefCount <= 0 && !it->pinned) {
            g_structureStore.erase(it);
            evictedKeys.append(key);
        }
    }
    if (evictedKeys.isEmpty()) return;
    QMutexLocker cacheLock(&g_imageCacheMutex);
    for (const QString& evicted : evictedKeys) {
        const QString prefix = evicted + QLatin1Char('|');
        for (int i = g_imageCacheOrder.size() - 1; i >= 0; --i) {
            if (g_imageCacheOrder[i].startsWith(prefix)) {
                g_imageCache.remove(g_imageCacheOrder[i]);
                g_imageCacheOrder.removeAt(i);
            }
        }
    }
}

QString ChemImageProvider::retainBatchStructure(const QString& data) {
    return retainStructure(data, false);
}

void ChemImageProvider::releaseBatchStructures(const QStringList& keys) {
    releaseStructures(keys);
}

int ChemImageProvider::storedStructureCount() {
    QMutexLocker lock(&g_storeMutex);
    return g_structureStore.size();
}

QImage ChemImageProvider::renderStructureImage(const QString& data,
                                               bool isFunctionalGroup,
                                               const QSize& targetSize,
                                               bool darkMode) {
    ScopedIndigoSession sessionGuard;
    try {
        if (data.trimmed().startsWith(QLatin1String("$RXN"))) {
            DocumentState rxnDoc;
            if (rxnDoc.replaceWithReaction(data)) {
                return chem_image_depiction::renderMoleculeToCard(rxnDoc.molecule(), false, targetSize, darkMode);
            }
        }
        EditableMolecule mol(data);
        mol.ensure2dCoordinates();
        return chem_image_depiction::renderMoleculeToCard(mol, isFunctionalGroup, targetSize, darkMode);
    } catch (...) {
        const int w = std::clamp(targetSize.width() > 0 ? targetSize.width() : 288, 32, 2048);
        const int h = std::clamp(targetSize.height() > 0 ? targetSize.height() : 176, 24, 2048);
        QImage fallback(w, h, QImage::Format_ARGB32_Premultiplied);
        fallback.fill(Qt::transparent);
        return fallback;
    }
}
