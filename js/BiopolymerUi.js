.pragma library

// Pure UI helpers for the Fluent 2 Biopolymer Workspace Pane (M4).

function directionLabel(polymerType) {
    var t = String(polymerType || "").toUpperCase();
    if (t === "PEPTIDE" || t === "PROTEIN") return "N\u2192C";
    if (t === "DNA" || t === "RNA") return "5'\u21923'";
    return "";
}

function statusBadge(hasBiopolymer, isFullyValid, activeChainValid, issueCount) {
    if (!hasBiopolymer) {
        return { icon: "\u25cb", text: "Empty", tone: "neutral" };
    }
    if (!activeChainValid) {
        return { icon: "\u26a0", text: "Sync paused", tone: "error" };
    }
    if (!isFullyValid && issueCount > 0) {
        return { icon: "!", text: issueCount + " issue(s)", tone: "warning" };
    }
    return { icon: "\u2713", text: "Synced", tone: "success" };
}

function isSameRowAdjacent(indexA, indexB, cols) {
    if (cols <= 0 || indexA < 0 || indexB < 0) return false;
    if (indexB !== indexA + 1) return false;
    return Math.floor(indexA / cols) === Math.floor(indexB / cols);
}

function navigateGrid2D(currentIndex, count, cols, keyName) {
    if (count <= 0) return -1;
    var c = Math.max(1, cols || 1);
    var idx = (currentIndex < 0) ? 0 : Math.min(count - 1, currentIndex);
    var k = String(keyName || "");
    if (k === "Left") return Math.max(0, idx - 1);
    if (k === "Right") return Math.min(count - 1, idx + 1);
    if (k === "Up") return (idx - c >= 0) ? (idx - c) : idx;
    if (k === "Down") return (idx + c < count) ? (idx + c) : idx;
    if (k === "Home") return 0;
    if (k === "End") return count - 1;
    return idx;
}

function computeRangeIndices(count, anchorIndex, targetIndex, shiftHeld) {
    if (count <= 0 || targetIndex < 0 || targetIndex >= count) return [];
    if (!shiftHeld || anchorIndex < 0 || anchorIndex >= count) return [targetIndex];
    var lo = Math.min(anchorIndex, targetIndex);
    var hi = Math.max(anchorIndex, targetIndex);
    var out = [];
    for (var i = lo; i <= hi; ++i) out.push(i);
    return out;
}

function resolveRestoredFocusPos(startPos1Based, newCount) {
    if (newCount <= 0) return -1;
    if (startPos1Based < 1) return 1;
    return Math.min(startPos1Based, newCount);
}
