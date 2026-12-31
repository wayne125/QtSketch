// src/app/ShortcutRegistry.h
#ifndef SHORTCUTREGISTRY_H
#define SHORTCUTREGISTRY_H

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqml.h>

struct ShortcutActionDef {
    const char* id;
    const char* scope;         // "app" | "hover_atom" | "hover_bond"
    const char* scopeBadge;    // "App" | "Tool" | "Hover Atom" | "Hover Bond"
    const char* label;
    const char* actionKind;    // "app" | "tool" | "atom_label" | "atom_charge" | "atom_fg" | "bond_type"
    const char* payload;       // tool id, element label, charge delta ("+1"/"-1"), FG name ("CO2H", etc.)
    int bondOrder = 0;
    int bondStereo = 0;
    const char* defaultSeq;
    const char* chemdrawSeq;
    const char* marvinSeq;
};

// Centralized keyboard shortcut & context-sensitive chemical hotkey registry.
// Persisted atomically at <AppDataLocation>/shortcuts.json (schemaVersion: 1).
class ShortcutRegistry : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QString activeProfile READ activeProfile WRITE setActiveProfile NOTIFY shortcutsChanged)
    Q_PROPERTY(int revision READ revision NOTIFY shortcutsChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    static constexpr int kSchemaVersion = 1;

    explicit ShortcutRegistry(QObject* parent = nullptr);
    explicit ShortcutRegistry(const QString& customFilePath, QObject* parent = nullptr);
    ~ShortcutRegistry() override = default;

    static QString defaultShortcutsFilePath();
    static const QList<ShortcutActionDef>& actionCatalog();
    static const ShortcutActionDef* findAction(const QString& actionId);
    static QString builtInSequence(const ShortcutActionDef& def, const QString& profile);

    QString activeProfile() const { return m_activeProfile; }
    int revision() const { return m_revision; }
    QString lastError() const { return m_lastError; }
    QString filePath() const { return m_filePath; }

    void setActiveProfile(const QString& profile);
    Q_INVOKABLE bool selectProfile(const QString& profile);

    Q_INVOKABLE QString sequenceFor(const QString& actionId) const;
    Q_INVOKABLE QString defaultSequenceFor(const QString& actionId) const;
    Q_INVOKABLE QVariantList entriesForTable(const QString& tableGroup, const QString& filterText = QString()) const;
    Q_INVOKABLE QString formatKeyEvent(int key, int modifiers) const;
    Q_INVOKABLE bool isTextFormatKeyAvailable(int key, int modifiers) const;
    Q_INVOKABLE QVariantMap checkConflict(const QString& actionId, const QString& sequence) const;
    Q_INVOKABLE bool assignBinding(const QString& actionId, const QString& sequence, bool reassignOnConflict = false);
    Q_INVOKABLE bool resetKey(const QString& actionId);
    Q_INVOKABLE bool resetProfile();
    Q_INVOKABLE bool resetAllToDefaultProfile();
    Q_INVOKABLE QVariantMap resolveCanvasKey(int key, int modifiers, bool hoveringAtom, bool hoveringBond) const;

    Q_INVOKABLE bool exportKeymapToFile(const QUrl& fileUrl);
    Q_INVOKABLE bool importKeymapFromFile(const QUrl& fileUrl);
    bool exportKeymapJson(const QString& filePath);
    bool importKeymapJson(const QString& filePath);

Q_SIGNALS:
    void shortcutsChanged();
    void lastErrorChanged();

private:
    void loadFromDisk();
    bool saveToDisk(const QString& path, bool recordError = true);
    QJsonObject toJsonObject() const;
    void applyJsonObject(const QJsonObject& obj);
    void setLastError(const QString& err);
    void bumpRevision();
    QStringList conflictingIds(const QString& actionId, const QString& normSeq) const;
    static QString normalizeProfile(const QString& raw);
    static QString formatNormalizedCombo(int key, int modifiers);
    static QString normalizeSequenceString(const QString& raw);
    static bool isValidSequenceString(const QString& raw);
    static bool isWindowLevelAction(const ShortcutActionDef& def);
    static bool scopesOverlap(const ShortcutActionDef& a, const ShortcutActionDef& b);
    static QString stripKeypadModifiers(const QString& normSeq);
    static bool sequencesConflict(const QString& seqA, const QString& seqB);
    static bool isReservedCanvasSequence(const QString& normSeq);
    static bool hasKeypadStroke(const QString& normSeq);
    static bool hasModifierOnlyStroke(const QString& raw);
    static bool validateKeymapJson(const QJsonObject& obj, QString* outError);
    static bool validateKeymapHeader(const QJsonObject& obj, QString* outError);
    static bool validateProfileMap(const QString& profileName, const QJsonObject& mapObj,
                                   QHash<QString, QString>& mergedOut, QString* outError);
    static bool validateProfileConflicts(const QString& profileName,
                                         const QHash<QString, QString>& merged, QString* outError);

    QString m_filePath;
    QString m_activeProfile = QStringLiteral("default");
    QHash<QString, QHash<QString, QString>> m_profileOverrides;
    int m_revision = 0;
    QString m_lastError;
    bool m_persistenceBlocked = false;
};

#endif // SHORTCUTREGISTRY_H
