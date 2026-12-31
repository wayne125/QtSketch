// src/app/CageRingBlocks.cpp
#include "CageRingBlocks.h"
#include "indigo.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <queue>

namespace cage_ring_blocks {

namespace {

void collectSssrRingsFromMol(int rawMol,
                             int minSize,
                             int maxSize,
                             const std::vector<int>* indexRemap,
                             std::vector<std::set<int>>& outRings) {
    const int sIter = indigoIterateSSSR(rawMol);
    if (sIter < 0) return;
    for (int rSub = indigoNext(sIter); rSub > 0; rSub = indigoNext(sIter)) {
        const int sz = indigoCountAtoms(rSub);
        if (sz >= minSize && sz <= maxSize) {
            std::set<int> rSet;
            const int aIt = indigoIterateAtoms(rSub);
            if (aIt >= 0) {
                for (int ra = indigoNext(aIt); ra > 0; ra = indigoNext(aIt)) {
                    const int idx = indigoIndex(ra);
                    if (indexRemap) {
                        if (idx >= 0 && idx < static_cast<int>(indexRemap->size())) {
                            rSet.insert((*indexRemap)[idx]);
                        }
                    } else if (idx >= 0) {
                        rSet.insert(idx);
                    }
                    indigoFree(ra);
                }
                indigoFree(aIt);
            }
            if (static_cast<int>(rSet.size()) >= minSize && static_cast<int>(rSet.size()) <= maxSize) {
                outRings.push_back(std::move(rSet));
            }
        }
        indigoFree(rSub);
    }
    indigoFree(sIter);
}

struct ChordlessCycleCollector {
    const std::vector<std::vector<int>>& blockAdj;
    const std::vector<int>& denseToIndigo;
    int minSize = 3;
    int maxSize = 6;
    int start = 0;
    int visits = 0;
    bool budgetExceeded = false;
    std::vector<char> inPath;
    std::vector<int> path;
    std::set<std::set<int>> seen;
    std::vector<std::set<int>>& outRings;

    static constexpr int kMaxDfsVisits = 50000;

    bool hasChordToInterior(int nxt, int cur) const {
        for (int nb : blockAdj[nxt]) {
            if (nb != cur && nb != start && inPath[nb]) return true;
        }
        return false;
    }

    bool isAdjToStart(int v) const {
        for (int nb : blockAdj[v]) {
            if (nb == start) return true;
        }
        return false;
    }

    void dfs(int cur) {
        if (++visits > kMaxDfsVisits) {
            budgetExceeded = true;
            return;
        }
        const int depth = static_cast<int>(path.size());
        if (depth >= 3 && isAdjToStart(cur)) {
            if (depth >= minSize && depth <= maxSize && cur > path[1]) {
                std::set<int> rSet;
                for (int pv : path) rSet.insert(denseToIndigo[pv]);
                if (static_cast<int>(rSet.size()) == depth && seen.insert(rSet).second) {
                    outRings.push_back(std::move(rSet));
                }
            }
            return;
        }
        if (depth >= maxSize) return;
        for (int nxt : blockAdj[cur]) {
            if (budgetExceeded) return;
            if (nxt <= start || inPath[nxt]) continue;
            if (hasChordToInterior(nxt, cur)) continue;
            inPath[nxt] = 1;
            path.push_back(nxt);
            dfs(nxt);
            path.pop_back();
            inPath[nxt] = 0;
        }
    }
};

void collectShortestEdgeCycles(const RingBlockGraph& g,
                               const RingBlockInfo& blk,
                               int minSize,
                               int maxSize,
                               std::vector<std::set<int>>& outRings) {
    const int n = static_cast<int>(g.denseToIndigoIdx.size());
    std::vector<char> inBlockEdge(g.edges.size(), 0);
    for (int eIdx : blk.edges) inBlockEdge[eIdx] = 1;
    std::set<std::set<int>> seen(outRings.begin(), outRings.end());
    std::vector<int> dist(n, -1);
    std::vector<int> parentV(n, -1);
    std::vector<int> touched;
    std::queue<int> bfsQ;

    for (int eIdx : blk.edges) {
        const int u = g.edges[eIdx].u;
        const int v = g.edges[eIdx].v;
        while (!bfsQ.empty()) bfsQ.pop();
        touched.clear();
        dist[u] = 0;
        parentV[u] = -1;
        touched.push_back(u);
        bfsQ.push(u);

        bool found = false;
        while (!bfsQ.empty() && !found) {
            const int cur = bfsQ.front();
            bfsQ.pop();
            if (dist[cur] >= maxSize - 1) continue;
            for (const auto& [nxt, ne] : g.adj[cur]) {
                if (ne == eIdx || !inBlockEdge[ne] || dist[nxt] != -1) continue;
                dist[nxt] = dist[cur] + 1;
                parentV[nxt] = cur;
                touched.push_back(nxt);
                if (nxt == v) {
                    found = true;
                    break;
                }
                bfsQ.push(nxt);
            }
        }

        if (found) {
            const int cycleLen = dist[v] + 1;
            if (cycleLen >= minSize && cycleLen <= maxSize) {
                std::set<int> rSet;
                for (int cur = v; cur != -1; cur = parentV[cur]) {
                    rSet.insert(g.denseToIndigoIdx[cur]);
                }
                if (static_cast<int>(rSet.size()) == cycleLen && seen.insert(rSet).second) {
                    outRings.push_back(std::move(rSet));
                }
            }
        }

        for (int tv : touched) {
            dist[tv] = -1;
            parentV[tv] = -1;
        }
    }
}

void collectBoundedBlockCycles(const RingBlockGraph& g,
                               const RingBlockInfo& blk,
                               int minSize,
                               int maxSize,
                               std::vector<std::set<int>>& outRings) {
    const int n = static_cast<int>(g.denseToIndigoIdx.size());
    if (maxSize <= 8) {
        std::vector<std::vector<int>> blockAdj(n);
        for (int eIdx : blk.edges) {
            const int u = g.edges[eIdx].u;
            const int v = g.edges[eIdx].v;
            blockAdj[u].push_back(v);
            blockAdj[v].push_back(u);
        }
        std::vector<int> verts = blk.verts;
        std::sort(verts.begin(), verts.end());
        ChordlessCycleCollector col{
            blockAdj, g.denseToIndigoIdx, minSize, maxSize, 0, 0, false,
            std::vector<char>(n, 0), {}, {}, outRings
        };
        col.path.reserve(static_cast<size_t>(maxSize));
        for (int s : verts) {
            if (col.budgetExceeded) break;
            col.start = s;
            col.inPath[s] = 1;
            col.path.push_back(s);
            col.dfs(s);
            col.path.pop_back();
            col.inPath[s] = 0;
        }
        if (!col.budgetExceeded) return;
    }

    collectShortestEdgeCycles(g, blk, minSize, maxSize, outRings);
}

} // namespace

RingBlockGraph decomposeVertexBiconnectedBlocks(int rawMol) {
    RingBlockGraph g;
    if (rawMol < 0) return g;

    std::map<int, int> indigoToDense;
    const int aIter = indigoIterateAtoms(rawMol);
    if (aIter >= 0) {
        for (int a = indigoNext(aIter); a > 0; a = indigoNext(aIter)) {
            const int idx = indigoIndex(a);
            const int d = static_cast<int>(g.denseToIndigoIdx.size());
            indigoToDense[idx] = d;
            g.denseToIndigoIdx.push_back(idx);
            indigoFree(a);
        }
        indigoFree(aIter);
    }

    const int n = static_cast<int>(g.denseToIndigoIdx.size());
    if (n < 3) return g;
    g.adj.resize(n);

    const int bIter = indigoIterateBonds(rawMol);
    if (bIter >= 0) {
        for (int b = indigoNext(bIter); b > 0; b = indigoNext(bIter)) {
            const int bIdx = indigoIndex(b);
            const int sH = indigoSource(b);
            const int dH = indigoDestination(b);
            const auto si = (sH >= 0) ? indigoToDense.find(indigoIndex(sH)) : indigoToDense.end();
            const auto di = (dH >= 0) ? indigoToDense.find(indigoIndex(dH)) : indigoToDense.end();
            if (sH >= 0) indigoFree(sH);
            if (dH >= 0) indigoFree(dH);
            indigoFree(b);
            if (si != indigoToDense.end() && di != indigoToDense.end() && si->second != di->second) {
                const int eIdx = static_cast<int>(g.edges.size());
                g.edges.push_back({si->second, di->second, bIdx});
                g.adj[si->second].push_back({di->second, eIdx});
                g.adj[di->second].push_back({si->second, eIdx});
            }
        }
        indigoFree(bIter);
    }

    const int m = static_cast<int>(g.edges.size());
    if (m < 3) return g;

    std::vector<int> disc(n, -1);
    std::vector<int> low(n, 0);
    std::vector<char> edgePushed(m, 0);
    std::vector<int> edgeStack;
    edgeStack.reserve(m);
    g.isBridge.assign(m, 0);

    std::vector<int> vertStamp(n, 0);
    int curStamp = 0;
    int timer = 0;

    struct Frame { int v; int parentEdge; size_t nextAdj; };
    std::vector<Frame> stack;
    stack.reserve(n);

    for (int start = 0; start < n; ++start) {
        if (disc[start] != -1) continue;
        disc[start] = low[start] = timer++;
        stack.push_back({start, -1, 0});
        while (!stack.empty()) {
            Frame& top = stack.back();
            if (top.nextAdj < g.adj[top.v].size()) {
                const auto [to, eIdx] = g.adj[top.v][top.nextAdj++];
                if (eIdx == top.parentEdge) continue;
                if (disc[to] == -1) {
                    edgePushed[eIdx] = 1;
                    edgeStack.push_back(eIdx);
                    disc[to] = low[to] = timer++;
                    stack.push_back({to, eIdx, 0});
                } else if (disc[to] < disc[top.v]) {
                    if (!edgePushed[eIdx]) {
                        edgePushed[eIdx] = 1;
                        edgeStack.push_back(eIdx);
                    }
                    low[top.v] = std::min(low[top.v], disc[to]);
                }
            } else {
                const int v = top.v;
                const int pe = top.parentEdge;
                stack.pop_back();
                if (!stack.empty()) {
                    const int p = stack.back().v;
                    low[p] = std::min(low[p], low[v]);
                    if (low[v] >= disc[p] && pe >= 0) {
                        RingBlockInfo blk;
                        ++curStamp;
                        while (!edgeStack.empty()) {
                            const int e = edgeStack.back();
                            edgeStack.pop_back();
                            blk.edges.push_back(e);
                            const int eu = g.edges[e].u;
                            const int ev = g.edges[e].v;
                            if (vertStamp[eu] != curStamp) { vertStamp[eu] = curStamp; blk.verts.push_back(eu); }
                            if (vertStamp[ev] != curStamp) { vertStamp[ev] = curStamp; blk.verts.push_back(ev); }
                            if (e == pe) break;
                        }
                        if (blk.edges.size() == 1) {
                            g.isBridge[pe] = 1;
                        } else {
                            blk.rank = static_cast<int>(blk.edges.size()) - static_cast<int>(blk.verts.size()) + 1;
                            if (blk.rank > 0) g.blocks.push_back(std::move(blk));
                        }
                    }
                }
            }
        }
    }
    return g;
}

bool hasHighRankVertexBlock(int rawMol, int maxBlockRank) {
    const RingBlockGraph g = decomposeVertexBiconnectedBlocks(rawMol);
    for (const RingBlockInfo& blk : g.blocks) {
        if (blk.rank > maxBlockRank) return true;
    }
    return false;
}

bool isNonDegenerate2dProjection(const std::vector<std::pair<double, double>>& pts) {
    if (pts.size() < 3) return false;
    double meanX = 0.0, meanY = 0.0, maxCoord2 = 0.0;
    for (const auto& [x, y] : pts) {
        meanX += x;
        meanY += y;
        maxCoord2 = std::max(maxCoord2, x * x + y * y);
    }
    const double invN = 1.0 / static_cast<double>(pts.size());
    meanX *= invN;
    meanY *= invN;

    double sxx = 0.0, syy = 0.0, sxy = 0.0;
    for (const auto& [x, y] : pts) {
        const double dx = x - meanX;
        const double dy = y - meanY;
        sxx += dx * dx;
        syy += dy * dy;
        sxy += dx * dy;
    }
    sxx *= invN;
    syy *= invN;
    sxy *= invN;

    const double trace = sxx + syy;
    const double diff = sxx - syy;
    const double disc = std::sqrt(std::max(0.0, diff * diff + 4.0 * sxy * sxy));
    const double lambdaMax = 0.5 * (trace + disc);
    const double lambdaMin = 0.5 * (trace - disc);
    if (!std::isfinite(trace) || !(lambdaMax > 1e-24 * std::max(1.0, maxCoord2))) {
        return false;
    }
    return lambdaMin > 1e-3 * lambdaMax;
}

void layoutHighCyclomaticCage2d(int rawMol, const RingBlockGraph& g) {
    const int n = static_cast<int>(g.denseToIndigoIdx.size());
    if (n <= 0) return;

    std::vector<int> order;
    order.reserve(n);
    std::vector<char> vis(n, 0);
    std::queue<int> q;
    for (int s = 0; s < n; ++s) {
        if (vis[s]) continue;
        vis[s] = 1;
        q.push(s);
        while (!q.empty()) {
            const int u = q.front();
            q.pop();
            order.push_back(u);
            for (const auto& [to, eIdx] : g.adj[u]) {
                (void)eIdx;
                if (!vis[to]) { vis[to] = 1; q.push(to); }
            }
        }
    }

    constexpr double kIdealLen = 1.5;
    const double radius = std::max(kIdealLen, kIdealLen * std::sqrt(static_cast<double>(n)) * 0.65);
    const double twoPi = 6.28318530717958647692;
    std::vector<double> px(n, 0.0), py(n, 0.0);
    for (int pos = 0; pos < n; ++pos) {
        const int v = order[pos];
        const double ang = twoPi * static_cast<double>(pos) / static_cast<double>(n);
        const double r = radius * (1.0 + 0.12 * static_cast<double>((pos % 3) - 1));
        px[v] = r * std::cos(ang);
        py[v] = r * std::sin(ang);
    }

    const int iters = 40;
    const bool useAllPairs = (n <= 256);
    std::vector<double> fx(n, 0.0), fy(n, 0.0);
    for (int it = 0; it < iters; ++it) {
        std::fill(fx.begin(), fx.end(), 0.0);
        std::fill(fy.begin(), fy.end(), 0.0);
        if (useAllPairs) {
            for (int i = 0; i < n; ++i) {
                for (int j = i + 1; j < n; ++j) {
                    const double dx = px[i] - px[j];
                    const double dy = py[i] - py[j];
                    const double d2 = dx * dx + dy * dy + 0.04;
                    const double d = std::sqrt(d2);
                    const double rep = (kIdealLen * kIdealLen) / d2;
                    const double rx = (dx / d) * rep;
                    const double ry = (dy / d) * rep;
                    fx[i] += rx; fy[i] += ry;
                    fx[j] -= rx; fy[j] -= ry;
                }
            }
        }
        for (const RingBlockEdge& e : g.edges) {
            const double dx = px[e.v] - px[e.u];
            const double dy = py[e.v] - py[e.u];
            const double d = std::sqrt(dx * dx + dy * dy + 1e-6);
            const double att = (d * d) / kIdealLen;
            const double ax = (dx / d) * att;
            const double ay = (dy / d) * att;
            fx[e.u] += ax; fy[e.u] += ay;
            fx[e.v] -= ax; fy[e.v] -= ay;
        }
        const double maxStep = 0.45 * (1.0 - static_cast<double>(it) / static_cast<double>(iters + 1));
        for (int i = 0; i < n; ++i) {
            const double mag = std::hypot(fx[i], fy[i]);
            if (mag > 1e-9) {
                const double step = std::min(mag, maxStep);
                px[i] += (fx[i] / mag) * step;
                py[i] += (fy[i] / mag) * step;
            }
        }
    }

    std::vector<double> lens;
    lens.reserve(g.edges.size());
    for (const RingBlockEdge& e : g.edges) {
        const double d = std::hypot(px[e.v] - px[e.u], py[e.v] - py[e.u]);
        if (std::isfinite(d) && d > 1e-5) lens.push_back(d);
    }
    double scale = 1.0;
    if (!lens.empty()) {
        std::sort(lens.begin(), lens.end());
        const double med = lens[lens.size() / 2];
        if (med > 1e-5) scale = kIdealLen / med;
    }

    for (int i = 0; i < n; ++i) {
        const int a = indigoGetAtom(rawMol, g.denseToIndigoIdx[i]);
        if (a >= 0) {
            indigoSetXYZ(a, static_cast<float>(px[i] * scale), static_cast<float>(py[i] * scale), 0.0f);
            indigoFree(a);
        }
    }
}

std::vector<std::set<int>> collectRingsPerBlock(int rawMol,
                                                int minSize,
                                                int maxSize,
                                                int maxSafeBlockRank) {
    std::vector<std::set<int>> out;
    if (rawMol < 0) return out;

    const RingBlockGraph g = decomposeVertexBiconnectedBlocks(rawMol);
    if (g.blocks.empty()) return out;

    bool anyHighRank = false;
    for (const RingBlockInfo& blk : g.blocks) {
        if (blk.rank > maxSafeBlockRank) { anyHighRank = true; break; }
    }
    if (!anyHighRank) {
        collectSssrRingsFromMol(rawMol, minSize, maxSize, nullptr, out);
        return out;
    }

    for (const RingBlockInfo& blk : g.blocks) {
        if (blk.rank <= maxSafeBlockRank) {
            if (static_cast<int>(blk.verts.size()) < minSize) continue;
            std::vector<int> subAtomIndices;
            subAtomIndices.reserve(blk.verts.size());
            for (int v : blk.verts) subAtomIndices.push_back(g.denseToIndigoIdx[v]);
            std::sort(subAtomIndices.begin(), subAtomIndices.end());
            const int sub = indigoCreateSubmolecule(
                rawMol, static_cast<int>(subAtomIndices.size()), subAtomIndices.data());
            if (sub < 0) continue;
            collectSssrRingsFromMol(sub, minSize, maxSize, &subAtomIndices, out);
            indigoFree(sub);
        } else {
            collectBoundedBlockCycles(g, blk, minSize, maxSize, out);
        }
    }
    return out;
}

} // namespace cage_ring_blocks
