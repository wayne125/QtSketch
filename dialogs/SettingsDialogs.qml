import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "../components"
import "../js/PageSizes.js" as PageSizes
import ".."

Item {
    id: root
    anchors.fill: parent
    required property var win

    property alias settingsDialog: settingsDialog

    TaskDialog {
        id: settingsDialog
        title: "Document Settings"
        width: 740
        height: 600
        standardButtons: Dialog.Apply | Dialog.Cancel
        // Escape is owned by the ApplicationShortcut inside settingsDialog below (same path
        // as Cancel), so it works while modal regardless of which child control holds focus.
        closePolicy: Popup.NoAutoClose

        component SettingsGroup: GroupBox {
            id: sg
            topInset: 22
            topPadding: 30
            bottomPadding: 10
            leftPadding: 12
            rightPadding: 12
            label: Label {
                x: 2
                y: 2
                text: sg.title
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
            background: Rectangle {
                y: sg.topInset
                width: sg.width
                height: Math.max(0, sg.height - sg.topInset)
                radius: 6
                color: Theme.paneBackground
                border.color: Theme.outline
                border.width: 1
            }
        }
        component SettingsTab: TabButton {
            width: implicitWidth
            implicitHeight: 32
            topPadding: 5
            bottomPadding: 5
        }
        component SettingsCheck: CheckBox {
            implicitHeight: 24
            topPadding: 1
            bottomPadding: 1
        }
        component SettingsNumField: TextField {
            implicitHeight: 28
            topPadding: 3
            bottomPadding: 3
        }
        component SettingsCombo: ComboBox {
            implicitHeight: 28
            topPadding: 3
            bottomPadding: 3
        }
        component SettingsBtn: Button {
            implicitHeight: 28
            topPadding: 3
            bottomPadding: 3
        }

        property int currentDocId: -1
        property bool rescaleExisting: true
        property bool _flushingFields: false
        property string activeUnit: (SettingsService.draftStyleMap.preferredLengthUnit || "pt")
        readonly property var targetDoc: currentDocId >= 0 ? DocumentManager.documentFor(currentDocId) : win.activeSketch

        function _stylePatch(obj) {
            if (!_flushingFields) _flushPendingFields()
            SettingsService.patchDraftStyle(obj)
        }
        function _pagePatch(obj) {
            if (!_flushingFields) _flushPendingFields()
            SettingsService.patchDraftPage(obj)
        }
        function _fmtFixed(val, dec) {
            const num = Number(val)
            const s = (Number.isFinite(num) ? num : 0).toFixed(dec)
            const dp = Qt.locale().decimalPoint || "."
            return dp !== "." ? s.replace(".", dp) : s
        }
        function _parseNum(txt) {
            const s = String(txt === undefined || txt === null ? "" : txt).trim()
            if (s.length === 0) return NaN
            try {
                const v = Number.fromLocaleString(Qt.locale(), s)
                if (Number.isFinite(v)) return v
            } catch (e) {
            }
            const dp = Qt.locale().decimalPoint || "."
            const norm = (dp !== ".") ? s.split(dp).join(".") : s
            const fallback = Number(norm)
            return Number.isFinite(fallback) ? fallback : NaN
        }
        function _fmtLen(ptVal) {
            const v = SettingsService.convertLength(ptVal, "pt", activeUnit)
            const dec = activeUnit === "in" ? 4 : (activeUnit === "cm" ? 3 : 2)
            return _fmtFixed(Number.isFinite(v) ? v : 0, dec)
        }
        function _fmtBondLen(draftBl, unit) {
            // Parameter `draftBl` creates a reactive dependency on SettingsService.draftBondLength.
            const dec = unit === "in" ? 3 : 2
            if (!Number.isFinite(draftBl)) return _fmtFixed(0, dec)
            const v = SettingsService.draftBondLengthInUnit(unit)
            return _fmtFixed(Number.isFinite(v) ? v : 0, dec)
        }
        function _draftModelScaleMm() {
            const s = SettingsService.draftStyleMap && SettingsService.draftStyleMap.modelToMmScale
            return (Number.isFinite(s) && s > 0) ? s : (5.08 / 1.5)
        }
        function _bondLenMin() {
            const v = SettingsService.convertLength(0.2 * _draftModelScaleMm(), "mm", activeUnit)
            return Math.max(0.0001, Math.floor(v * 10000) / 10000)
        }
        function _bondLenMax() {
            const v = SettingsService.convertLength(10.0 * _draftModelScaleMm(), "mm", activeUnit)
            return Math.ceil(v * 100) / 100
        }
        function _unitMin(minPt) {
            return Math.max(0.0001, Math.floor(SettingsService.convertLength(minPt, "pt", activeUnit) * 10000) / 10000)
        }
        function _unitMax(maxPt) {
            return Math.ceil(SettingsService.convertLength(maxPt, "pt", activeUnit) * 100) / 100
        }
        function _parseToPt(txt) {
            const n = _parseNum(txt)
            return Number.isFinite(n) ? SettingsService.convertLength(n, activeUnit, "pt") : NaN
        }
        function _editableFields() {
            return [
                tfBondLength, tfLineWidth, tfBoldWidth, tfBondSpacing, tfHashSpacing, tfMarginWidth, tfChainAngle,
                tfAtomSize, tfCapSize, tfCustomColor,
                tfArrowLen, tfArrowW, tfPlusSize, tfBrLip, tfBrPad,
                tfPageWidth, tfPageHeight, tfMarginLeft, tfMarginRight, tfMarginTop, tfMarginBottom, tfGridSpacing
            ]
        }
        function _resetEditedFlags() {
            const fields = _editableFields()
            for (let i = 0; i < fields.length; ++i) {
                if (fields[i]) fields[i]._userEdited = false
            }
        }
        function _flushPendingFields() {
            _flushingFields = true
            try {
                const fields = _editableFields()
                for (let i = 0; i < fields.length; ++i) {
                    if (fields[i]) fields[i].commitEdit()
                }
            } finally {
                _flushingFields = false
            }
        }

        onOpened: {
            currentDocId = DocumentManager.activeDocId
            const doc = DocumentManager.documentFor(currentDocId)
            if (doc) {
                SettingsService.initializeDraftFromJson(doc.getDrawingStyle(), doc.getPageSettings())
                activeUnit = SettingsService.draftStyleMap.preferredLengthUnit || "pt"
            }
            _resetEditedFlags()
            presetList.model = SettingsService.getPresets()
        }

        onApplied: {
            _flushPendingFields()

            const doc = DocumentManager.documentFor(currentDocId)
            if (doc) {
                // One undo step for the whole dialog: style (+ rescale) and page together.
                doc.applyDocumentSettings(SettingsService.getDraftDrawingStyleJson(),
                                          SettingsService.getDraftPageSettingsJson(), rescaleExisting)
                const style = doc.getDrawingStyle()
                const pageSettings = doc.getPageSettings()
                SettingsService.initializeDraftFromJson(style, pageSettings)
                if (win && typeof win.syncUiFromDocumentPageSettings === "function") {
                    win.syncUiFromDocumentPageSettings(pageSettings)
                }
                if (win && win.activeCanvas && win.activeCanvas.sketch === doc) {
                    Theme.cpkColorsEnabled = !doc.docMonochrome
                }
            }
        }

        onRejected: SettingsService.cancel()

        // Closes the first open drop-down (ComboBox popup) inside the dialog, so Escape
        // dismisses that list rather than the whole dialog. Returns whether one was open.
        function _closeOpenDropDown(item) {
            if (!item) return false
            const seen = new Set()
            const queue = [item]
            seen.add(item)
            while (queue.length > 0) {
                const cur = queue.shift()
                if (cur.popup && cur.popup.visible && cur.delegate !== undefined) {
                    cur.popup.close()
                    return true
                }
                const lists = [cur.children, cur.contentChildren]
                for (let li = 0; li < lists.length; ++li) {
                    const arr = lists[li]
                    if (!arr) continue
                    for (let i = 0; i < arr.length; ++i) {
                        const ch = arr[i]
                        if (ch && !seen.has(ch)) {
                            seen.add(ch)
                            queue.push(ch)
                        }
                    }
                }
                if (cur.contentItem && !seen.has(cur.contentItem)) {
                    seen.add(cur.contentItem)
                    queue.push(cur.contentItem)
                }
            }
            return false
        }

        // Escape behaves exactly like the Cancel button: reject() -> onRejected -> cancel().
        function handleEscape() {
            if (!opened) return
            if (presetOverwriteDialog.visible || presetErrorDialog.visible ||
                importStyleDialog.visible || importChemDrawStyleDialog.visible || exportStyleDialog.visible) return
            if (_closeOpenDropDown(contentItem)) return
            reject()
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 8

            Shortcut {
                sequence: "Escape"
                context: Qt.ApplicationShortcut
                enabled: settingsDialog.opened && !presetOverwriteDialog.visible && !presetErrorDialog.visible &&
                         !importStyleDialog.visible && !importChemDrawStyleDialog.visible && !exportStyleDialog.visible
                onActivated: settingsDialog.handleEscape()
                onActivatedAmbiguously: settingsDialog.handleEscape()
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                TabBar {
                    id: settingsTabs
                    Layout.fillWidth: true
                    SettingsTab { text: "Bonds && Geometry" }
                    SettingsTab { text: "Atoms && Text" }
                    SettingsTab { text: "Arrows && Brackets" }
                    SettingsTab { text: "Page && Grid" }
                    SettingsTab { text: "Presets" }
                }
                Label { text: "Units:" }
                SettingsCombo {
                    id: cbUnit
                    Layout.preferredWidth: 74
                    model: ["pt", "mm", "cm", "in"]
                    currentIndex: Math.max(0, model.indexOf(settingsDialog.activeUnit))
                    onActivated: {
                        if (!settingsDialog._flushingFields) settingsDialog._flushPendingFields()
                        settingsDialog.activeUnit = currentText
                        settingsDialog._stylePatch({ preferredLengthUnit: currentText })
                        settingsDialog._resetEditedFlags()
                    }
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: settingsTabs.currentIndex

                // ── Tab 0: Bonds & Geometry ────────────────────────────────
                ColumnLayout {
                    spacing: 8

                    SettingsGroup {
                        Layout.fillWidth: true
                        title: "Bond & Angle Geometry"

                        GridLayout {
                            anchors.fill: parent
                            columns: 4
                            columnSpacing: 10
                            rowSpacing: 4

                            Label { text: "Fixed Length:" }
                            SettingsNumField {
                                id: tfBondLength
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator {
                                    bottom: settingsDialog._bondLenMin()
                                    top: settingsDialog._bondLenMax()
                                    decimals: 4
                                    notation: DoubleValidator.StandardNotation
                                }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) {
                                            SettingsService.setDraftBondLengthInUnit(v, settingsDialog.activeUnit)
                                        }
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtBondLen(SettingsService.draftBondLength, settingsDialog.activeUnit)
                                    when: !tfBondLength.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: settingsDialog.activeUnit; Layout.preferredWidth: 56 }
                            SettingsCheck {
                                Layout.fillWidth: true
                                text: "Rescale existing structures"
                                checked: settingsDialog.rescaleExisting
                                onToggled: settingsDialog.rescaleExisting = checked
                            }

                            Label { text: "Line Width:" }
                            SettingsNumField {
                                id: tfLineWidth
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator {
                                    bottom: settingsDialog._unitMin(0.1)
                                    // Matches DrawingStyle::fromJson's lineWidthPt clamp (0.1-6 pt).
                                    top: settingsDialog._unitMax(6.0)
                                    decimals: 4
                                    notation: DoubleValidator.StandardNotation
                                }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const pt = settingsDialog._parseToPt(text)
                                        if (pt > 0) settingsDialog._stylePatch({ lineWidthPt: pt })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtLen(SettingsService.draftStyleMap.lineWidthPt || 0.6)
                                    when: !tfLineWidth.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: settingsDialog.activeUnit }
                            Item { Layout.fillWidth: true }

                            Label { text: "Bold / Wedge Width:" }
                            SettingsNumField {
                                id: tfBoldWidth
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator {
                                    bottom: settingsDialog._unitMin(0.2)
                                    // Matches DrawingStyle::fromJson's boldWidthPt clamp (0.2-12 pt).
                                    top: settingsDialog._unitMax(12.0)
                                    decimals: 4
                                    notation: DoubleValidator.StandardNotation
                                }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const pt = settingsDialog._parseToPt(text)
                                        if (pt > 0) settingsDialog._stylePatch({ boldWidthPt: pt })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtLen(SettingsService.draftStyleMap.boldWidthPt || 2.0)
                                    when: !tfBoldWidth.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: settingsDialog.activeUnit }
                            Item { Layout.fillWidth: true }

                            Label { text: "Bond Spacing:" }
                            SettingsNumField {
                                id: tfBondSpacing
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator { bottom: 5; top: 40; decimals: 1 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) settingsDialog._stylePatch({ bondSpacingPct: v })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftStyleMap.bondSpacingPct || 18.0, 1)
                                    when: !tfBondSpacing.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "% length" }
                            Item { Layout.fillWidth: true }

                            Label { text: "Hash Spacing:" }
                            SettingsNumField {
                                id: tfHashSpacing
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator { bottom: 0.5; top: 8; decimals: 2 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) settingsDialog._stylePatch({ hashSpacingPt: v })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftStyleMap.hashSpacingPt || 2.5, 2)
                                    when: !tfHashSpacing.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "pt" }
                            Item { Layout.fillWidth: true }

                            Label { text: "Label Clearance:" }
                            SettingsNumField {
                                id: tfMarginWidth
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator { bottom: 0; top: 6; decimals: 2 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) settingsDialog._stylePatch({ marginWidthPt: v })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftStyleMap.marginWidthPt !== undefined ? SettingsService.draftStyleMap.marginWidthPt : 1.6, 2)
                                    when: !tfMarginWidth.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "pt" }
                            Item { Layout.fillWidth: true }

                            Label { text: "Chain Angle:" }
                            SettingsNumField {
                                id: tfChainAngle
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator { bottom: 60; top: 150; decimals: 1 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) settingsDialog._stylePatch({ chainAngleDeg: v })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftStyleMap.chainAngleDeg || 120.0, 1)
                                    when: !tfChainAngle.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "deg" }
                            RowLayout {
                                spacing: 6
                                Label { text: "Snap:" }
                                SettingsCombo {
                                    Layout.preferredWidth: 84
                                    model: ["Free", "5°", "15°", "30°", "45°"]
                                    readonly property var vals: [0, 5, 15, 30, 45]
                                    currentIndex: Math.max(0, vals.indexOf(Math.round(SettingsService.draftStyleMap.fixedAngleSnapDeg !== undefined ? SettingsService.draftStyleMap.fixedAngleSnapDeg : 15)))
                                    onActivated: settingsDialog._stylePatch({ fixedAngleSnapDeg: vals[currentIndex] })
                                }
                                Item { Layout.fillWidth: true }
                            }
                        }
                    }

                    SettingsGroup {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 132
                        title: "Live WYSIWYG Preview"

                        PreviewCanvas {
                            anchors.fill: parent
                            primitives: settingsDialog.targetDoc ? settingsDialog.targetDoc.primitives : null
                            draftStyle: SettingsService.draftStyleMap
                            currentBondLength: settingsDialog.targetDoc ? settingsDialog.targetDoc.bondLength : 1.5
                            rescaleExisting: settingsDialog.rescaleExisting
                            previewScale: 2.0
                        }
                    }
                }

                // ── Tab 1: Atoms & Text ────────────────────────────────────
                ColumnLayout {
                    spacing: 8

                    SettingsGroup {
                        Layout.fillWidth: true
                        title: "Atom Label Font"
                        RowLayout {
                            anchors.fill: parent
                            spacing: 8
                            Label { text: "Family:" }
                            SettingsCombo {
                                id: cbAtomFont
                                Layout.fillWidth: true
                                Layout.maximumWidth: 280
                                model: SettingsService.getAvailableFonts()
                                currentIndex: Math.max(0, find(SettingsService.draftStyleMap.atomFontFamily || "Arial"))
                                onActivated: settingsDialog._stylePatch({ atomFontFamily: currentText })
                            }
                            Label { text: "Size:" }
                            SettingsNumField {
                                id: tfAtomSize
                                property bool _userEdited: false
                                Layout.preferredWidth: 64
                                validator: DoubleValidator { bottom: 4; top: 72; decimals: 1 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) settingsDialog._stylePatch({ atomFontSizePt: v })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftStyleMap.atomFontSizePt || 10.0, 1)
                                    when: !tfAtomSize.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "pt" }
                            SettingsCheck {
                                text: "Bold"
                                checked: !!SettingsService.draftStyleMap.atomFontBold
                                onToggled: settingsDialog._stylePatch({ atomFontBold: checked })
                            }
                            Item { Layout.fillWidth: true }
                        }
                    }

                    SettingsGroup {
                        Layout.fillWidth: true
                        title: "Caption / Annotation Font"
                        RowLayout {
                            anchors.fill: parent
                            spacing: 8
                            Label { text: "Family:" }
                            SettingsCombo {
                                id: cbCapFont
                                Layout.fillWidth: true
                                Layout.maximumWidth: 280
                                model: SettingsService.getAvailableFonts()
                                currentIndex: Math.max(0, find(SettingsService.draftStyleMap.captionFontFamily || "Arial"))
                                onActivated: settingsDialog._stylePatch({ captionFontFamily: currentText })
                            }
                            Label { text: "Size:" }
                            SettingsNumField {
                                id: tfCapSize
                                property bool _userEdited: false
                                Layout.preferredWidth: 64
                                validator: DoubleValidator { bottom: 4; top: 72; decimals: 1 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) settingsDialog._stylePatch({ captionFontSizePt: v })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftStyleMap.captionFontSizePt || 10.0, 1)
                                    when: !tfCapSize.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "pt" }
                            SettingsCheck {
                                text: "Bold"
                                checked: !!SettingsService.draftStyleMap.captionFontBold
                                onToggled: settingsDialog._stylePatch({ captionFontBold: checked })
                            }
                            Item { Layout.fillWidth: true }
                        }
                    }

                    SettingsGroup {
                        Layout.fillWidth: true
                        title: "Chemical Display & Color"
                        GridLayout {
                            anchors.fill: parent
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 4

                            Label { text: "Color Mode:" }
                            RowLayout {
                                spacing: 8
                                SettingsCombo {
                                    Layout.preferredWidth: 190
                                    model: ["CPK Element Colors", "Monochrome (Black)", "Custom Foreground"]
                                    readonly property var vals: ["cpk", "monochrome", "custom"]
                                    currentIndex: Math.max(0, vals.indexOf(SettingsService.draftStyleMap.colorMode || "monochrome"))
                                    onActivated: {
                                        const m = vals[currentIndex]
                                        settingsDialog._stylePatch({ colorMode: m, monochrome: (m === "monochrome") })
                                    }
                                }
                                SettingsNumField {
                                    id: tfCustomColor
                                    property bool _userEdited: false
                                    visible: SettingsService.draftStyleMap.colorMode === "custom"
                                    Layout.preferredWidth: 96
                                    placeholderText: "#1B1B1B"
                                    onTextEdited: _userEdited = true
                                    function commitEdit() {
                                        if (!_userEdited) return
                                        _userEdited = false
                                        settingsDialog._stylePatch({ customForegroundHex: text })
                                    }
                                    onEditingFinished: commitEdit()
                                    Binding on text {
                                        value: SettingsService.draftStyleMap.customForegroundHex || "#1B1B1B"
                                        when: !tfCustomColor.activeFocus
                                        restoreMode: Binding.RestoreNone
                                    }
                                }
                                Item { Layout.fillWidth: true }
                            }

                            Label { text: "Carbon Display:" }
                            SettingsCombo {
                                Layout.preferredWidth: 190
                                model: ["Skeletal (hidden)", "Terminal Methyl (CH3)", "Show All Carbons"]
                                readonly property var vals: ["skeletal", "terminal", "all"]
                                currentIndex: Math.max(0, vals.indexOf(SettingsService.draftStyleMap.carbonDisplay || "skeletal"))
                                onActivated: settingsDialog._stylePatch({ carbonDisplay: vals[currentIndex] })
                            }

                            SettingsCheck {
                                text: "Show explicit hydrogens"
                                checked: !!SettingsService.draftStyleMap.showExplicitH
                                onToggled: settingsDialog._stylePatch({ showExplicitH: checked })
                            }
                            SettingsCheck {
                                text: "Show stereo labels (R/S, E/Z)"
                                checked: SettingsService.draftStyleMap.showStereoLabels !== false
                                onToggled: settingsDialog._stylePatch({ showStereoLabels: checked })
                            }
                            SettingsCheck {
                                text: "Show chemical check warning badges (!)"
                                checked: SettingsService.draftStyleMap.showCheckWarningBadges !== false
                                onToggled: settingsDialog._stylePatch({ showCheckWarningBadges: checked })
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }
                }

                // ── Tab 2: Arrows & Brackets ───────────────────────────────
                ColumnLayout {
                    spacing: 8

                    SettingsGroup {
                        Layout.fillWidth: true
                        title: "Reaction Arrows & Plus"
                        GridLayout {
                            anchors.fill: parent
                            columns: 4
                            columnSpacing: 10
                            rowSpacing: 4

                            Label { text: "Arrowhead Length:" }
                            SettingsNumField {
                                id: tfArrowLen
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator { bottom: 1.5; top: 18; decimals: 2 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) settingsDialog._stylePatch({ arrowHeadLengthPt: v })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftStyleMap.arrowHeadLengthPt || 4.5, 2)
                                    when: !tfArrowLen.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "pt" }
                            Item { Layout.fillWidth: true }

                            Label { text: "Arrowhead Half-Width:" }
                            SettingsNumField {
                                id: tfArrowW
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator { bottom: 0.8; top: 10; decimals: 2 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) settingsDialog._stylePatch({ arrowHeadWidthPt: v })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftStyleMap.arrowHeadWidthPt || 2.2, 2)
                                    when: !tfArrowW.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "pt" }
                            Item { Layout.fillWidth: true }

                            Label { text: "Default Head Style:" }
                            SettingsCombo {
                                Layout.preferredWidth: 140
                                model: ["Filled", "Open", "Angled"]
                                readonly property var vals: ["filled", "open", "angled"]
                                currentIndex: Math.max(0, vals.indexOf(SettingsService.draftStyleMap.arrowHeadStyle || "filled"))
                                onActivated: settingsDialog._stylePatch({ arrowHeadStyle: vals[currentIndex] })
                            }
                            Item {}
                            Item { Layout.fillWidth: true }

                            Label { text: "Reaction '+' Half-Size:" }
                            SettingsNumField {
                                id: tfPlusSize
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator { bottom: 2; top: 18; decimals: 2 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) settingsDialog._stylePatch({ rxnPlusSizePt: v })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftStyleMap.rxnPlusSizePt || 4.5, 2)
                                    when: !tfPlusSize.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "pt" }
                            Item { Layout.fillWidth: true }
                        }
                    }

                    SettingsGroup {
                        Layout.fillWidth: true
                        title: "Brackets"
                        GridLayout {
                            anchors.fill: parent
                            columns: 4
                            columnSpacing: 10
                            rowSpacing: 4

                            Label { text: "Lip Ratio (width/height):" }
                            SettingsNumField {
                                id: tfBrLip
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator { bottom: 0.05; top: 0.40; decimals: 2 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) settingsDialog._stylePatch({ bracketLipRatio: v })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftStyleMap.bracketLipRatio || 0.15, 2)
                                    when: !tfBrLip.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "ratio" }
                            Item { Layout.fillWidth: true }

                            Label { text: "Padding:" }
                            SettingsNumField {
                                id: tfBrPad
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator { bottom: 0.5; top: 12; decimals: 2 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) settingsDialog._stylePatch({ bracketPaddingPt: v })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftStyleMap.bracketPaddingPt || 3.0, 2)
                                    when: !tfBrPad.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "pt" }
                            Item { Layout.fillWidth: true }
                        }
                    }

                    Item { Layout.fillHeight: true }
                }

                // ── Tab 3: Page & Grid ─────────────────────────────────────
                ColumnLayout {
                    spacing: 8

                    SettingsGroup {
                        Layout.fillWidth: true
                        title: "Canvas Mode & Paper Preset"
                        GridLayout {
                            anchors.fill: parent
                            columns: 4
                            columnSpacing: 10
                            rowSpacing: 4

                            Label { text: "Canvas Mode:" }
                            SettingsCombo {
                                Layout.preferredWidth: 220
                                model: ["Paged Sheet", "Infinite Canvas (auto-crop export)"]
                                readonly property var vals: ["paged", "infinite"]
                                currentIndex: SettingsService.draftPageMap.canvasMode === "infinite" ? 1 : 0
                                onActivated: settingsDialog._pagePatch({ canvasMode: vals[currentIndex] })
                            }
                            Item {}
                            Item { Layout.fillWidth: true }

                            Label { text: "Paper Preset:" }
                            SettingsCombo {
                                id: cbPaperPreset
                                Layout.preferredWidth: 220
                                model: PageSizes.names()
                                readonly property string basePreset: PageSizes.basePresetFor(SettingsService.draftPageWidth, SettingsService.draftPageHeight)
                                readonly property int targetIndex: basePreset !== "" ? model.indexOf(basePreset) : -1
                                displayText: basePreset !== ""
                                    ? PageSizes.label(SettingsService.draftPageWidth, SettingsService.draftPageHeight)
                                    : ("Custom (" + PageSizes.label(SettingsService.draftPageWidth, SettingsService.draftPageHeight) + ")")
                                Binding {
                                    target: cbPaperPreset
                                    property: "currentIndex"
                                    value: cbPaperPreset.targetIndex
                                    restoreMode: Binding.RestoreNone
                                }
                                onActivated: function(idx) {
                                    if (idx < 0 || idx >= model.length) return
                                    const s = PageSizes.sizeMm(model[idx])
                                    settingsDialog._pagePatch({ widthMm: s.w, heightMm: s.h })
                                    currentIndex = targetIndex
                                }
                            }
                            SettingsBtn {
                                text: "Swap Orientation"
                                onClicked: {
                                    if (!settingsDialog._flushingFields) settingsDialog._flushPendingFields()
                                    settingsDialog._pagePatch({
                                        widthMm: SettingsService.draftPageHeight,
                                        heightMm: SettingsService.draftPageWidth
                                    })
                                }
                            }
                            Item { Layout.fillWidth: true }

                            Label { text: "Width:" }
                            SettingsNumField {
                                id: tfPageWidth
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator { bottom: 10; top: 2000; decimals: 1 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) SettingsService.draftPageWidth = v
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftPageWidth, 1)
                                    when: !tfPageWidth.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "mm" }
                            Item { Layout.fillWidth: true }

                            Label { text: "Height:" }
                            SettingsNumField {
                                id: tfPageHeight
                                property bool _userEdited: false
                                Layout.preferredWidth: 96
                                validator: DoubleValidator { bottom: 10; top: 2000; decimals: 1 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) SettingsService.draftPageHeight = v
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftPageHeight, 1)
                                    when: !tfPageHeight.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "mm" }
                            Item { Layout.fillWidth: true }
                        }
                    }

                    SettingsGroup {
                        Layout.fillWidth: true
                        title: "Margins"
                        GridLayout {
                            anchors.fill: parent
                            columns: 7
                            columnSpacing: 8
                            rowSpacing: 4
                            Label { text: "Left:" }
                            SettingsNumField {
                                id: tfMarginLeft
                                property bool _userEdited: false
                                Layout.preferredWidth: 80
                                validator: DoubleValidator { bottom: 0; top: 150; decimals: 1 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) SettingsService.draftMarginLeft = v
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftMarginLeft, 1)
                                    when: !tfMarginLeft.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "mm"; Layout.rightMargin: 16 }
                            Label { text: "Right:" }
                            SettingsNumField {
                                id: tfMarginRight
                                property bool _userEdited: false
                                Layout.preferredWidth: 80
                                validator: DoubleValidator { bottom: 0; top: 150; decimals: 1 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) SettingsService.draftMarginRight = v
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftMarginRight, 1)
                                    when: !tfMarginRight.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "mm" }
                            Item { Layout.fillWidth: true }

                            Label { text: "Top:" }
                            SettingsNumField {
                                id: tfMarginTop
                                property bool _userEdited: false
                                Layout.preferredWidth: 80
                                validator: DoubleValidator { bottom: 0; top: 150; decimals: 1 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) SettingsService.draftMarginTop = v
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftMarginTop, 1)
                                    when: !tfMarginTop.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "mm"; Layout.rightMargin: 16 }
                            Label { text: "Bottom:" }
                            SettingsNumField {
                                id: tfMarginBottom
                                property bool _userEdited: false
                                Layout.preferredWidth: 80
                                validator: DoubleValidator { bottom: 0; top: 150; decimals: 1 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) SettingsService.draftMarginBottom = v
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftMarginBottom, 1)
                                    when: !tfMarginBottom.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "mm" }
                            Item { Layout.fillWidth: true }
                        }
                    }

                    SettingsGroup {
                        Layout.fillWidth: true
                        title: "Grid & Snap"
                        RowLayout {
                            anchors.fill: parent
                            spacing: 12
                            SettingsCheck {
                                text: "Show grid"
                                checked: !!SettingsService.draftPageMap.gridVisible
                                onToggled: settingsDialog._pagePatch({ gridVisible: checked })
                            }
                            SettingsCheck {
                                text: "Snap to grid"
                                checked: !!SettingsService.draftPageMap.snapToGrid
                                onToggled: settingsDialog._pagePatch({ snapToGrid: checked })
                            }
                            Label { text: "Spacing:" }
                            SettingsNumField {
                                id: tfGridSpacing
                                property bool _userEdited: false
                                Layout.preferredWidth: 72
                                validator: DoubleValidator { bottom: 0.5; top: 50; decimals: 1 }
                                onTextEdited: _userEdited = true
                                function commitEdit() {
                                    if (!_userEdited) return
                                    _userEdited = false
                                    if (acceptableInput) {
                                        const v = settingsDialog._parseNum(text)
                                        if (Number.isFinite(v)) settingsDialog._pagePatch({ gridSpacingMm: v })
                                    }
                                }
                                onEditingFinished: commitEdit()
                                Binding on text {
                                    value: settingsDialog._fmtFixed(SettingsService.draftPageMap.gridSpacingMm || 5.0, 1)
                                    when: !tfGridSpacing.activeFocus
                                    restoreMode: Binding.RestoreNone
                                }
                            }
                            Label { text: "mm" }
                            Item { Layout.fillWidth: true }
                        }
                    }

                    Item { Layout.fillHeight: true }
                }

                // ── Tab 4: Presets ─────────────────────────────────────────
                ColumnLayout {
                    spacing: 8

                    SettingsGroup {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        title: "Style Presets"

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 6

                            ListView {
                                id: presetList
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                spacing: 2
                                model: SettingsService.getPresets()
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                                delegate: ItemDelegate {
                                    required property int index
                                    required property var modelData
                                    width: presetList.width - 10
                                    topPadding: 4
                                    bottomPadding: 4
                                    leftPadding: 8
                                    rightPadding: 8
                                    contentItem: RowLayout {
                                        spacing: 8
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 1
                                            Label {
                                                text: modelData.name + (modelData.isBuiltIn ? " (Built-in)" : "") + (modelData.isDefault ? " ★ Default" : "")
                                                font.weight: modelData.isDefault ? Font.DemiBold : Font.Normal
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            }
                                            Label {
                                                text: (modelData.provenance || "") + " · " + Number(modelData.bondLengthPt || 0).toFixed(2) + " pt"
                                                font.pixelSize: 11
                                                color: Theme.textSecondary
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            }
                                        }
                                        Button {
                                            text: "Set Default"
                                            implicitHeight: 24
                                            topPadding: 2
                                            bottomPadding: 2
                                            visible: !modelData.isDefault
                                            onClicked: SettingsService.defaultNewDocumentPreset = modelData.name
                                        }
                                        Button {
                                            text: "Delete"
                                            implicitHeight: 24
                                            topPadding: 2
                                            bottomPadding: 2
                                            visible: !modelData.isBuiltIn
                                            onClicked: SettingsService.deletePreset(index)
                                        }
                                    }
                                    onClicked: SettingsService.loadPreset(index)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                SettingsNumField {
                                    id: presetNameField
                                    Layout.fillWidth: true
                                    placeholderText: "New custom preset name..."
                                    Keys.onReturnPressed: savePresetButton.clicked()
                                }
                                SettingsBtn {
                                    id: savePresetButton
                                    text: "Save Preset"
                                    onClicked: {
                                        if (!settingsDialog._flushingFields) settingsDialog._flushPendingFields()
                                        const name = presetNameField.text.trim()
                                        if (name !== "" && SettingsService.savePreset(name)) {
                                            presetNameField.text = ""
                                        }
                                    }
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        SettingsBtn {
                            text: "Import .qtsstyle.json…"
                            onClicked: importStyleDialog.open()
                        }
                        SettingsBtn {
                            text: "Import ChemDraw Style…"
                            onClicked: importChemDrawStyleDialog.open()
                        }
                        SettingsBtn {
                            text: "Export .qtsstyle.json…"
                            onClicked: {
                                if (!settingsDialog._flushingFields) settingsDialog._flushPendingFields()
                                exportStyleDialog.open()
                            }
                        }
                        Item { Layout.fillWidth: true }
                        SettingsBtn {
                            text: "Reset to Struct Defaults"
                            onClicked: SettingsService.resetDraftToDefaults()
                        }
                    }
                }
            }
        }
    }

    FileDialog {
        id: importStyleDialog
        title: "Import Style Preset"
        nameFilters: ["QtSketch Style (*.qtsstyle.json *.json)"]
        fileMode: FileDialog.OpenFile
        onAccepted: SettingsService.importStyleFromFile(selectedFile, true)
    }

    FileDialog {
        id: importChemDrawStyleDialog
        title: "Import ChemDraw Style"
        nameFilters: ["ChemDraw Style (*.cdxml *.cds *.cdx)", "All Files (*)"]
        fileMode: FileDialog.OpenFile
        onAccepted: SettingsService.importChemDrawStyleFromFile(selectedFile, true)
    }

    FileDialog {
        id: exportStyleDialog
        title: "Export Style Preset"
        nameFilters: ["QtSketch Style (*.qtsstyle.json)"]
        defaultSuffix: "qtsstyle.json"
        fileMode: FileDialog.SaveFile
        onAccepted: SettingsService.exportStyleToFile(selectedFile)
    }

    MessageDialog {
        id: presetOverwriteDialog
        title: "Overwrite Preset"
        text: "Preset '" + pendingName + "' already exists. Overwrite?"
        buttons: MessageDialog.Yes | MessageDialog.No
        property string pendingName: ""
        onButtonClicked: function(button) {
            if (button === MessageDialog.Yes) {
                SettingsService.savePreset(pendingName, true)
                pendingName = ""
                presetNameField.text = ""
            }
        }
    }

    MessageDialog {
        id: presetErrorDialog
        title: "Preset Error"
        property string errorText: ""
        text: errorText
        buttons: MessageDialog.Ok
    }

    Connections {
        target: SettingsService
        function onDraftChanged() {
            const u = SettingsService.draftStyleMap ? SettingsService.draftStyleMap.preferredLengthUnit : ""
            if (u) settingsDialog.activeUnit = u
            if (!settingsDialog._flushingFields) {
                settingsDialog._resetEditedFlags()
            }
        }
        function onPresetsChanged() {
            presetList.model = SettingsService.getPresets()
        }
        function onDefaultPresetChanged() {
            presetList.model = SettingsService.getPresets()
        }
        function onPresetOverwritePrompt(name) {
            presetOverwriteDialog.pendingName = name
            presetOverwriteDialog.open()
        }
        function onPresetError(message) {
            presetErrorDialog.errorText = message
            presetErrorDialog.open()
        }
    }
}
