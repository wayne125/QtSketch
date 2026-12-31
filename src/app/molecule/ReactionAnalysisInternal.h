// src/app/molecule/ReactionAnalysisInternal.h
#ifndef REACTIONANALYSISINTERNAL_H
#define REACTIONANALYSISINTERNAL_H

#include "ReactionAnalysis.h"
#include <QJsonObject>
#include <QMap>
#include <QString>

namespace ReactionAnalysisDetail {

QString signedCharge(int c);
QString roleName(int roleCode);
int roleSortRank(int roleCode);
QString sanitizeSdsLines(const QString& molfile);
QString firstNonEmptyLine(const QString& text);
QJsonObject countsToJson(const QMap<QString, int>& counts);
QString formatElementDeltas(const QMap<QString, int>& rCounts, const QMap<QString, int>& pCounts);
void populateBalanceSummary(ReactionAnalysisResult& result,
                            const QMap<QString, int>& rCounts,
                            const QMap<QString, int>& pCounts);

} // namespace ReactionAnalysisDetail

#endif // REACTIONANALYSISINTERNAL_H
