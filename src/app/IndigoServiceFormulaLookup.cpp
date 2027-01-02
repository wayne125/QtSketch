// src/app/IndigoServiceFormulaLookup.cpp
#include "IndigoServiceInternal.h"
#include "AppPreferencesService.h"
#include "NameToStructure.h"
#include "molecule/ChemicalFormulaParser.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <QTimer>
#include <QtConcurrent>

namespace {

constexpr qint64 kMaxFormulaPubChemBytes = 1024 * 1024;

QString layoutSmilesLocal(const QString &smiles, const QString &title, QString *errOut = nullptr) {
    const unsigned long long sid = indigoAllocSessionId();
    indigoSetSessionId(sid);
    QString molfile;
    try {
        const int m = indigoLoadMoleculeFromString(smiles.toUtf8().constData());
        if (m < 0) {
            if (errOut) *errOut = QString::fromUtf8(indigoGetLastError());
        } else {
            if (!title.isEmpty()) indigoSetName(m, title.toUtf8().constData());
            if (indigoLayout(m) < 0) {
                if (errOut) *errOut = QString::fromUtf8(indigoGetLastError());
            } else {
                const char *mf = indigoMolfile(m);
                if (mf) molfile = QString::fromUtf8(mf);
                else if (errOut) *errOut = QString::fromUtf8(indigoGetLastError());
            }
            indigoFree(m);
        }
    } catch (...) {
        if (errOut) *errOut = QStringLiteral("Failed to lay out molecule.");
    }
    indigoFreeAllObjects();
    indigoReleaseSessionId(sid);
    return molfile;
}

QVariantList candidatesToVariantList(const QList<NameToStructure::FormulaCandidate> &list) {
    QVariantList out;
    out.reserve(list.size());
    for (const auto &c : list) {
        out.append(QVariantMap{
            {QStringLiteral("title"), c.title},
            {QStringLiteral("smiles"), c.smiles},
            {QStringLiteral("formula"), c.formula},
            {QStringLiteral("mw"), c.mw},
            {QStringLiteral("source"), c.source}
        });
    }
    return out;
}

QList<NameToStructure::FormulaCandidate> mergeCandidates(
    const QList<NameToStructure::FormulaCandidate> &offline,
    const QList<NameToStructure::FormulaCandidate> &online) {
    QList<NameToStructure::FormulaCandidate> merged = offline;
    QSet<QString> seen;
    for (const auto &c : offline) seen.insert(c.smiles);
    for (const auto &c : online) {
        if (!seen.contains(c.smiles)) {
            seen.insert(c.smiles);
            merged.append(c);
        }
    }
    return merged;
}

void emitSingleCandidateResult(const QPointer<IndigoService> &target,
                               const QVariantList &vlist,
                               const NameToStructure::FormulaCandidate &c,
                               int requestId) {
    QString layErr;
    const QString mf = layoutSmilesLocal(c.smiles, c.title, &layErr);
    emitOnGuiThread(target, [vlist, mf, layErr, c, requestId](IndigoService *svc) {
        if (!mf.isEmpty()) {
            emit svc->nameOrFormulaIdentified(vlist, mf, c.title, c.source, QString(), requestId);
        } else {
            const QString err = layErr.isEmpty()
                ? QStringLiteral("Failed to lay out structure for \"%1\".").arg(c.title)
                : layErr;
            emit svc->nameOrFormulaIdentified({}, QString(), QString(), QString(), err, requestId);
        }
    });
}

} // namespace

QString IndigoService::classifyNameOrFormulaInput(const QString &query) const {
    const QString trimmed = NameToStructure::cleanChemicalName(query);
    if (trimmed.isEmpty()) return QString();
    if (!NameToStructure::lookupOfflineSmiles(trimmed).isEmpty()) {
        return QStringLiteral("name");
    }
    const QString norm = ChemicalFormulaParser::normalizeInput(trimmed);
    if (ChemicalFormulaParser::isEmpiricalSumFormula(norm)) {
        return QStringLiteral("molecular_formula");
    }
    if (ChemicalFormulaParser::isMolecularFormulaQuery(norm)) {
        return QStringLiteral("condensed_formula");
    }
    return QStringLiteral("name");
}

void IndigoService::layoutCandidateSmiles(const QString &smiles, const QString &title, int requestId) {
    const QString trimmed = smiles.trimmed();
    if (trimmed.isEmpty()) {
        emit nameToStructureFinished(QString(), QString(), QStringLiteral("Selected candidate has no structure."), requestId);
        return;
    }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, trimmed, title, requestId]() {
        QString err;
        const QString mf = layoutSmilesLocal(trimmed, title, &err);
        emitOnGuiThread(self, [mf, err, requestId](IndigoService *s) {
            if (!mf.isEmpty()) emit s->nameToStructureFinished(mf, QStringLiteral("formula_candidate"), QString(), requestId);
            else emit s->nameToStructureFinished(QString(), QString(), err.isEmpty() ? QStringLiteral("Layout failed.") : err, requestId);
        });
    });
}

void IndigoService::identifyNameOrFormula(const QString &query, bool allowOnlinePubChem, int requestId) {
    const QString trimmed = NameToStructure::cleanChemicalName(query);
    if (trimmed.isEmpty()) {
        emit nameOrFormulaIdentified({}, QString(), QString(), QString(),
                                     QStringLiteral("Enter a chemical name or formula."), requestId);
        return;
    }
    if (trimmed.size() > 1024) {
        emit nameOrFormulaIdentified({}, QString(), QString(), QString(),
                                     QStringLiteral("Input is too long (maximum 1024 characters)."), requestId);
        return;
    }

    const bool strictOffline = AppPreferencesService::isStrictOfflineModeActive();
    const bool effectiveAllowOnline = allowOnlinePubChem && !strictOffline;
    const QString norm = ChemicalFormulaParser::normalizeInput(trimmed);

    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, trimmed, norm, strictOffline, effectiveAllowOnline, requestId]() {
        // 1. Offline exact dictionary name/abbreviation match first so reagent abbreviations
        //    composed of element letters (NBS, NCS, NIS, NHS, THF) never misroute to formula search.
        const QString dictSmi = NameToStructure::lookupOfflineSmiles(trimmed);
        if (!dictSmi.isEmpty()) {
            const QString mf = layoutSmilesLocal(dictSmi, trimmed);
            if (!mf.isEmpty()) {
                emitOnGuiThread(self, [mf, trimmed, requestId](IndigoService *s) {
                    emit s->nameOrFormulaIdentified({}, mf, trimmed, QStringLiteral("dictionary"), QString(), requestId);
                });
                return;
            }
        }

        const bool isSumFormula = ChemicalFormulaParser::isEmpiricalSumFormula(norm);
        const QList<NameToStructure::FormulaCandidate> offlineFormulaHits =
            isSumFormula ? NameToStructure::lookupOfflineFormulaCandidates(norm)
                         : QList<NameToStructure::FormulaCandidate>{};

        if (!isSumFormula) {
            // 2. Condensed structural formula or inorganic formula parser (offline)
            const auto fres = ChemicalFormulaParser::resolveStandalone(norm);
            if (fres.isValid() && !fres.group.molfile.isEmpty()) {
                const QString mf = fres.group.molfile;
                const QString title = fres.summaryLabel.isEmpty() ? norm : fres.summaryLabel;
                emitOnGuiThread(self, [mf, title, requestId](IndigoService *s) {
                    emit s->nameOrFormulaIdentified({}, mf, title, QStringLiteral("condensed_formula"), QString(), requestId);
                });
                return;
            }

            // 3. Indigo name parser fallback
            QString indigoMol;
            {
                const unsigned long long sid = indigoAllocSessionId();
                indigoSetSessionId(sid);
                const int m = indigoNameToStructure(trimmed.toUtf8().constData(), nullptr);
                if (m >= 0 && indigoCountAtoms(m) > 0 && indigoLayout(m) >= 0) {
                    const char *mf = indigoMolfile(m);
                    if (mf) indigoMol = QString::fromUtf8(mf);
                }
                if (m >= 0) indigoFree(m);
                indigoFreeAllObjects();
                indigoReleaseSessionId(sid);
            }
            if (!indigoMol.isEmpty()) {
                emitOnGuiThread(self, [indigoMol, trimmed, requestId](IndigoService *s) {
                    emit s->nameOrFormulaIdentified({}, indigoMol, trimmed, QStringLiteral("indigo"), QString(), requestId);
                });
                return;
            }

            // 4. Online PubChem name lookup (delegate to existing resolveNameToStructure)
            if (effectiveAllowOnline) {
                emitOnGuiThread(self, [trimmed, requestId](IndigoService *s) {
                    s->resolveNameToStructure(trimmed, true, requestId);
                });
                return;
            }

            const QString msg = strictOffline
                ? QStringLiteral("Could not resolve \"%1\" offline. Online PubChem lookup is blocked by Strict Offline Mode.").arg(trimmed)
                : QStringLiteral("Could not resolve \"%1\" offline. Enable online PubChem lookup or check the formula syntax.").arg(trimmed);
            emitOnGuiThread(self, [msg, requestId](IndigoService *s) {
                emit s->nameOrFormulaIdentified({}, QString(), QString(), QString(), msg, requestId);
            });
            return;
        }

        // Hill / empirical sum formula path (e.g. C9H8O4, C2H6O, C3H6O, CaCO3)
        QMap<QString, int> elemCounts;
        ChemicalFormulaParser::isMolecularFormulaQuery(norm, &elemCounts);
        const QString hillKey = ChemicalFormulaParser::canonicalFormulaKey(elemCounts);

        if (!effectiveAllowOnline) {
            if (offlineFormulaHits.size() == 1) {
                const auto &c = offlineFormulaHits.first();
                emitSingleCandidateResult(self, candidatesToVariantList(offlineFormulaHits), c, requestId);
                return;
            }
            if (offlineFormulaHits.size() > 1) {
                const QVariantList vlist = candidatesToVariantList(offlineFormulaHits);
                emitOnGuiThread(self, [vlist, hillKey, requestId](IndigoService *s) {
                    emit s->nameOrFormulaIdentified(vlist, QString(), hillKey, QStringLiteral("offline_index"), QString(), requestId);
                });
                return;
            }
            // No offline index hit; try standalone binary/inorganic formula fallback (e.g. CH4, NH3, SiH4)
            const auto fres = ChemicalFormulaParser::resolveStandalone(norm);
            if (fres.isValid() && !fres.group.molfile.isEmpty()) {
                const QString mf = fres.group.molfile;
                const QString title = fres.summaryLabel;
                emitOnGuiThread(self, [mf, title, requestId](IndigoService *s) {
                    emit s->nameOrFormulaIdentified({}, mf, title, QStringLiteral("formula"), QString(), requestId);
                });
                return;
            }
            const QString msg = strictOffline
                ? QStringLiteral("No offline match for formula \"%1\". Online PubChem search is blocked by Strict Offline Mode.").arg(norm)
                : QStringLiteral("No offline match for formula \"%1\". Enable online PubChem lookup to search compounds by molecular formula.").arg(norm);
            emitOnGuiThread(self, [msg, requestId](IndigoService *s) {
                emit s->nameOrFormulaIdentified({}, QString(), QString(), QString(), msg, requestId);
            });
            return;
        }

        // Online PubChem fastformula search on GUI thread, merged with offlineFormulaHits
        emitOnGuiThread(self, [hillKey, norm, offlineFormulaHits, requestId](IndigoService *s) {
            QPointer<IndigoService> guard(s);
            auto finishWithOfflineFallback = [guard, hillKey, norm, offlineFormulaHits, requestId](const QString &errMsg) {
                if (!guard) return;
                if (!offlineFormulaHits.isEmpty()) {
                    const QVariantList vlist = candidatesToVariantList(offlineFormulaHits);
                    if (offlineFormulaHits.size() == 1) {
                        const auto c = offlineFormulaHits.first();
                        (void)QtConcurrent::run([guard, vlist, c, requestId]() {
                            emitSingleCandidateResult(guard, vlist, c, requestId);
                        });
                    } else {
                        emit guard->nameOrFormulaIdentified(vlist, QString(), hillKey, QStringLiteral("offline_index"), QString(), requestId);
                    }
                    return;
                }
                (void)QtConcurrent::run([guard, norm, errMsg, requestId]() {
                    const auto fres = ChemicalFormulaParser::resolveStandalone(norm);
                    if (fres.isValid() && !fres.group.molfile.isEmpty()) {
                        const QString mf = fres.group.molfile;
                        const QString title = fres.summaryLabel;
                        emitOnGuiThread(guard, [mf, title, requestId](IndigoService *svc) {
                            emit svc->nameOrFormulaIdentified({}, mf, title, QStringLiteral("formula"), QString(), requestId);
                        });
                        return;
                    }
                    emitOnGuiThread(guard, [errMsg, requestId](IndigoService *svc) {
                        emit svc->nameOrFormulaIdentified({}, QString(), QString(), QString(), errMsg, requestId);
                    });
                });
            };

            if (AppPreferencesService::isStrictOfflineModeActive()) {
                finishWithOfflineFallback(QStringLiteral("Online PubChem formula lookup blocked by Strict Offline Mode."));
                return;
            }
            if (!s->m_nam) s->m_nam = new QNetworkAccessManager(s);

            QNetworkRequest cidReq(NameToStructure::buildPubChemFormulaCidsUrl(hillKey, 12));
            cidReq.setTransferTimeout(6000);
            cidReq.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("QtSketch/1.0"));
            QNetworkReply *cidReply = s->m_nam->get(cidReq);
            s->m_activePubChemReplies.append(QPointer<QNetworkReply>(cidReply));
            QTimer *t1 = new QTimer(cidReply);
            t1->setSingleShot(true);
            QObject::connect(t1, &QTimer::timeout, cidReply, [cidReply]() { cidReply->abort(); });
            t1->start(8000);
            QObject::connect(cidReply, &QNetworkReply::downloadProgress, cidReply, [cidReply](qint64 r, qint64 tot) {
                if (r > kMaxFormulaPubChemBytes || tot > kMaxFormulaPubChemBytes) cidReply->abort();
            });

            QObject::connect(cidReply, &QNetworkReply::finished, s, [guard, cidReply, t1, hillKey, norm, offlineFormulaHits, requestId, finishWithOfflineFallback]() {
                t1->stop();
                cidReply->deleteLater();
                if (!guard) return;
                guard->m_activePubChemReplies.removeAll(QPointer<QNetworkReply>(cidReply));

                if (AppPreferencesService::isStrictOfflineModeActive()) {
                    finishWithOfflineFallback(QStringLiteral("Online PubChem formula lookup cancelled by Strict Offline Mode."));
                    return;
                }
                const int httpStatus = cidReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (cidReply->error() != QNetworkReply::NoError || httpStatus != 200) {
                    finishWithOfflineFallback(QStringLiteral("No compounds found for formula \"%1\".").arg(norm));
                    return;
                }
                const QList<qint64> cids = NameToStructure::extractCidsFromPubChemJson(cidReply->readAll(), 12);
                if (cids.isEmpty()) {
                    finishWithOfflineFallback(QStringLiteral("No compounds found on PubChem for formula \"%1\".").arg(norm));
                    return;
                }

                QNetworkRequest propReq(NameToStructure::buildPubChemCidPropertiesUrl(cids));
                propReq.setTransferTimeout(6000);
                propReq.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("QtSketch/1.0"));
                QNetworkReply *propReply = guard->m_nam->get(propReq);
                guard->m_activePubChemReplies.append(QPointer<QNetworkReply>(propReply));
                QTimer *t2 = new QTimer(propReply);
                t2->setSingleShot(true);
                QObject::connect(t2, &QTimer::timeout, propReply, [propReply]() { propReply->abort(); });
                t2->start(8000);
                QObject::connect(propReply, &QNetworkReply::downloadProgress, propReply, [propReply](qint64 r, qint64 tot) {
                    if (r > kMaxFormulaPubChemBytes || tot > kMaxFormulaPubChemBytes) propReply->abort();
                });

                QObject::connect(propReply, &QNetworkReply::finished, guard, [guard, propReply, t2, hillKey, norm, offlineFormulaHits, requestId, finishWithOfflineFallback]() {
                    t2->stop();
                    propReply->deleteLater();
                    if (!guard) return;
                    guard->m_activePubChemReplies.removeAll(QPointer<QNetworkReply>(propReply));

                    QList<NameToStructure::FormulaCandidate> pubCands;
                    const int st2 = propReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    if (!AppPreferencesService::isStrictOfflineModeActive() &&
                        propReply->error() == QNetworkReply::NoError && st2 == 200) {
                        pubCands = NameToStructure::extractFormulaCandidatesFromPubChemJson(propReply->readAll());
                    }
                    const auto merged = mergeCandidates(offlineFormulaHits, pubCands);
                    if (merged.isEmpty()) {
                        finishWithOfflineFallback(QStringLiteral("Could not identify compounds for formula \"%1\".").arg(norm));
                        return;
                    }
                    const QVariantList vlist = candidatesToVariantList(merged);
                    if (merged.size() == 1) {
                        const auto c = merged.first();
                        (void)QtConcurrent::run([guard, vlist, c, requestId]() {
                            emitSingleCandidateResult(guard, vlist, c, requestId);
                        });
                    } else {
                        emit guard->nameOrFormulaIdentified(vlist, QString(), hillKey, QStringLiteral("pubchem"), QString(), requestId);
                    }
                });
            });
        });
    });
}
