#pragma once
#include <QObject>
#include <optional>
#include <QMap>
#include <QList>
#include <QVariantList>
#include <QtQml/qqml.h>
#include <memory>
#include "../v8_process.h"
#include "app/molecule/BiopolymerTabHost.h"
#include "app/molecule/TemplateLibrary.h"

class DocumentManager : public QObject, public BiopolymerTabHost {
    Q_OBJECT
    QML_NAMED_ELEMENT(DocumentManager)
    QML_SINGLETON

    Q_PROPERTY(QVariantList docIds READ docIds NOTIFY docIdsChanged)
    Q_PROPERTY(int activeDocId READ activeDocId WRITE setActiveDocId NOTIFY activeDocIdChanged)

public:
    explicit DocumentManager(QObject *parent = nullptr);
    ~DocumentManager() override;

    QVariantList docIds() const;
    int activeDocId() const { return m_activeDocId; }
    void setActiveDocId(int docId);

    Q_INVOKABLE int addDocument();
    Q_INVOKABLE void closeDocument(int docId);
    Q_INVOKABLE QObject* documentFor(int docId) const;

    // A per-document identity for naming recovery/autosave files on disk, distinct
    // from docId. docId is a small in-process counter that restarts at 1 every
    // launch, so two different app sessions mint the exact same docId sequence --
    // a brand-new document today could otherwise collide with, and later clean-exit
    // delete, an unrelated earlier crash's still-unrecovered autosave file of the
    // same number. recoveryId is a UUID, generated fresh per document and never
    // reused across sessions, so that collision class cannot happen. Callers must
    // look this up BEFORE closeDocument(docId) removes the mapping.
    Q_INVOKABLE QString recoveryIdFor(int docId) const;
    Q_INVOKABLE QString reloadTemplateLibrary();
    Q_INVOKABLE QString retainTransientDepiction(const QString& data) const;
    Q_INVOKABLE void releaseTransientDepictions(const QStringList& keys) const;
    Q_INVOKABLE QVariantMap saveDocumentProject(int docId, const QUrl& fileUrl, const QString& expectedFingerprint = QString());
    Q_INVOKABLE void applyUndoLimits(int maxSteps, int maxMemoryMiB);
    // Total undo/redo entries applyUndoLimits(maxSteps, maxMemoryMiB) would drop across all open
    // documents. Read-only: lets the options dialog confirm before trimming history.
    Q_INVOKABLE int undoEntriesLostWithLimits(int maxSteps, int maxMemoryMiB) const;

    // BiopolymerTabHost interface (tab-level OpenAsNew + non-destructive recovery)
    int activeTabId() const override;
    DocumentState* documentStateForTab(int tabId) override;
    int createFreshTab() override;
    void dropFreshTab(int tabId) override;
    void activateTab(int tabId) override;

signals:
    void docIdsChanged();
    void activeDocIdChanged();
    void templateLibraryReloaded();

private:
    QMap<int, V8Process*> m_documents;
    QMap<int, QString> m_recoveryIds;
    QList<int> m_order;
    int m_nextDocId = 1;
    int m_activeDocId = -1;
    int m_prevActiveBeforeFresh = -1;

    // Lazily constructed the first time a C++-engine document is created (addDocument's
    // own body below) -- a JS-only session never pays the cost of parsing ~473 SDF
    // records through Indigo. Shared across every C++-engine document/tab rather than
    // one per document, since TemplateLibrary(const TemplateLibrary&) is deleted (not
    // copyable) and reparsing the same 3 files per tab would be wasteful. Never
    // constructed eagerly, never destroyed early -- lives for the process lifetime once
    // it exists.
    std::unique_ptr<TemplateLibrary> m_templateLibrary;
    QString m_loadedCustomTemplatesDir;
    std::optional<QString> m_failedCustomTemplatesDir;
};
