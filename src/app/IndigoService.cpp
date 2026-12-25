#include "IndigoServiceInternal.h"
#include "NameToStructure.h"
#include <QClipboard>
#include <QDebug>
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QtConcurrent>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <vector>
#include "indigo-inchi.h"

IndigoService::IndigoService(QObject *parent) : QObject(parent) {
    m_sessionId = indigoAllocSessionId();
}

IndigoService::~IndigoService() {
    indigoSetSessionId(m_sessionId);
    indigoFreeAllObjects();
    indigoReleaseSessionId(m_sessionId);
}

void IndigoService::layout(const QString &molfile) {
    if (molfile.isEmpty()) {
        emit layoutFinished("", "");
        return;
    }
    
    QPointer<IndigoService> self = this;
    
    (void)QtConcurrent::run([self, molfile]() {
        QString resultMol = molfile;
        QString errorMsg;
        unsigned long long threadSessionId = indigoAllocSessionId();
        
        try {
            indigoSetSessionId(threadSessionId);
            const bool isRxn = isReactionFormat(molfile);
            int mol = isRxn ? loadReactionTolerant(molfile.toUtf8().constData())
                            : loadMoleculeTolerant(molfile.toUtf8().constData());
            if (mol >= 0) {
                const QPointF oldCenter = indigoCentroid(mol, isRxn);
                if (indigoLayout(mol) >= 0) {
                    const QPointF newCenter = indigoCentroid(mol, isRxn);
                    indigoShiftAll(mol, isRxn, oldCenter.x() - newCenter.x(), oldCenter.y() - newCenter.y());
                    const char* result = isRxn ? indigoRxnfile(mol) : indigoMolfile(mol);
                    if (result) {
                        resultMol = QString::fromUtf8(result);
                    } else {
                        resultMol = "";
                        errorMsg = QString::fromUtf8(indigoGetLastError());
                    }
                } else {
                    qWarning() << "Indigo: Layout failed:" << indigoGetLastError();
                    resultMol = "";
                    errorMsg = QString("Layout failed: %1").arg(indigoGetLastError());
                }
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: Failed to load molecule for layout:" << indigoGetLastError();
                resultMol = "";
                errorMsg = QString("Failed to load molecule for layout: %1").arg(indigoGetLastError());
            }
        } catch (const std::exception& e) {
            qWarning() << "Indigo C++ Exception in layout:" << e.what();
            resultMol = "";
            errorMsg = QString::fromUtf8(e.what());
        } catch (...) {
            qWarning() << "Indigo C++ Unknown Exception in layout";
            resultMol = "";
            errorMsg = "Unknown exception in layout";
        }
        
        indigoReleaseSessionId(threadSessionId);
        
        emitOnGuiThread(self, [resultMol, errorMsg](IndigoService *s) { emit s->layoutFinished(resultMol, errorMsg); });
    });
}

void IndigoService::clean2d(const QString &molfile, const QVariantList &atomIndices) {
    if (molfile.isEmpty()) {
        emit clean2dFinished("");
        return;
    }

    QPointer<IndigoService> self = this;

    (void)QtConcurrent::run([self, molfile, atomIndices]() {
        QString resultMol;  // empty on failure so the UI reports it
        unsigned long long threadSessionId = indigoAllocSessionId();

        try {
            indigoSetSessionId(threadSessionId);
            const bool isRxn = isReactionFormat(molfile);
            int mol = isRxn ? loadReactionTolerant(molfile.toUtf8().constData())
                            : loadMoleculeTolerant(molfile.toUtf8().constData());
            if (mol >= 0) {
                bool handled = false;
                if (!isRxn && !atomIndices.isEmpty()) {
                    const int totalAtoms = indigoCountAtoms(mol);
                    std::vector<int> subset;
                    subset.reserve(atomIndices.size());
                    for (const QVariant &v : atomIndices) {
                        bool ok = false;
                        const int idx = v.toInt(&ok);
                        if (ok && idx >= 0 && idx < totalAtoms) subset.push_back(idx);
                    }
                    std::sort(subset.begin(), subset.end());
                    subset.erase(std::unique(subset.begin(), subset.end()), subset.end());

                    if (subset.empty()) {
                        const char *result = indigoMolfile(mol);
                        if (result) resultMol = QString::fromUtf8(result);
                        handled = true;
                    } else if (static_cast<int>(subset.size()) < totalAtoms) {
                        int sub = indigoGetSubmolecule(mol, static_cast<int>(subset.size()), subset.data());
                        if (sub >= 0) {
                            const bool cleanOk = (indigoClean2d(sub) >= 0);
                            indigoFree(sub);
                            if (cleanOk) {
                                // Skip centroid shift so fixed atoms do not move.
                                const char *result = indigoMolfile(mol);
                                if (result) resultMol = QString::fromUtf8(result);
                            } else {
                                qWarning() << "Indigo: Clean2D (subset) failed:" << indigoGetLastError();
                            }
                        } else {
                            qWarning() << "Indigo: indigoGetSubmolecule failed:" << indigoGetLastError();
                        }
                        handled = true;
                    }
                }
                if (!handled) {
                    const QPointF oldCenter = indigoCentroid(mol, isRxn);
                    if (indigoClean2d(mol) >= 0) {
                        const QPointF newCenter = indigoCentroid(mol, isRxn);
                        indigoShiftAll(mol, isRxn, oldCenter.x() - newCenter.x(), oldCenter.y() - newCenter.y());
                        const char *result = isRxn ? indigoRxnfile(mol) : indigoMolfile(mol);
                        if (result) {
                            resultMol = QString::fromUtf8(result);
                        }
                    } else {
                        qWarning() << "Indigo: Clean2D failed:" << indigoGetLastError();
                    }
                }
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: Failed to load molecule for clean2d:" << indigoGetLastError();
            }
        } catch (const std::exception &e) {
            qWarning() << "Indigo C++ Exception in clean2d:" << e.what();
        } catch (...) {
            qWarning() << "Indigo C++ Unknown Exception in clean2d";
        }

        indigoReleaseSessionId(threadSessionId);

        emitOnGuiThread(self, [resultMol](IndigoService *s) { emit s->clean2dFinished(resultMol); });
    });
}

void IndigoService::aromatize(const QString &molfile) {
    if (molfile.isEmpty()) {
        emit aromatizeFinished("");
        return;
    }

    QPointer<IndigoService> self = this;

    (void)QtConcurrent::run([self, molfile]() {
        QString resultMol;  // empty on failure so the UI reports it
        unsigned long long threadSessionId = indigoAllocSessionId();

        try {
            indigoSetSessionId(threadSessionId);
            const bool isRxn = isReactionFormat(molfile);
            int mol = isRxn ? loadReactionTolerant(molfile.toUtf8().constData())
                            : loadMoleculeTolerant(molfile.toUtf8().constData());
            if (mol >= 0) {
                int ret = indigoAromatize(mol);
                if (ret < 0) {
                    qWarning() << "Indigo: Aromatize failed:" << indigoGetLastError();
                } else {
                    const char* result = isRxn ? indigoRxnfile(mol) : indigoMolfile(mol);
                    if (result) resultMol = QString::fromUtf8(result);
                }
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: Failed to load molecule for aromatize:" << indigoGetLastError();
            }
        } catch (const std::exception& e) {
            qWarning() << "Indigo C++ exception in aromatize:" << e.what();
        } catch (...) {
            qWarning() << "Indigo unknown C++ exception in aromatize";
        }

        indigoReleaseSessionId(threadSessionId);

        emitOnGuiThread(self, [resultMol](IndigoService *s) { emit s->aromatizeFinished(resultMol); });
    });
}

void IndigoService::smiles(const QString &molfile) {
    if (molfile.isEmpty()) {
        emit smilesFinished("");
        return;
    }

    QPointer<IndigoService> self = this;

    (void)QtConcurrent::run([self, molfile]() {
        QString result;
        unsigned long long threadSessionId = indigoAllocSessionId();

        try {
            indigoSetSessionId(threadSessionId);
            const QString clean = isReactionFormat(molfile) ? molfile : sanitizeMolfileForAnalysis(molfile);
            int mol = isReactionFormat(clean) ? loadReactionTolerant(clean.toUtf8().constData())
                                              : loadMoleculeTolerant(clean.toUtf8().constData());
            if (mol >= 0) {
                // indigoSmiles produces reaction SMILES ("reactants>>products") natively
                // when given a reaction handle — no output-format switch needed here.
                const char* s = indigoSmiles(mol);
                result = s ? QString::fromUtf8(s) : "";
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: Failed to load molecule for SMILES:" << indigoGetLastError();
            }
        } catch (const std::exception& e) {
            qWarning() << "Indigo C++ exception in smiles:" << e.what();
        } catch (...) {
            qWarning() << "Indigo unknown C++ exception in smiles";
        }

        indigoReleaseSessionId(threadSessionId);

        emitOnGuiThread(self, [result](IndigoService *s) { emit s->smilesFinished(result); });
    });
}

void IndigoService::dearomatize(const QString &molfile) {
    if (molfile.isEmpty()) { emit dearomatizeFinished(""); return; }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result;  // empty on failure so the UI reports it
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            const bool isRxn = isReactionFormat(molfile);
            int mol = isRxn ? loadReactionTolerant(molfile.toUtf8().constData())
                            : loadMoleculeTolerant(molfile.toUtf8().constData());
            if (mol >= 0) {
                if (indigoDearomatize(mol) < 0) {
                    qWarning() << "Indigo: dearomatize failed:" << indigoGetLastError();
                } else {
                    const char* mf = isRxn ? indigoRxnfile(mol) : indigoMolfile(mol);
                    if (mf) result = QString::fromUtf8(mf);
                }
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: dearomatize load failed:" << indigoGetLastError();
            }
        } catch (...) {}
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result](IndigoService *s) { emit s->dearomatizeFinished(result); });
    });
}

void IndigoService::unfoldHydrogens(const QString &molfile) {
    if (molfile.isEmpty()) { emit unfoldHydrogensFinished(""); return; }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result;  // empty on failure so the UI reports it
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            const bool isRxn = isReactionFormat(molfile);
            int mol = isRxn ? loadReactionTolerant(molfile.toUtf8().constData())
                            : loadMoleculeTolerant(molfile.toUtf8().constData());
            if (mol >= 0) {
                if (indigoUnfoldHydrogens(mol) < 0) {
                    qWarning() << "Indigo: unfoldHydrogens failed:" << indigoGetLastError();
                } else {
                    const char* mf = isRxn ? indigoRxnfile(mol) : indigoMolfile(mol);
                    if (mf) result = QString::fromUtf8(mf);
                }
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: unfoldHydrogens load failed:" << indigoGetLastError();
            }
        } catch (...) {}
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result](IndigoService *s) { emit s->unfoldHydrogensFinished(result); });
    });
}

void IndigoService::foldHydrogens(const QString &molfile) {
    if (molfile.isEmpty()) { emit foldHydrogensFinished(""); return; }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result;  // empty on failure so the UI reports it
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            const bool isRxn = isReactionFormat(molfile);
            int mol = isRxn ? loadReactionTolerant(molfile.toUtf8().constData())
                            : loadMoleculeTolerant(molfile.toUtf8().constData());
            if (mol >= 0) {
                if (indigoFoldHydrogens(mol) < 0) {
                    qWarning() << "Indigo: foldHydrogens failed:" << indigoGetLastError();
                } else {
                    const char* mf = isRxn ? indigoRxnfile(mol) : indigoMolfile(mol);
                    if (mf) result = QString::fromUtf8(mf);
                }
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: foldHydrogens load failed:" << indigoGetLastError();
            }
        } catch (...) {}
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result](IndigoService *s) { emit s->foldHydrogensFinished(result); });
    });
}

void IndigoService::canonicalSmiles(const QString &molfile) {
    if (molfile.isEmpty()) { emit canonicalSmilesFinished(""); return; }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result;
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            const QString clean = isReactionFormat(molfile) ? molfile : sanitizeMolfileForAnalysis(molfile);
            int mol = isReactionFormat(clean) ? loadReactionTolerant(clean.toUtf8().constData())
                                              : loadMoleculeTolerant(clean.toUtf8().constData());
            if (mol >= 0) {
                // Reaction-aware, same as indigoSmiles above.
                const char* smi = indigoCanonicalSmiles(mol);
                if (smi) result = QString::fromUtf8(smi);
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: canonicalSmiles load failed:" << indigoGetLastError();
            }
        } catch (...) {}
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result](IndigoService *s) { emit s->canonicalSmilesFinished(result); });
    });
}

void IndigoService::inchi(const QString &molfile) {
    // InChI has no reaction form (unlike SMILES's native "reactants>>products"),
    // so reactions are guarded out the same way checkStructure guards them below.
    if (molfile.isEmpty() || isReactionFormat(molfile)) { emit inchiFinished(""); return; }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result;
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        indigoInchiInit(sid);
        try {
            const QString clean = sanitizeMolfileForAnalysis(molfile);
            int mol = loadMoleculeTolerant(clean.toUtf8().constData());
            if (mol >= 0) {
                const char* inchiStr = indigoInchiGetInchi(mol);
                if (inchiStr) result = QString::fromUtf8(inchiStr);
                else qWarning() << "Indigo: InChI generation failed:" << indigoInchiGetWarning();
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: Failed to load molecule for InChI:" << indigoGetLastError();
            }
        } catch (const std::exception& e) {
            qWarning() << "Indigo C++ exception in inchi:" << e.what();
        } catch (...) {
            qWarning() << "Indigo unknown C++ exception in inchi";
        }
        indigoInchiDispose(sid);
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result](IndigoService *s) { emit s->inchiFinished(result); });
    });
}

void IndigoService::inchiKey(const QString &molfile) {
    // InChIKey is a hash of the InChI string, not of the molecule directly --
    // computes the InChI first, then keys it, in one round trip.
    if (molfile.isEmpty() || isReactionFormat(molfile)) { emit inchiKeyFinished(""); return; }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result;
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        indigoInchiInit(sid);
        try {
            const QString clean = sanitizeMolfileForAnalysis(molfile);
            int mol = loadMoleculeTolerant(clean.toUtf8().constData());
            if (mol >= 0) {
                const char* inchiStr = indigoInchiGetInchi(mol);
                // Must copy before the next Indigo call: indigoInchiGetInchi's
                // return value points into a buffer indigoInchiGetInchiKey
                // itself reuses/overwrites, so passing the raw pointer straight
                // through as its argument reads already-clobbered memory and
                // silently returns null (confirmed via a standalone repro).
                QString inchiCopy = inchiStr ? QString::fromUtf8(inchiStr) : QString();
                if (!inchiCopy.isEmpty()) {
                    const char* key = indigoInchiGetInchiKey(inchiCopy.toUtf8().constData());
                    if (key) result = QString::fromUtf8(key);
                    else qWarning() << "Indigo: InChIKey generation failed:" << indigoInchiGetWarning();
                } else {
                    qWarning() << "Indigo: InChI generation (for key) failed:" << indigoInchiGetWarning();
                }
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: Failed to load molecule for InChIKey:" << indigoGetLastError();
            }
        } catch (const std::exception& e) {
            qWarning() << "Indigo C++ exception in inchiKey:" << e.what();
        } catch (...) {
            qWarning() << "Indigo unknown C++ exception in inchiKey";
        }
        indigoInchiDispose(sid);
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result](IndigoService *s) { emit s->inchiKeyFinished(result); });
    });
}

void IndigoService::hash(const QString &molfile) {
    if (molfile.isEmpty()) { emit hashFinished(""); return; }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result;
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            bool isRxn = isReactionFormat(molfile);
            const QString clean = isRxn ? molfile : sanitizeMolfileForAnalysis(molfile);
            int obj = isRxn ? loadReactionTolerant(clean.toUtf8().constData())
                            : loadMoleculeTolerant(clean.toUtf8().constData());
            if (obj >= 0) {
                int64_t h = indigoHash(obj);
                // Negative means Indigo failed; do not show it as a hash.
                if (h >= 0) result = QString::number(h);
                else qWarning() << "Indigo: hash failed:" << indigoGetLastError();
                indigoFree(obj);
            } else {
                qWarning() << "Indigo: hash load failed:" << indigoGetLastError();
            }
        } catch (...) {}
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result](IndigoService *s) { emit s->hashFinished(result); });
    });
}

void IndigoService::similarity(const QString &molfile, const QString &refSmiles) {
    if (molfile.isEmpty() || refSmiles.isEmpty() || isReactionFormat(molfile)) {
        emit similarityFinished("");
        return;
    }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile, refSmiles]() {
        QString result;
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            const QString clean = sanitizeMolfileForAnalysis(molfile);
            int mol = loadMoleculeTolerant(clean.toUtf8().constData());
            int ref = loadMoleculeTolerant(refSmiles.toUtf8().constData());
            if (mol >= 0 && ref >= 0) {
                // Both structures must be aromatized before comparing - the similarity
                // fingerprint is sensitive to Kekule-vs-aromatic bond representation, and the
                // two sides here almost never agree on that by default: the canvas structure
                // arrives via a molfile (drawn bonds, typically Kekule), while a user-pasted
                // reference SMILES is very commonly aromatic notation (e.g. "c1ccccc1" from
                // PubChem/ChemDraw). Verified empirically: without this, comparing benzene
                // against itself (aromatic reference) scored 0.0769, not ~1.0; with it, 1.0000.
                if (indigoAromatize(mol) < 0) qWarning() << "Indigo: similarity aromatize(mol) failed:" << indigoGetLastError();
                if (indigoAromatize(ref) < 0) qWarning() << "Indigo: similarity aromatize(ref) failed:" << indigoGetLastError();
                float sim = indigoSimilarity(mol, ref, "tanimoto");
                // Negative means Indigo failed; do not show it as a score.
                if (sim >= 0) result = QString::number(sim, 'f', 4);
                else qWarning() << "Indigo: similarity failed:" << indigoGetLastError();
            } else {
                qWarning() << "Indigo: similarity load failed:" << indigoGetLastError();
            }
            if (mol >= 0) indigoFree(mol);
            if (ref >= 0) indigoFree(ref);
        } catch (...) {}
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result](IndigoService *s) { emit s->similarityFinished(result); });
    });
}

void IndigoService::massComposition(const QString &molfile) {
    if (molfile.isEmpty() || isReactionFormat(molfile)) { emit massCompositionFinished(""); return; }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result;
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            int mol = loadMoleculeTolerant(sanitizeMolfileForAnalysis(molfile).toUtf8().constData());
            if (mol >= 0) {
                const char* mc = indigoMassComposition(mol);
                if (mc) result = QString::fromUtf8(mc);
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: massComposition load failed:" << indigoGetLastError();
            }
        } catch (...) {}
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result](IndigoService *s) { emit s->massCompositionFinished(result); });
    });
}

void IndigoService::pkaValues(const QString &molfile) {
    if (molfile.isEmpty() || isReactionFormat(molfile)) { emit pkaValuesFinished(""); return; }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result;
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            int mol = loadMoleculeTolerant(sanitizeMolfileForAnalysis(molfile).toUtf8().constData());
            if (mol >= 0) {
                if (hasIonisableGroup(mol)) {
                    const char* pv = indigoPkaValues(mol);
                    if (pv) result = QString::fromUtf8(pv);
                }
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: pkaValues load failed:" << indigoGetLastError();
            }
        } catch (...) {}
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result](IndigoService *s) { emit s->pkaValuesFinished(result); });
    });
}

void IndigoService::autoMapReaction(const QString &molfile) {
    if (molfile.isEmpty()) { emit reactionMappingFinished("", "No structure to map."); return; }
    if (!isReactionFormat(molfile)) {
        emit reactionMappingFinished("", "Atom mapping is for reactions only - the active document is a plain molecule.");
        return;
    }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result, error;
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            int rx = loadReactionTolerant(molfile.toUtf8().constData());
            if (rx >= 0) {
                if (indigoAutomap(rx, "discard") >= 0) {
                    const char* rf = indigoRxnfile(rx);
                    if (rf) result = QString::fromUtf8(rf);
                    else error = QString::fromUtf8(indigoGetLastError());
                } else {
                    error = QString("Auto-mapping failed: %1").arg(indigoGetLastError());
                }
                indigoFree(rx);
            } else {
                error = QString("Failed to load reaction: %1").arg(indigoGetLastError());
            }
        } catch (const std::exception &e) {
            error = QString::fromUtf8(e.what());
        } catch (...) {
            error = "Unknown exception during atom mapping.";
        }
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result, error](IndigoService *s) { emit s->reactionMappingFinished(result, error); });
    });
}

void IndigoService::clearReactionMapping(const QString &molfile) {
    if (molfile.isEmpty()) { emit reactionMappingFinished("", "No structure to clear mapping from."); return; }
    if (!isReactionFormat(molfile)) {
        emit reactionMappingFinished("", "Atom mapping is for reactions only - the active document is a plain molecule.");
        return;
    }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result, error;
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            int rx = loadReactionTolerant(molfile.toUtf8().constData());
            if (rx >= 0) {
                if (indigoClearAAM(rx) >= 0) {
                    const char* rf = indigoRxnfile(rx);
                    if (rf) result = QString::fromUtf8(rf);
                    else error = QString::fromUtf8(indigoGetLastError());
                } else {
                    error = QString("Clear mapping failed: %1").arg(indigoGetLastError());
                }
                indigoFree(rx);
            } else {
                error = QString("Failed to load reaction: %1").arg(indigoGetLastError());
            }
        } catch (const std::exception &e) {
            error = QString::fromUtf8(e.what());
        } catch (...) {
            error = "Unknown exception clearing atom mapping.";
        }
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result, error](IndigoService *s) { emit s->reactionMappingFinished(result, error); });
    });
}

void IndigoService::correctReactingCenters(const QString &molfile) {
    if (molfile.isEmpty()) { emit reactionMappingFinished("", "No structure to analyze."); return; }
    if (!isReactionFormat(molfile)) {
        emit reactionMappingFinished("", "Reacting centers are for reactions only - the active document is a plain molecule.");
        return;
    }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result, error;
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            int rx = loadReactionTolerant(molfile.toUtf8().constData());
            if (rx >= 0) {
                if (indigoCorrectReactingCenters(rx) >= 0) {
                    const char* rf = indigoRxnfile(rx);
                    if (rf) result = QString::fromUtf8(rf);
                    else error = QString::fromUtf8(indigoGetLastError());
                } else {
                    error = QString("Reacting-center correction failed: %1").arg(indigoGetLastError());
                }
                indigoFree(rx);
            } else {
                error = QString("Failed to load reaction: %1").arg(indigoGetLastError());
            }
        } catch (const std::exception &e) {
            error = QString::fromUtf8(e.what());
        } catch (...) {
            error = "Unknown exception during reacting-center correction.";
        }
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result, error](IndigoService *s) { emit s->reactionMappingFinished(result, error); });
    });
}

void IndigoService::normalize(const QString &molfile) {
    if (molfile.isEmpty()) { emit normalizeFinished(""); return; }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result;  // empty on failure so the UI reports it
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            const bool isRxn = isReactionFormat(molfile);
            int mol = isRxn ? loadReactionTolerant(molfile.toUtf8().constData())
                            : loadMoleculeTolerant(molfile.toUtf8().constData());
            if (mol >= 0) {
                if (indigoNormalize(mol, "") < 0) {
                    qWarning() << "Indigo: normalize failed:" << indigoGetLastError();
                } else {
                    const char* mf = isRxn ? indigoRxnfile(mol) : indigoMolfile(mol);
                    if (mf) result = QString::fromUtf8(mf);
                }
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: normalize load failed:" << indigoGetLastError();
            }
        } catch (...) {}
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result](IndigoService *s) { emit s->normalizeFinished(result); });
    });
}

void IndigoService::standardize(const QString &molfile) {
    if (molfile.isEmpty()) { emit standardizeFinished(""); return; }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        QString result;  // empty on failure so the UI reports it
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            const bool isRxn = isReactionFormat(molfile);
            int mol = isRxn ? loadReactionTolerant(molfile.toUtf8().constData())
                            : loadMoleculeTolerant(molfile.toUtf8().constData());
            if (mol >= 0) {
                if (indigoStandardize(mol) < 0) {
                    qWarning() << "Indigo: standardize failed:" << indigoGetLastError();
                } else {
                    const char* mf = isRxn ? indigoRxnfile(mol) : indigoMolfile(mol);
                    if (mf) result = QString::fromUtf8(mf);
                }
                indigoFree(mol);
            } else {
                qWarning() << "Indigo: standardize load failed:" << indigoGetLastError();
            }
        } catch (...) {}
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result](IndigoService *s) { emit s->standardizeFinished(result); });
    });
}

void IndigoService::ionizeAtPh(const QString &molfile, double pH) {
    if (molfile.isEmpty()) { emit ionizeFinished("", "No structure to ionize."); return; }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile, pH]() {
        QString result, error;
        unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            const bool isRxn = isReactionFormat(molfile);
            int obj = isRxn ? loadReactionTolerant(molfile.toUtf8().constData())
                            : loadMoleculeTolerant(molfile.toUtf8().constData());
            if (obj >= 0) {
                if (indigoIonize(obj, static_cast<float>(pH), 1.0f) >= 0) {
                    const char* out = isRxn ? indigoRxnfile(obj) : indigoMolfile(obj);
                    if (out) result = QString::fromUtf8(out);
                    else error = QString::fromUtf8(indigoGetLastError());
                } else {
                    error = QString("Ionization failed: %1").arg(indigoGetLastError());
                }
                indigoFree(obj);
            } else {
                error = QString("Failed to load structure: %1").arg(indigoGetLastError());
            }
        } catch (const std::exception &e) {
            error = QString::fromUtf8(e.what());
        } catch (...) {
            error = "Unknown exception during ionization.";
        }
        indigoReleaseSessionId(sid);
        emitOnGuiThread(self, [result, error](IndigoService *s) { emit s->ionizeFinished(result, error); });
    });
}

namespace {

struct TautomerEntry {
    QString molfile;
    QString canonSmiles;
    int absChargeSum = 0;
    int stabilityScore = 0;
};

struct TautomerEnumResult {
    QList<TautomerEntry> entries;
    QString note;
    QString error;
};

double tautomerMedianBondLength(int mol) {
    std::vector<double> lengths;
    int bIter = indigoIterateBonds(mol);
    if (bIter < 0) return 1.5;
    int b;
    while ((b = indigoNext(bIter)) > 0) {
        int s = indigoSource(b);
        int d = indigoDestination(b);
        if (s >= 0 && d >= 0) {
            // indigoXYZ returns a single shared static float[3] buffer: copy s before reading d.
            if (float* ps = indigoXYZ(s)) {
                const double x1 = ps[0], y1 = ps[1];
                if (float* pd = indigoXYZ(d)) {
                    const double len = std::hypot(double(pd[0]) - x1, double(pd[1]) - y1);
                    if (len > 1e-4 && std::isfinite(len)) lengths.push_back(len);
                }
            }
        }
        if (s >= 0) indigoFree(s);
        if (d >= 0) indigoFree(d);
        indigoFree(b);
    }
    indigoFree(bIter);
    if (lengths.empty()) return 1.5;
    std::sort(lengths.begin(), lengths.end());
    const size_t n = lengths.size();
    return (n % 2 == 1) ? lengths[n / 2] : 0.5 * (lengths[n / 2 - 1] + lengths[n / 2]);
}

void rescaleMoleculeAroundOrigin(int mol, double scaleFactor) {
    if (scaleFactor <= 1e-4 || !std::isfinite(scaleFactor) || std::abs(scaleFactor - 1.0) < 1e-3) return;
    int aIter = indigoIterateAtoms(mol);
    if (aIter < 0) return;
    int a;
    while ((a = indigoNext(aIter)) > 0) {
        float* xyz = indigoXYZ(a);
        if (xyz) {
            indigoSetXYZ(a, static_cast<float>(xyz[0] * scaleFactor),
                            static_cast<float>(xyz[1] * scaleFactor),
                            xyz[2]);
        }
        indigoFree(a);
    }
    indigoFree(aIter);
}

TautomerEnumResult runTautomerEnumeration(const QString& molfile) {
    TautomerEnumResult out;
    if (molfile.trimmed().isEmpty()) {
        out.error = QStringLiteral("No structure to analyze.");
        return out;
    }
    if (isReactionFormat(molfile)) {
        out.error = QStringLiteral("Tautomer operations require a molecule structure (select one structure if working on a reaction canvas).");
        return out;
    }
    unsigned long long sid = indigoAllocSessionId();
    indigoSetSessionId(sid);
    try {
        int src = loadMoleculeTolerant(molfile.toUtf8().constData());
        if (src < 0) {
            out.error = QStringLiteral("Failed to load structure: %1").arg(QString::fromUtf8(indigoGetLastError()));
            indigoReleaseSessionId(sid);
            return out;
        }
        if (indigoCountAtoms(src) <= 0) {
            indigoFree(src);
            out.error = QStringLiteral("No atoms in structure.");
            indigoReleaseSessionId(sid);
            return out;
        }
        const QPointF oldCenter = indigoCentroid(src, false);
        const double targetBL = tautomerMedianBondLength(src);

        int work = indigoClone(src);
        indigoFree(src);
        if (work < 0) {
            out.error = QString::fromUtf8(indigoGetLastError());
            indigoReleaseSessionId(sid);
            return out;
        }
        // indigoIterateTautomers fails on aromatic heterocycles unless dearomatized first.
        indigoDearomatize(work);

        QList<int> candidates;
        candidates.append(indigoClone(work));

        // RSMARTS covers keto-enol and heterocyclic prototropic shifts; INCHI omits simple keto-enol.
        int iter = indigoIterateTautomers(work, "RSMARTS");
        if (iter < 0) iter = indigoIterateTautomers(work, "INCHI");
        if (iter >= 0) {
            int rawCount = 0;
            int item;
            while ((item = indigoNext(iter)) > 0) {
                if (rawCount < 512) {
                    const int copy = indigoClone(item);
                    if (copy >= 0) candidates.append(copy);
                }
                indigoFree(item);
                ++rawCount;
                if (rawCount >= 512) break;
            }
            indigoFree(iter);
        }
        indigoFree(work);

        QSet<QString> seenSmiles;
        bool truncated = false;
        for (int cand : candidates) {
            if (cand < 0) continue;
            if (out.entries.size() >= IndigoService::kMaxEnumeratedTautomers) {
                truncated = true;
                indigoFree(cand);
                continue;
            }
            const char* badVal = indigoCheckBadValence(cand);
            if (badVal && badVal[0] != '\0') {
                indigoFree(cand);
                continue;
            }
            int arom = indigoClone(cand);
            if (arom < 0) {
                indigoFree(cand);
                continue;
            }
            indigoAromatize(arom);
            const char* cs = indigoCanonicalSmiles(arom);
            const QString canon = cs ? QString::fromUtf8(cs) : QString();
            if (canon.isEmpty() || seenSmiles.contains(canon)) {
                indigoFree(arom);
                indigoFree(cand);
                continue;
            }
            seenSmiles.insert(canon);

            int absChargeSum = 0;
            {
                int aIter = indigoIterateAtoms(cand);
                if (aIter >= 0) {
                    int a;
                    while ((a = indigoNext(aIter)) > 0) {
                        int ch = 0;
                        if (indigoGetCharge(a, &ch) == 1) absChargeSum += std::abs(ch);
                        indigoFree(a);
                    }
                    indigoFree(aIter);
                }
            }
            int aromBonds = 0;
            {
                int bIter = indigoIterateBonds(arom);
                if (bIter >= 0) {
                    int b;
                    while ((b = indigoNext(bIter)) > 0) {
                        if (indigoBondOrder(b) == 4) ++aromBonds;
                        indigoFree(b);
                    }
                    indigoFree(bIter);
                }
            }
            int oxoBonds = 0;
            {
                int bIter = indigoIterateBonds(cand);
                if (bIter >= 0) {
                    int b;
                    while ((b = indigoNext(bIter)) > 0) {
                        if (indigoBondOrder(b) == 2) {
                            int s = indigoSource(b);
                            int d = indigoDestination(b);
                            const int zs = (s >= 0) ? indigoAtomicNumber(s) : 0;
                            const int zd = (d >= 0) ? indigoAtomicNumber(d) : 0;
                            if ((zs == 6 && zd == 8) || (zs == 8 && zd == 6)) ++oxoBonds;
                            if (s >= 0) indigoFree(s);
                            if (d >= 0) indigoFree(d);
                        }
                        indigoFree(b);
                    }
                    indigoFree(bIter);
                }
            }
            indigoFree(arom);

            if (indigoLayout(cand) >= 0) {
                const double laidBL = tautomerMedianBondLength(cand);
                if (laidBL > 1e-3 && targetBL > 1e-3) {
                    rescaleMoleculeAroundOrigin(cand, targetBL / laidBL);
                }
                const QPointF newCenter = indigoCentroid(cand, false);
                indigoShiftAll(cand, false, oldCenter.x() - newCenter.x(), oldCenter.y() - newCenter.y());
            }
            const char* mf = indigoMolfile(cand);
            if (mf && mf[0] != '\0') {
                TautomerEntry entry;
                entry.molfile = QString::fromUtf8(mf);
                entry.canonSmiles = canon;
                entry.absChargeSum = absChargeSum;
                entry.stabilityScore = 2 * aromBonds + 3 * oxoBonds;
                out.entries.append(entry);
            }
            indigoFree(cand);
        }

        if (out.entries.isEmpty()) {
            out.error = QStringLiteral("No valid tautomers could be generated.");
        } else {
            std::sort(out.entries.begin(), out.entries.end(), [](const TautomerEntry& a, const TautomerEntry& b) {
                if (a.absChargeSum != b.absChargeSum) return a.absChargeSum < b.absChargeSum;
                if (a.stabilityScore != b.stabilityScore) return a.stabilityScore > b.stabilityScore;
                return a.canonSmiles < b.canonSmiles;
            });
            if (truncated) {
                out.note = QStringLiteral("Showing first %1 distinct tautomers.").arg(IndigoService::kMaxEnumeratedTautomers);
            }
        }
    } catch (const std::exception& e) {
        out.error = QString::fromUtf8(e.what());
    } catch (...) {
        out.error = QStringLiteral("Unknown exception during tautomer enumeration.");
    }
    indigoReleaseSessionId(sid);
    return out;
}

} // namespace

void IndigoService::enumerateTautomers(const QString &molfile) {
    if (molfile.trimmed().isEmpty()) {
        emit tautomersReady(0, QString(), QStringLiteral("No structure to analyze."));
        return;
    }
    if (isReactionFormat(molfile)) {
        emit tautomersReady(0, QString(), QStringLiteral("Tautomer operations require a molecule structure (select one structure if working on a reaction canvas)."));
        return;
    }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        const TautomerEnumResult res = runTautomerEnumeration(molfile);
        SdfBatch::Records records;
        for (int i = 0; i < res.entries.size(); ++i) {
            SdfBatch::BatchRecord rec;
            rec.molfileText = res.entries[i].molfile;
            rec.label = (i == 0)
                ? QStringLiteral("Tautomer 1 (canonical)")
                : QStringLiteral("Tautomer %1").arg(i + 1);
            rec.props.append({QStringLiteral("SMILES"), res.entries[i].canonSmiles});
            records.append(rec);
        }
        const QString note = res.note;
        const QString err = res.error;
        emitOnGuiThread(self, [records, note, err](IndigoService* s) {
            s->m_parsedBatch = records;
            emit s->tautomersReady(records.size(), note, err);
        });
    });
}

void IndigoService::canonicalTautomer(const QString &molfile) {
    if (molfile.trimmed().isEmpty()) {
        emit canonicalTautomerFinished(QString(), QStringLiteral("No structure to analyze."));
        return;
    }
    if (isReactionFormat(molfile)) {
        emit canonicalTautomerFinished(QString(), QStringLiteral("Tautomer operations require a molecule structure (select one structure if working on a reaction canvas)."));
        return;
    }
    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, molfile]() {
        const TautomerEnumResult res = runTautomerEnumeration(molfile);
        const QString best = res.entries.isEmpty() ? QString() : res.entries.first().molfile;
        const QString err = res.entries.isEmpty() ? res.error : QString();
        emitOnGuiThread(self, [best, err](IndigoService* s) {
            emit s->canonicalTautomerFinished(best, err);
        });
    });
}

void IndigoService::copyToClipboard(const QString &text) {
    QGuiApplication::clipboard()->setText(text);
}

namespace {

QString layoutMolHandleToMolfile(int mol, const QString &title) {
    if (mol < 0 || indigoCountAtoms(mol) <= 0) return QString();
    if (indigoLayout(mol) < 0) return QString();
    if (!title.isEmpty()) {
        indigoSetName(mol, title.toUtf8().constData());
    }
    const char *mf = indigoMolfile(mol);
    return mf ? QString::fromUtf8(mf) : QString();
}

QString layoutSmilesToMolfile(const QString &smiles, const QString &title, QString *outError) {
    QString out;
    const unsigned long long sid = indigoAllocSessionId();
    indigoSetSessionId(sid);
    try {
        const QByteArray smiBytes = smiles.toUtf8();
        const int mol = loadMoleculeTolerant(smiBytes.constData());
        if (mol >= 0) {
            out = layoutMolHandleToMolfile(mol, title);
            if (out.isEmpty() && outError) {
                *outError = QString::fromUtf8(indigoGetLastError());
            }
            indigoFree(mol);
        } else if (outError) {
            *outError = QString::fromUtf8(indigoGetLastError());
        }
    } catch (const std::exception &e) {
        if (outError) *outError = QString::fromUtf8(e.what());
    } catch (...) {
        if (outError) *outError = QStringLiteral("Unknown exception laying out structure.");
    }
    indigoReleaseSessionId(sid);
    return out;
}

} // namespace

void IndigoService::resolveNameToStructure(const QString &name, bool allowOnlinePubChem) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        emit nameToStructureFinished(QString(), QString(), QStringLiteral("Enter a chemical name to resolve."));
        return;
    }

    QPointer<IndigoService> self = this;
    (void)QtConcurrent::run([self, trimmed, allowOnlinePubChem]() {
        QString molfile;
        QString source;
        QString error;

        // Tier 1: Bundled offline dictionary
        const QString dictSmiles = NameToStructure::lookupOfflineSmiles(trimmed);
        if (!dictSmiles.isEmpty()) {
            molfile = layoutSmilesToMolfile(dictSmiles, trimmed, &error);
            if (!molfile.isEmpty()) {
                source = QStringLiteral("dictionary");
                emitOnGuiThread(self, [molfile, source](IndigoService *s) {
                    emit s->nameToStructureFinished(molfile, source, QString());
                });
                return;
            }
            error.clear();
        }

        // Tier 2: Bundled Indigo name parser
        const unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        try {
            const QByteArray nameBytes = trimmed.toUtf8();
            const int m = indigoNameToStructure(nameBytes.constData(), nullptr);
            if (m >= 0) {
                if (indigoCountAtoms(m) > 0) {
                    molfile = layoutMolHandleToMolfile(m, trimmed);
                    if (!molfile.isEmpty()) source = QStringLiteral("indigo");
                }
                indigoFree(m);
            }
        } catch (const std::exception &e) {
            qWarning() << "Indigo: indigoNameToStructure exception:" << e.what();
        } catch (...) {
            qWarning() << "Indigo: indigoNameToStructure unknown exception";
        }
        indigoReleaseSessionId(sid);

        if (!molfile.isEmpty()) {
            emitOnGuiThread(self, [molfile, source](IndigoService *s) {
                emit s->nameToStructureFinished(molfile, source, QString());
            });
            return;
        }

        if (!allowOnlinePubChem) {
            const QString msg = QStringLiteral(
                "Could not resolve \"%1\" offline (checked bundled dictionary and Indigo name parser). "
                "Enable \"Allow online PubChem lookup\" or use Load from SMILES / InChI.").arg(trimmed);
            emitOnGuiThread(self, [msg](IndigoService *s) {
                emit s->nameToStructureFinished(QString(), QString(), msg);
            });
            return;
        }

        // Tier 3: Opt-in online PubChem PUG-REST lookup (dispatched onto GUI thread for QNetworkAccessManager)
        emitOnGuiThread(self, [trimmed](IndigoService *s) {
            if (!s->m_nam) {
                s->m_nam = new QNetworkAccessManager(s);
            }
            QNetworkRequest req(NameToStructure::buildPubChemUrl(trimmed));
            req.setTransferTimeout(6000);
            req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("QtSketch/1.0"));
            QNetworkReply *reply = s->m_nam->get(req);
            QPointer<IndigoService> guard(s);
            QObject::connect(reply, &QNetworkReply::finished, s, [guard, reply, trimmed]() {
                reply->deleteLater();
                if (!guard) return;
                const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (reply->error() != QNetworkReply::NoError) {
                    if (reply->error() == QNetworkReply::ContentNotFoundError || httpStatus == 404) {
                        emit guard->nameToStructureFinished(
                            QString(), QString(),
                            QStringLiteral("Could not resolve \"%1\" offline or on PubChem (name not found).").arg(trimmed));
                    } else {
                        emit guard->nameToStructureFinished(
                            QString(), QString(),
                            QStringLiteral("Could not resolve \"%1\" offline, and online PubChem lookup failed (%2). "
                                           "Check your internet connection or use Load from SMILES.")
                                .arg(trimmed, reply->errorString()));
                    }
                    return;
                }
                const QString pubSmiles = NameToStructure::extractSmilesFromPubChemJson(reply->readAll());
                if (pubSmiles.isEmpty()) {
                    emit guard->nameToStructureFinished(
                        QString(), QString(),
                        QStringLiteral("PubChem returned no structure SMILES for \"%1\".").arg(trimmed));
                    return;
                }
                (void)QtConcurrent::run([guard, pubSmiles, trimmed]() {
                    QString err;
                    const QString mf = layoutSmilesToMolfile(pubSmiles, trimmed, &err);
                    if (!mf.isEmpty()) {
                        emitOnGuiThread(guard, [mf](IndigoService *svc) {
                            emit svc->nameToStructureFinished(mf, QStringLiteral("pubchem"), QString());
                        });
                    } else {
                        const QString msg = QStringLiteral("PubChem returned SMILES for \"%1\", but layout failed: %2")
                                                .arg(trimmed, err.isEmpty() ? QStringLiteral("invalid structure") : err);
                        emitOnGuiThread(guard, [msg](IndigoService *svc) {
                            emit svc->nameToStructureFinished(QString(), QString(), msg);
                        });
                    }
                });
            });
        });
    });
}

