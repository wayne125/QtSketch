pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Templates as T
import "../components"
import ".."

TaskDialog {
    id: root
    required property var win
    property int currentCategory: 0

    title: "Application Options"
    width: 824
    height: 560
    standardButtons: Dialog.NoButton

    component OptCheck: CheckBox {
        implicitHeight: 24
        topPadding: 1
        bottomPadding: 1
    }
    component OptCombo: ComboBox {
        Layout.fillWidth: true
        Layout.maximumWidth: 270
        implicitHeight: 28
        topPadding: 3
        bottomPadding: 3
    }
    component OptSpin: SpinBox {
        implicitHeight: 28
        topPadding: 3
        bottomPadding: 3
    }
    component OptBtn: Button {
        implicitHeight: 28
        topPadding: 3
        bottomPadding: 3
    }

    function resetCategoryScroll() {
        if (optScroll && optScroll.contentItem) {
            optScroll.contentItem.contentY = 0
            optScroll.contentItem.contentX = 0
        }
    }

    onCurrentCategoryChanged: resetCategoryScroll()

    function syncControlsFromService() {
        themeModeCombo.currentIndex = _indexOf(themeModeCombo.values, AppPreferencesService.themeMode)
        whitePaperCheck.checked = AppPreferencesService.keepCanvasPaperWhiteInDarkMode
        densityCombo.currentIndex = AppPreferencesService.compactDensity ? 1 : 0
        ribbonModeCombo.currentIndex = _indexOf(ribbonModeCombo.values, AppPreferencesService.defaultRibbonMode)
        startupCombo.currentIndex = _indexOf(startupCombo.values, AppPreferencesService.startupBehavior)
        reducedMotionCheck.checked = AppPreferencesService.reducedMotion
        showRulersCheck.checked = AppPreferencesService.defaultShowRulers
        showGridCheck.checked = AppPreferencesService.defaultShowGrid
        showPageFrameCheck.checked = AppPreferencesService.defaultShowPageFrame
        showInspectorCheck.checked = AppPreferencesService.defaultShowInspector

        const names = SettingsService.presetNames
        const pIdx = names.indexOf(SettingsService.defaultNewDocumentPreset)
        defaultPresetCombo.currentIndex = pIdx >= 0 ? pIdx : 0
        fgPlacementCombo.currentIndex = AppPreferencesService.defaultFgExpanded ? 0 : 1
        undoStepsSpin.value = AppPreferencesService.undoMaxSteps
        undoMemorySpin.value = AppPreferencesService.undoMaxMemoryMiB
        wheelModeCombo.currentIndex = _indexOf(wheelModeCombo.values, AppPreferencesService.wheelMode)
        wheelZoomSlider.value = AppPreferencesService.wheelZoomFactor
        snapRadiusSpin.value = AppPreferencesService.atomSnapRadiusPx
        validationModeCombo.currentIndex = _indexOf(validationModeCombo.values, AppPreferencesService.validationMode)
        checkValenceBox.checked = AppPreferencesService.checkValence
        checkStereoBox.checked = AppPreferencesService.checkStereo
        checkOverlapAtomsBox.checked = AppPreferencesService.checkOverlapAtoms
        checkOverlapBondsBox.checked = AppPreferencesService.checkOverlapBonds
        checkRadicalsBox.checked = AppPreferencesService.checkRadicals
        checkQueryRGroupsBox.checked = AppPreferencesService.checkQueryRGroups

        autosaveCombo.currentIndex = _indexOf(autosaveCombo.values, AppPreferencesService.crashRecoveryIntervalSec)
        autoSaveInPlaceCheck.checked = AppPreferencesService.autoSaveSavedFilesInPlace
        templatesDirField.text = AppPreferencesService.customTemplatesDir
        monomerKetField.text = AppPreferencesService.customMonomerKetPath
        pngDpiCombo.currentIndex = _indexOf(pngDpiCombo.values, AppPreferencesService.exportPngDpi)
        pngBgCombo.currentIndex = _indexOf(pngBgCombo.values, AppPreferencesService.exportPngBackground)
        cropMarginSpin.value = Math.round(AppPreferencesService.exportCropMarginPt)
        clipPngCheck.checked = AppPreferencesService.clipboardCopyPng
        clipSvgCheck.checked = AppPreferencesService.clipboardCopySvg
        clipMolCheck.checked = AppPreferencesService.clipboardCopyMolfile
        clipSmilesCheck.checked = AppPreferencesService.clipboardCopySmiles

        strictOfflineCheck.checked = AppPreferencesService.strictOfflineMode
        allowPubChemCheck.checked = !AppPreferencesService.strictOfflineMode && AppPreferencesService.allowPubChemNameLookup
    }

    onOpened: {
        root.syncControlsFromService()
        root.resetCategoryScroll()
    }
    onClosed: shortcutOptionsPane.cancelRecording()

    Connections {
        target: AppPreferencesService
        function onPreferencesReloaded() { root.syncControlsFromService() }
        function onCustomTemplatesDirChanged() {
            if (!templatesDirField.activeFocus) templatesDirField.text = AppPreferencesService.customTemplatesDir
        }
        function onCustomMonomerKetPathChanged() {
            if (!monomerKetField.activeFocus) monomerKetField.text = AppPreferencesService.customMonomerKetPath
        }
        function onStrictOfflineModeChanged() {
            strictOfflineCheck.checked = AppPreferencesService.strictOfflineMode
            allowPubChemCheck.checked = !AppPreferencesService.strictOfflineMode && AppPreferencesService.allowPubChemNameLookup
        }
        function onAllowPubChemNameLookupChanged() {
            allowPubChemCheck.checked = !AppPreferencesService.strictOfflineMode && AppPreferencesService.allowPubChemNameLookup
        }
        function onDefaultStylePresetChanged() {
            if (AppPreferencesService.defaultStylePreset && SettingsService.hasPreset(AppPreferencesService.defaultStylePreset)
                    && SettingsService.defaultNewDocumentPreset !== AppPreferencesService.defaultStylePreset) {
                SettingsService.defaultNewDocumentPreset = AppPreferencesService.defaultStylePreset
            }
            const names = SettingsService.presetNames
            const pIdx = names.indexOf(SettingsService.defaultNewDocumentPreset)
            defaultPresetCombo.currentIndex = pIdx >= 0 ? pIdx : 0
        }
    }

    function openCategory(idx) {
        currentCategory = Math.max(0, Math.min(4, idx !== undefined ? idx : 0))
        open()
    }

    readonly property var _categories: [
        { label: "General & Appearance", glyph: Theme.icon(0xE771, 0xF03D8) },
        { label: "Editing & Chemistry", glyph: Theme.icon(0xE70F, 0xF03EB) },
        { label: "Files & Export", glyph: Theme.icon(0xE8B7, 0xF024B) },
        { label: "Privacy & Network", glyph: Theme.icon(0xE72E, 0xF033E) },
        { label: "Keyboard Shortcuts", glyph: Theme.icon(0xE765, 0xF030C) }
    ]

    function _indexOf(arr, value) {
        for (let i = 0; i < arr.length; ++i) {
            if (arr[i] === value) return i
        }
        return 0
    }

    // Writes the staged undo limits. When they would drop undo steps from open documents, asks first.
    function applyUndoLimits(confirmed) {
        const steps = undoStepsSpin.value
        const mib = undoMemorySpin.value
        if (!confirmed) {
            const lost = DocumentManager.undoEntriesLostWithLimits(steps, mib)
            if (lost > 0) {
                undoTrimConfirmDialog.lostEntries = lost
                undoTrimConfirmDialog.open()
                return
            }
        }
        AppPreferencesService.undoMaxSteps = steps
        AppPreferencesService.undoMaxMemoryMiB = mib
    }

    MessageDialog {
        id: undoTrimConfirmDialog
        property int lostEntries: 0
        title: "Lower Undo Limits"
        text: "The new undo limits drop " + lostEntries + " undo/redo step"
              + (lostEntries === 1 ? "" : "s") + " from open documents. This cannot be undone. Apply them?"
        buttons: MessageDialog.Yes | MessageDialog.Cancel
        onButtonClicked: (button) => {
            if (button === MessageDialog.Yes) root.applyUndoLimits(true)
        }
    }

    function _showError(msg) {
        if (root.win && root.win.messageDialogsGroup && root.win.messageDialogsGroup.workerErrorDialog) {
            root.win.messageDialogsGroup.workerErrorDialog.errorText = msg
            root.win.messageDialogsGroup.workerErrorDialog.severe = false
            root.win.messageDialogsGroup.workerErrorDialog.open()
        }
    }

    FileDialog {
        id: exportPrefsDialog
        title: "Export Application Options"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: ["QtSketch Options (*.json)"]
        onAccepted: {
            if (root.win) root.win.suppressPrefsErrorPopup = true
            const ok = AppPreferencesService.exportPreferencesToFile(selectedFile)
            if (root.win) root.win.suppressPrefsErrorPopup = false
            if (!ok) {
                root._showError(AppPreferencesService.lastError || "Could not export application options.")
            }
        }
    }

    FileDialog {
        id: importPrefsDialog
        title: "Import Application Options"
        fileMode: FileDialog.OpenFile
        nameFilters: ["QtSketch Options (*.json)", "All files (*)"]
        onAccepted: {
            if (root.win) root.win.suppressPrefsErrorPopup = true
            const ok = AppPreferencesService.importPreferencesFromFile(selectedFile)
            if (root.win) root.win.suppressPrefsErrorPopup = false
            if (!ok) {
                root._showError(AppPreferencesService.lastError || "Could not import application options.")
            }
        }
    }

    FolderDialog {
        id: templatesFolderDialog
        title: "Select Custom Templates Folder"
        onAccepted: AppPreferencesService.customTemplatesDir = AppPreferencesService.urlToLocalPath(selectedFolder)
    }

    FileDialog {
        id: monomerKetDialog
        title: "Select Custom Monomer Library (.ket)"
        fileMode: FileDialog.OpenFile
        nameFilters: ["KET Monomer Library (*.ket)", "All files (*)"]
        onAccepted: AppPreferencesService.customMonomerKetPath = AppPreferencesService.urlToLocalPath(selectedFile)
    }

    MessageDialog {
        id: resetConfirmDialog
        title: "Reset Application Options"
        text: "Reset all application preferences (appearance, startup, autosave, export defaults, library paths, privacy, and keyboard shortcuts) back to factory defaults? Open documents' undo histories may also be trimmed to the default limits (200 steps / 64 MiB)."
        buttons: MessageDialog.Yes | MessageDialog.Cancel
        onButtonClicked: (button) => {
            if (button === MessageDialog.Yes) {
                AppPreferencesService.resetToFactoryDefaults()
                if (!ShortcutRegistry.resetAllToDefaultProfile()) {
                    root._showError(ShortcutRegistry.lastError || "Could not reset keyboard shortcuts.")
                }
                SettingsService.defaultNewDocumentPreset = "ACD/ChemSketch"
                if (root.win && root.win.uiSettings) {
                    root.win.uiSettings.allowPubChemNameLookup = false
                    root.win.uiSettings.compactDensityV2 = false
                    root.win.uiSettings.ribbonMode = "classic"
                    root.win.uiSettings.ribbonCollapsed = false
                    root.win.uiSettings.panelState = "docked"
                    root.win.uiSettings.fgFullStructure = true
                }
                AppController.fgFullStructure = true
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            // Left category rail
            Rectangle {
                Layout.preferredWidth: 206
                Layout.fillHeight: true
                radius: Theme.radiusSurface
                color: Theme.paneBackground
                border.color: Theme.outline
                border.width: 1

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 6
                    spacing: 2

                    Repeater {
                        model: root._categories
                        delegate: T.AbstractButton {
                            id: navBtn
                            required property var modelData
                            required property int index
                            readonly property bool selected: root.currentCategory === index
                            Layout.fillWidth: true
                            implicitHeight: 32
                            hoverEnabled: true
                            focusPolicy: Qt.TabFocus
                            Accessible.role: Accessible.PageTab
                            Accessible.name: modelData.label
                            Accessible.checkable: true
                            Accessible.checked: navBtn.selected
                            onClicked: root.currentCategory = index
                            Keys.onReturnPressed: clicked()
                            Keys.onEnterPressed: clicked()
                            Keys.onSpacePressed: clicked()

                            background: Rectangle {
                                radius: Theme.radiusControl
                                color: navBtn.selected ? Theme.selected : (navBtn.hovered ? Theme.hover : "transparent")

                                Rectangle {
                                    visible: navBtn.selected
                                    width: 3
                                    height: 16
                                    radius: 1
                                    color: Theme.accent
                                    anchors {
                                        left: parent.left
                                        leftMargin: 2
                                        verticalCenter: parent.verticalCenter
                                    }
                                }
                            }

                            contentItem: RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 8
                                spacing: 8
                                Text {
                                    text: navBtn.modelData.glyph
                                    font { family: Theme.fontIcons; pixelSize: 13 }
                                    color: navBtn.selected ? Theme.accent : Theme.textSecondary
                                }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: navBtn.modelData.label
                                    elide: Text.ElideRight
                                    color: navBtn.selected ? Theme.textPrimary : Theme.textSecondary
                                    font {
                                        family: Theme.fontFamily
                                        pixelSize: Theme.fontSizeBody
                                        weight: navBtn.selected ? Font.DemiBold : Font.Normal
                                    }
                                }
                            }

                            FocusRing {
                                anchors.fill: parent
                                visible: navBtn.activeFocus
                                radius: Theme.radiusControl
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }
                }
            }

            // Right category content stack
            ScrollView {
                id: optScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                implicitHeight: 0
                clip: true
                contentWidth: width
                readonly property Item activePage: (root.currentCategory >= 0 && root.currentCategory < optStack.children.length)
                    ? optStack.children[root.currentCategory]
                    : null
                readonly property real pageImplicitHeight: (activePage && root.currentCategory !== 4)
                    ? activePage.implicitHeight
                    : 0
                contentHeight: pageImplicitHeight
                ScrollBar.vertical.policy: ScrollBar.AsNeeded

                StackLayout {
                    id: optStack
                    width: Math.max(0, optScroll.width - 10)
                    height: Math.max(optScroll.height, optScroll.pageImplicitHeight)
                    currentIndex: root.currentCategory

                    // ── Category 0: General & Appearance ─────────────────────
                    ColumnLayout {
                        spacing: 6

                        Text {
                            text: "General & Appearance"
                            color: Theme.textPrimary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeHeadline; weight: Font.DemiBold }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            rowSpacing: 5
                            columnSpacing: 12

                            Label { text: "Theme Mode:" }
                            OptCombo {
                                id: themeModeCombo
                                readonly property var values: ["light", "dark", "system"]
                                model: ["Light", "Dark", "System (follow OS)"]
                                currentIndex: root._indexOf(values, AppPreferencesService.themeMode)
                                onActivated: AppPreferencesService.themeMode = values[currentIndex]
                            }

                            Item { Layout.preferredWidth: 1 }
                            OptCheck {
                                id: whitePaperCheck
                                Layout.fillWidth: true
                                text: "Keep canvas paper white in Dark Mode"
                                checked: AppPreferencesService.keepCanvasPaperWhiteInDarkMode
                                onToggled: AppPreferencesService.keepCanvasPaperWhiteInDarkMode = checked
                            }

                            Label { text: "UI Density:" }
                            OptCombo {
                                id: densityCombo
                                model: ["Standard", "Compact"]
                                currentIndex: AppPreferencesService.compactDensity ? 1 : 0
                                onActivated: {
                                    const nextCompact = (currentIndex === 1)
                                    AppPreferencesService.compactDensity = nextCompact
                                    if (root.win && root.win.uiSettings) root.win.uiSettings.compactDensityV2 = nextCompact
                                }
                            }

                            Label { text: "Default Ribbon Mode:" }
                            OptCombo {
                                id: ribbonModeCombo
                                readonly property var values: ["classic", "simplified", "minimized"]
                                model: ["Classic Ribbon", "Single-Line Ribbon", "Show Tabs Only"]
                                currentIndex: root._indexOf(values, AppPreferencesService.defaultRibbonMode)
                                onActivated: {
                                    const mode = values[currentIndex]
                                    AppPreferencesService.defaultRibbonMode = mode
                                    if (root.win) root.win.setRibbonMode(mode)
                                }
                            }

                            Label { text: "Startup Behavior:" }
                            OptCombo {
                                id: startupCombo
                                readonly property var values: ["blank", "restore"]
                                model: ["New Blank Tab", "Restore Previous Session Tabs"]
                                currentIndex: root._indexOf(values, AppPreferencesService.startupBehavior)
                                onActivated: AppPreferencesService.startupBehavior = values[currentIndex]
                            }
                        }

                        OptCheck {
                            id: reducedMotionCheck
                            text: "Reduced motion (minimize UI animations)"
                            checked: AppPreferencesService.reducedMotion
                            onToggled: AppPreferencesService.reducedMotion = checked
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.topMargin: 2; Layout.bottomMargin: 2; color: Theme.outline }

                        Text {
                            text: "Default Workspace Overlays (New Tabs)"
                            color: Theme.textPrimary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeBody; weight: Font.DemiBold }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            rowSpacing: 2
                            columnSpacing: 16

                            OptCheck {
                                id: showRulersCheck
                                text: "Show Rulers"
                                checked: AppPreferencesService.defaultShowRulers
                                onToggled: AppPreferencesService.defaultShowRulers = checked
                            }
                            OptCheck {
                                id: showGridCheck
                                text: "Show Grid"
                                checked: AppPreferencesService.defaultShowGrid
                                onToggled: AppPreferencesService.defaultShowGrid = checked
                            }
                            OptCheck {
                                id: showPageFrameCheck
                                text: "Show Page Frame (Paged Mode)"
                                checked: AppPreferencesService.defaultShowPageFrame
                                onToggled: AppPreferencesService.defaultShowPageFrame = checked
                            }
                            OptCheck {
                                id: showInspectorCheck
                                text: "Show Properties Pane"
                                checked: AppPreferencesService.defaultShowInspector
                                onToggled: {
                                    AppPreferencesService.defaultShowInspector = checked
                                    if (root.win && root.win.uiSettings) {
                                        root.win.uiSettings.panelState = checked ? "docked" : "collapsed"
                                    }
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.topMargin: 2
                            wrapMode: Text.WordWrap
                            textFormat: Text.PlainText
                            text: "Exports (PDF, SVG, PNG, Copy as Image) always render publication black/standard-CPK strokes on a white or transparent background regardless of Dark Mode."
                            color: Theme.textSecondary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                        }

                        Item { Layout.fillHeight: true }
                    }

                    // ── Category 1: Editing & Chemistry ──────────────────────
                    ColumnLayout {
                        spacing: 6

                        Text {
                            text: "Editing & Chemistry"
                            color: Theme.textPrimary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeHeadline; weight: Font.DemiBold }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            rowSpacing: 5
                            columnSpacing: 12

                            Label { text: "Default Style Preset (Ctrl+N):" }
                            OptCombo {
                                id: defaultPresetCombo
                                model: SettingsService.presetNames
                                currentIndex: {
                                    const names = SettingsService.presetNames
                                    const idx = names.indexOf(SettingsService.defaultNewDocumentPreset)
                                    return idx >= 0 ? idx : 0
                                }
                                onActivated: {
                                    const chosen = model[currentIndex]
                                    SettingsService.defaultNewDocumentPreset = chosen
                                    AppPreferencesService.defaultStylePreset = chosen
                                    AppPreferencesService.newDocColorModeOverride = ""
                                }
                            }

                            Label { text: "Functional Group Placement:" }
                            OptCombo {
                                id: fgPlacementCombo
                                model: ["Expanded (full structure)", "Contracted (abbreviation)"]
                                currentIndex: AppPreferencesService.defaultFgExpanded ? 0 : 1
                                onActivated: {
                                    const expanded = (currentIndex === 0)
                                    AppPreferencesService.defaultFgExpanded = expanded
                                    AppController.fgFullStructure = expanded
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: AppPreferencesService.newDocColorModeOverride === "monochrome"
                            wrapMode: Text.WordWrap
                            textFormat: Text.PlainText
                            text: "Migrated color override: new documents currently default to Monochrome to preserve your previous CPK setting. Choosing a style preset above resets this override."
                            color: Theme.caution
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.topMargin: 2; Layout.bottomMargin: 2; color: Theme.outline }

                        Text {
                            text: "Undo History Budget"
                            color: Theme.textPrimary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeBody; weight: Font.DemiBold }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            rowSpacing: 5
                            columnSpacing: 12

                            // Staged: lowering a limit trims every open document's undo history for
                            // good, so the values apply only on Apply (with a confirmation when they trim).
                            Label { text: "Max Undo Steps (25\u2013500):" }
                            OptSpin {
                                id: undoStepsSpin
                                from: 25
                                to: 500
                                stepSize: 25
                                value: AppPreferencesService.undoMaxSteps
                            }

                            Label { text: "Memory Budget (MiB, 16\u2013256):" }
                            OptSpin {
                                id: undoMemorySpin
                                from: 16
                                to: 256
                                stepSize: 16
                                value: AppPreferencesService.undoMaxMemoryMiB
                            }

                            Item { Layout.preferredWidth: 1 }
                            RowLayout {
                                spacing: 6
                                OptBtn {
                                    id: applyUndoLimitsButton
                                    text: "Apply Undo Limits"
                                    enabled: undoStepsSpin.value !== AppPreferencesService.undoMaxSteps
                                             || undoMemorySpin.value !== AppPreferencesService.undoMaxMemoryMiB
                                    onClicked: root.applyUndoLimits(false)
                                }
                                OptBtn {
                                    text: "Revert"
                                    enabled: applyUndoLimitsButton.enabled
                                    onClicked: {
                                        undoStepsSpin.value = AppPreferencesService.undoMaxSteps
                                        undoMemorySpin.value = AppPreferencesService.undoMaxMemoryMiB
                                    }
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.topMargin: 2; Layout.bottomMargin: 2; color: Theme.outline }

                        Text {
                            text: "Canvas Navigation & Snapping"
                            color: Theme.textPrimary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeBody; weight: Font.DemiBold }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            rowSpacing: 5
                            columnSpacing: 12

                            Label { text: "Mouse Wheel Mode:" }
                            OptCombo {
                                id: wheelModeCombo
                                readonly property var values: ["zoom", "pan"]
                                model: ["Wheel zooms at cursor", "Ctrl+Wheel zooms, Wheel pans"]
                                currentIndex: root._indexOf(values, AppPreferencesService.wheelMode)
                                onActivated: AppPreferencesService.wheelMode = values[currentIndex]
                            }

                            Label { text: "Zoom Speed Factor:" }
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.maximumWidth: 270
                                spacing: 8
                                Slider {
                                    id: wheelZoomSlider
                                    Layout.fillWidth: true
                                    from: 1.05
                                    to: 1.35
                                    stepSize: 0.01
                                    value: AppPreferencesService.wheelZoomFactor
                                    onMoved: AppPreferencesService.wheelZoomFactor = value
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.preferredWidth: 42
                                    text: wheelZoomSlider.value.toFixed(2) + "\u00D7"
                                    color: Theme.textSecondary
                                    font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                }
                            }

                            Label { text: "Magnetic Atom-Snap Radius (px):" }
                            OptSpin {
                                id: snapRadiusSpin
                                from: 6
                                to: 28
                                stepSize: 1
                                value: AppPreferencesService.atomSnapRadiusPx
                                onValueModified: AppPreferencesService.atomSnapRadiusPx = value
                            }
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.topMargin: 2; Layout.bottomMargin: 2; color: Theme.outline }

                        Text {
                            text: "Chemical Validation"
                            color: Theme.textPrimary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeBody; weight: Font.DemiBold }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            rowSpacing: 5
                            columnSpacing: 12

                            Label { text: "Validation Mode:" }
                            OptCombo {
                                id: validationModeCombo
                                readonly property var values: ["live", "on_demand"]
                                model: ["Live While Drawing", "On Validate Click Only"]
                                currentIndex: root._indexOf(values, AppPreferencesService.validationMode)
                                onActivated: AppPreferencesService.validationMode = values[currentIndex]
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            rowSpacing: 2
                            columnSpacing: 16

                            OptCheck {
                                id: checkValenceBox
                                text: "Valence"
                                checked: AppPreferencesService.checkValence
                                onToggled: AppPreferencesService.checkValence = checked
                            }
                            OptCheck {
                                id: checkStereoBox
                                text: "Stereo / Chirality"
                                checked: AppPreferencesService.checkStereo
                                onToggled: AppPreferencesService.checkStereo = checked
                            }
                            OptCheck {
                                id: checkOverlapAtomsBox
                                text: "Overlapping Atoms"
                                checked: AppPreferencesService.checkOverlapAtoms
                                onToggled: AppPreferencesService.checkOverlapAtoms = checked
                            }
                            OptCheck {
                                id: checkOverlapBondsBox
                                text: "Overlapping Bonds"
                                checked: AppPreferencesService.checkOverlapBonds
                                onToggled: AppPreferencesService.checkOverlapBonds = checked
                            }
                            OptCheck {
                                id: checkRadicalsBox
                                text: "Radicals"
                                checked: AppPreferencesService.checkRadicals
                                onToggled: AppPreferencesService.checkRadicals = checked
                            }
                            OptCheck {
                                id: checkQueryRGroupsBox
                                text: "Query / Pseudoatoms / R-Groups"
                                checked: AppPreferencesService.checkQueryRGroups
                                onToggled: AppPreferencesService.checkQueryRGroups = checked
                            }
                        }

                        Item { Layout.fillHeight: true }
                    }

                    // ── Category 2: Files & Export ───────────────────────────
                    ColumnLayout {
                        spacing: 6

                        Text {
                            text: "Files & Export"
                            color: Theme.textPrimary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeHeadline; weight: Font.DemiBold }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            rowSpacing: 5
                            columnSpacing: 12

                            Label { text: "Crash-Recovery Autosave:" }
                            OptCombo {
                                id: autosaveCombo
                                readonly property var values: [30, 60, 300, 0]
                                model: ["Every 30 seconds", "Every 1 minute", "Every 5 minutes", "Off"]
                                currentIndex: root._indexOf(values, AppPreferencesService.crashRecoveryIntervalSec)
                                onActivated: AppPreferencesService.crashRecoveryIntervalSec = values[currentIndex]
                            }
                        }

                        OptCheck {
                            id: autoSaveInPlaceCheck
                            text: "Auto-save already-saved .qtsketch files in place"
                            checked: AppPreferencesService.autoSaveSavedFilesInPlace
                            onToggled: AppPreferencesService.autoSaveSavedFilesInPlace = checked
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.topMargin: 2; Layout.bottomMargin: 2; color: Theme.outline }

                        Text {
                            text: "Custom Library Paths"
                            color: Theme.textPrimary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeBody; weight: Font.DemiBold }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Label { text: "User Templates Folder:" }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                TextField {
                                    id: templatesDirField
                                    Layout.fillWidth: true
                                    implicitHeight: 28
                                    topPadding: 3
                                    bottomPadding: 3
                                    placeholderText: "Bundled default"
                                    text: AppPreferencesService.customTemplatesDir
                                    onEditingFinished: AppPreferencesService.customTemplatesDir = text
                                }
                                OptBtn { text: "Browse\u2026"; onClicked: templatesFolderDialog.open() }
                                OptBtn { text: "Reset"; enabled: AppPreferencesService.customTemplatesDir !== ""; onClicked: AppPreferencesService.customTemplatesDir = "" }
                            }
                            Label { text: "Custom Monomer Library (.ket):" }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                TextField {
                                    id: monomerKetField
                                    Layout.fillWidth: true
                                    implicitHeight: 28
                                    topPadding: 3
                                    bottomPadding: 3
                                    placeholderText: "Bundled default monomer_library.ket"
                                    text: AppPreferencesService.customMonomerKetPath
                                    onEditingFinished: AppPreferencesService.customMonomerKetPath = text
                                }
                                OptBtn { text: "Browse\u2026"; onClicked: monomerKetDialog.open() }
                                OptBtn { text: "Reset"; enabled: AppPreferencesService.customMonomerKetPath !== ""; onClicked: AppPreferencesService.customMonomerKetPath = "" }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.topMargin: 2; Layout.bottomMargin: 2; color: Theme.outline }

                        Text {
                            text: "Export Defaults"
                            color: Theme.textPrimary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeBody; weight: Font.DemiBold }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            rowSpacing: 5
                            columnSpacing: 12

                            Label { text: "PNG Resolution (DPI):" }
                            OptCombo {
                                id: pngDpiCombo
                                readonly property var values: [150, 300, 600, 1200]
                                model: ["150 DPI", "300 DPI", "600 DPI", "1200 DPI"]
                                currentIndex: root._indexOf(values, AppPreferencesService.exportPngDpi)
                                onActivated: AppPreferencesService.exportPngDpi = values[currentIndex]
                            }

                            Label { text: "PNG Background:" }
                            OptCombo {
                                id: pngBgCombo
                                readonly property var values: ["white", "transparent"]
                                model: ["White", "Transparent"]
                                currentIndex: root._indexOf(values, AppPreferencesService.exportPngBackground)
                                onActivated: AppPreferencesService.exportPngBackground = values[currentIndex]
                            }

                            Label { text: "Tight-Crop Margin (pt):" }
                            OptSpin {
                                id: cropMarginSpin
                                from: 0
                                to: 36
                                stepSize: 1
                                value: Math.round(AppPreferencesService.exportCropMarginPt)
                                onValueModified: AppPreferencesService.exportCropMarginPt = value
                            }
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.topMargin: 2; Layout.bottomMargin: 2; color: Theme.outline }

                        Text {
                            text: "Clipboard Copy Formats (Ctrl+C)"
                            color: Theme.textPrimary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeBody; weight: Font.DemiBold }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            rowSpacing: 2
                            columnSpacing: 16

                            OptCheck {
                                id: clipPngCheck
                                text: "PNG (high-DPI image)"
                                checked: AppPreferencesService.clipboardCopyPng
                                onToggled: AppPreferencesService.clipboardCopyPng = checked
                            }
                            OptCheck {
                                id: clipSvgCheck
                                text: "SVG (vector graphic)"
                                checked: AppPreferencesService.clipboardCopySvg
                                onToggled: AppPreferencesService.clipboardCopySvg = checked
                            }
                            OptCheck {
                                id: clipMolCheck
                                text: "Molfile (V2000/V3000)"
                                checked: AppPreferencesService.clipboardCopyMolfile
                                onToggled: AppPreferencesService.clipboardCopyMolfile = checked
                            }
                            OptCheck {
                                id: clipSmilesCheck
                                text: "SMILES (plain text)"
                                checked: AppPreferencesService.clipboardCopySmiles
                                onToggled: AppPreferencesService.clipboardCopySmiles = checked
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            textFormat: Text.PlainText
                            text: "Internal lossless QtSketch data is always included so pasting back into QtSketch preserves exact coordinates, S-groups, and annotations."
                            color: Theme.textSecondary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                        }

                        Item { Layout.fillHeight: true }
                    }

                    // ── Category 3: Privacy & Network ────────────────────────
                    ColumnLayout {
                        spacing: 6

                        Text {
                            text: "Privacy & Network"
                            color: Theme.textPrimary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeHeadline; weight: Font.DemiBold }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: offlineCardCol.implicitHeight + 16
                            radius: Theme.radiusSurface
                            color: AppPreferencesService.strictOfflineMode ? Theme.accentLight : Theme.paneBackground
                            border.color: AppPreferencesService.strictOfflineMode ? Theme.accent : Theme.outline
                            border.width: 1

                            ColumnLayout {
                                id: offlineCardCol
                                anchors.fill: parent
                                anchors.margins: 8
                                spacing: 4

                                OptCheck {
                                    id: strictOfflineCheck
                                    text: "Strict Offline Mode (block all outbound HTTP requests)"
                                    checked: AppPreferencesService.strictOfflineMode
                                    onToggled: AppPreferencesService.strictOfflineMode = checked
                                }

                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    textFormat: Text.PlainText
                                    text: "When enabled, QtSketch enforces offline-only operation inside the C++ service layer. Online PubChem lookup is blocked even if previously enabled, and a lock badge appears in the status bar."
                                    color: Theme.textSecondary
                                    font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                                }
                            }
                        }

                        OptCheck {
                            id: allowPubChemCheck
                            text: "Allow online PubChem fallback in Name \u2192 Structure"
                            enabled: !AppPreferencesService.strictOfflineMode
                            checked: !AppPreferencesService.strictOfflineMode && AppPreferencesService.allowPubChemNameLookup
                            onToggled: {
                                AppPreferencesService.allowPubChemNameLookup = checked
                                if (root.win && root.win.uiSettings) root.win.uiSettings.allowPubChemNameLookup = checked
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: AppPreferencesService.strictOfflineMode
                            wrapMode: Text.WordWrap
                            textFormat: Text.PlainText
                            text: "Disabled by Strict Offline Mode."
                            color: Theme.caution
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                        }

                        Item { Layout.fillHeight: true }
                    }

                    // ── Category 4: Keyboard Shortcuts ───────────────────────
                    ShortcutOptionsPane {
                        id: shortcutOptionsPane
                        win: root.win
                    }
                }
            }
        }

        // Footer bar
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            OptBtn {
                text: "Import Options\u2026"
                onClicked: importPrefsDialog.open()
            }
            OptBtn {
                text: "Export Options\u2026"
                onClicked: exportPrefsDialog.open()
            }
            OptBtn {
                text: "Reset Defaults"
                onClicked: resetConfirmDialog.open()
            }
            Item { Layout.fillWidth: true }
            OptBtn {
                text: "Close"
                highlighted: true
                implicitWidth: 84
                onClicked: root.close()
            }
        }
    }
}
