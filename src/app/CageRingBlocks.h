// src/app/CageRingBlocks.h
#pragma once

#include <set>
#include <utility>
#include <vector>

namespace cage_ring_blocks {

struct RingBlockEdge {
    int u = -1;
    int v = -1;
    int indigoBondIdx = -1;
};

struct RingBlockInfo {
    std::vector<int> verts;
    std::vector<int> edges;
    int rank = 0;
};

struct RingBlockGraph {
    std::vector<int> denseToIndigoIdx;
    std::vector<RingBlockEdge> edges;
    std::vector<std::vector<std::pair<int, int>>> adj; // vertex -> (neighbor, edgeIdx)
    std::vector<char> isBridge;
    std::vector<RingBlockInfo> blocks;
};

// Decomposes `rawMol` into 2-vertex-connected (biconnected) ring blocks in O(V + E) using
// iterative Tarjan DFS with an edge stack. Both bridges and spiro articulation vertices
// split blocks, so spiro macrocycles remain rank-1 blocks while true polycyclic cages
// (C20H20 rank=11, C60 rank=31) form a single high-rank block.
RingBlockGraph decomposeVertexBiconnectedBlocks(int rawMol);

bool hasHighRankVertexBlock(int rawMol, int maxBlockRank = 8);

// Rotation- and scale-invariant 2D covariance eigenvalue check: rejects point-collapsed
// and collinear (horizontal, vertical, or diagonal) projections while accepting real 2D layouts.
bool isNonDegenerate2dProjection(const std::vector<std::pair<double, double>>& pts);

// Bounded pure-C++ 2D layout for high-cyclomatic polycyclic cages without invoking Indigo SSSR.
void layoutHighCyclomaticCage2d(int rawMol, const RingBlockGraph& g);

// Collects ring atom sets (original Indigo atom indices) with sizes in [minSize, maxSize].
// Uses Indigo SSSR on the whole molecule when every biconnected block has rank <= maxSafeBlockRank;
// otherwise runs Indigo SSSR per safe block and bounded block-local shortest-cycle BFS on cages.
std::vector<std::set<int>> collectRingsPerBlock(int rawMol,
                                                int minSize,
                                                int maxSize,
                                                int maxSafeBlockRank = 8);

} // namespace cage_ring_blocks
