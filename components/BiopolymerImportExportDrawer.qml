import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Sketch.App

Rectangle {
    id: root
    property var sketch: null
    property var bio: sketch ? sketch.bio : null
    property string activeTab: "import" // "import" | "export"
    property string draftText: ""
    property var importPreview: null
    property var exportCap: null
    property string exportText: ""
    property int lastExportRevision: -1
    property int lastExportEditRevision: -1
    property int lastVectorSaveRevision: -1
    property string lastVectorOptionsKey: ""
    property var pendingSourceUrl: ""
    property string statusMessage: ""
    property bool statusIsError: false

    readonly property bool isVectorFormat:
        exportFormatCombo.currentText === "Schematic SVG" ||
        exportFormatCombo.currentText === "Schematic PDF"

    readonly property string currentVectorOptionsKey:
        [vecNumberCheck.checked, vecDirCheck.checked, vecLegendCheck.checked, vecMonoCheck.checked].join(",")

    readonly property bool exportOutdated:
        (lastExportRevision >= 0 && sketch && Math.round(sketch.chemistryRevision) !== lastExportRevision) ||
        (lastExportEditRevision >= 0 && bio && Math.round(bio.exportEditRevision) !== lastExportEditRevision) ||
        (exportFormatCombo.currentText === "Schematic SVG" && lastExportRevision >= 0 && lastVectorOptionsKey !== currentVectorOptionsKey)

    color: Theme.surface
    border.color: Theme.outline
    border.width: 1
    radius: 4
    clip: true
    implicitHeight: drawerCol.implicitHeight + 20

    signal closeRequested()
    signal importedCommitted(string mode, var sourceUrl, int newTabId)

    onSketchChanged: {
        exportText = ""
        if (exportArea) exportArea.text = ""
        lastExportRevision = -1
        lastExportEditRevision = -1
        lastVectorSaveRevision = -1
        lastVectorOptionsKey = ""
        exportCap = null
        statusMessage = ""
        statusIsError = false
        if (activeTab === "export") refreshExportCapability()
        else refreshImportPreview()
    }

    Connections {
        target: root.bio
        function onWorkspaceChanged() {
            if (root.activeTab === "export") root.refreshExportCapability()
        }
        function onDataChanged() {
            if (root.activeTab === "export") root.refreshExportCapability()
        }
    }

    function openTab(tabName) {
        activeTab = (tabName === "export") ? "export" : "import"
        if (activeTab === "import") refreshImportPreview()
        else refreshExportCapability()
    }

    function setDraft(text, formatName, fallbackType, sourceUrl) {
        draftText = text || ""
        draftArea.text = draftText
        pendingSourceUrl = sourceUrl || ""
        if (formatName) {
            const idx = formatCombo.find(formatName)
            if (idx >= 0) formatCombo.currentIndex = idx
        }
        if (fallbackType) {
            const tIdx = typeCombo.find(fallbackType)
            if (tIdx >= 0) typeCombo.currentIndex = tIdx
        }
        openTab("import")
    }

    function refreshImportPreview() {
        if (!bio || draftArea.text.trim().length === 0) {
            importPreview = null
            return
        }
        importPreview = bio.previewImportDraft(
            draftArea.text,
            formatCombo.currentText,
            typeCombo.currentText)
    }

    function refreshExportCapability() {
        if (!bio) {
            exportCap = null
            return
        }
        if (isVectorFormat) {
            const ok = bio.hasBiopolymer && bio.isFullyValid
            exportCap = {
                format: exportFormatCombo.currentText,
                isSupported: ok,
                canExport: ok,
                requiresConfirmation: false,
                status: ok ? "Success" : "Unsupported",
                blockedReasons: ok ? [] : [bio.hasBiopolymer ? "Invalid residue-to-atom mappings" : "No biopolymer chains or residues to export"]
            }
            return
        }
        exportCap = bio.assessExport(exportFormatCombo.currentText)
    }

    function doCommit(mode) {
        if (!bio || !importPreview || !importPreview.canCommit) return
        const res = bio.commitImport(
            draftArea.text,
            formatCombo.currentText,
            typeCombo.currentText,
            mode)
        if (res && res.ok) {
            const committedUrl = pendingSourceUrl
            const newTabId = (res.newTabId !== undefined) ? res.newTabId : -1
            pendingSourceUrl = ""
            statusIsError = false
            statusMessage = (mode === "open_as_new") ? "Imported into new tab." : "Replaced current document."
            importedCommitted(mode, committedUrl, newTabId)
        } else {
            statusIsError = true
            statusMessage = (res && res.error) ? res.error : "Import failed."
        }
    }

    function doExport() {
        if (!bio) return
        if (exportFormatCombo.currentText === "Schematic SVG") {
            const svgRes = bio.previewVectorSvg(vecNumberCheck.checked, vecDirCheck.checked, vecLegendCheck.checked, vecMonoCheck.checked)
            if (svgRes && svgRes.ok) {
                exportText = svgRes.outputText || ""
                exportArea.text = exportText
                lastExportRevision = Math.round(svgRes.documentRevision)
                lastExportEditRevision = (svgRes.editRevision !== undefined) ? Math.round(svgRes.editRevision) : -1
                lastVectorOptionsKey = currentVectorOptionsKey
                statusIsError = false
                statusMessage = "Schematic SVG preview ready."
            } else {
                statusIsError = true
                statusMessage = (svgRes && svgRes.error) ? svgRes.error : "SVG export failed."
            }
            return
        }
        if (exportFormatCombo.currentText === "Schematic PDF") {
            vectorSaveDialog.nameFilters = ["PDF Files (*.pdf)"]
            vectorSaveDialog.open()
            return
        }
        const res = bio.runExport(exportFormatCombo.currentText, simplifyCheck.checked)
        if (res && res.ok) {
            exportText = res.outputText || ""
            exportArea.text = exportText
            lastExportRevision = Math.round(res.documentRevision)
            lastExportEditRevision = (res.editRevision !== undefined) ? Math.round(res.editRevision) : -1
            lastVectorOptionsKey = ""
            statusIsError = false
            statusMessage = exportFormatCombo.currentText + " export ready."
        } else {
            statusIsError = true
            statusMessage = (res && res.error) ? res.error : "Export blocked."
        }
    }

    Flickable {
        id: drawerFlick
        anchors.fill: parent
        anchors.margins: 8
        clip: true
        contentWidth: width
        contentHeight: drawerCol.height
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height

        ScrollBar.vertical: ScrollBar {
            policy: drawerFlick.contentHeight > drawerFlick.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
        }

        ColumnLayout {
            id: drawerCol
            width: drawerFlick.width
            height: Math.max(drawerFlick.height, drawerCol.implicitHeight)
            spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            SegmentedControl {
                model: ["Import", "Export"]
                currentValue: root.activeTab === "import" ? "Import" : "Export"
                onValueSelected: function(val) { root.openTab(val === "Export" ? "export" : "import") }
            }

            Item { Layout.fillWidth: true }

            Rectangle {
                visible: root.activeTab === "export" && root.exportOutdated
                color: "#fff4ce"
                border.color: "#f2c811"
                radius: 3
                implicitHeight: 20
                implicitWidth: outdatedLbl.implicitWidth + 12
                Label {
                    id: outdatedLbl
                    anchors.centerIn: parent
                    text: "Outdated"
                    font.pixelSize: 11
                    color: "#795600"
                }
            }

            Button {
                text: "Close"
                implicitHeight: 24
                font.pixelSize: 11
                onClicked: root.closeRequested()
            }
        }

        // Import view (draft text preserved across format switches)
        ColumnLayout {
            visible: root.activeTab === "import"
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Label { text: "Format:"; font.pixelSize: 11; color: Theme.textSecondary }
                ComboBox {
                    id: formatCombo
                    model: ["Auto-detect", "FASTA", "Sequence", "HELM", "IDT", "AxoLabs"]
                    implicitWidth: 115
                    font.pixelSize: 11
                    onCurrentIndexChanged: root.refreshImportPreview()
                }
                Label { text: "Type:"; font.pixelSize: 11; color: Theme.textSecondary }
                ComboBox {
                    id: typeCombo
                    model: ["Auto", "Peptide", "DNA", "RNA"]
                    implicitWidth: 90
                    font.pixelSize: 11
                    onCurrentIndexChanged: root.refreshImportPreview()
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: "Validate"
                    font.pixelSize: 11
                    onClicked: root.refreshImportPreview()
                }
            }

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 48
                TextArea {
                    id: draftArea
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                    wrapMode: TextArea.Wrap
                    selectByMouse: true
                    placeholderText: ">ChainA\nACDEFGHIK\n>ChainB\nACGT"
                    onTextChanged: {
                        root.draftText = text
                        root.refreshImportPreview()
                    }
                }
            }

            Label {
                visible: !!root.importPreview
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                font.pixelSize: 11
                color: (root.importPreview && root.importPreview.canCommit) ? Theme.textPrimary : "#a4262c"
                text: {
                    if (!root.importPreview) return ""
                    const p = root.importPreview
                    let s = "Detected " + p.detectedFormat + " \u2022 " + p.chainCount + " chain(s), " + p.residueCount + " residue(s)"
                    if (p.commitBlocked) s += " \u2022 Blocked"
                    return s
                }
            }

            ListView {
                visible: root.importPreview && root.importPreview.issues && root.importPreview.issues.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(72, count * 20)
                Layout.minimumHeight: Math.min(72, count * 20)
                clip: true
                model: root.importPreview ? root.importPreview.issues : []
                delegate: Label {
                    required property var modelData
                    width: ListView.view ? ListView.view.width : 200
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    color: modelData.blocksCommit ? "#a4262c" : "#8a6d3b"
                    text: (modelData.line >= 1 ? ("L" + modelData.line + ":C" + modelData.column + " ") : "") + modelData.message
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Item { Layout.fillWidth: true }
                Button {
                    text: "Open in New Tab"
                    font.pixelSize: 11
                    enabled: !!(root.importPreview && root.importPreview.canCommit)
                    onClicked: root.doCommit("open_as_new")
                }
                Button {
                    text: "Replace Current"
                    font.pixelSize: 11
                    enabled: !!(root.importPreview && root.importPreview.canCommit)
                    onClicked: root.doCommit("replace")
                }
            }
        }

        // Export view (capability-guarded)
        ColumnLayout {
            visible: root.activeTab === "export"
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Label { text: "Format:"; font.pixelSize: 11; color: Theme.textSecondary }
                ComboBox {
                    id: exportFormatCombo
                    model: ["FASTA", "Sequence", "HELM", "IDT", "AxoLabs", "Schematic SVG", "Schematic PDF"]
                    implicitWidth: 132
                    font.pixelSize: 11
                    onCurrentIndexChanged: {
                        simplifyCheck.checked = false
                        root.exportText = ""
                        exportArea.text = ""
                        root.lastExportRevision = -1
                        root.lastExportEditRevision = -1
                        root.lastVectorOptionsKey = ""
                        root.refreshExportCapability()
                    }
                }
                Label {
                    font.pixelSize: 11
                    font.bold: true
                    color: {
                        if (!root.exportCap) return Theme.textSecondary
                        if (root.exportCap.status === "Success") return Theme.success
                        if (root.exportCap.status === "ConversionRequired") return Theme.caution
                        return Theme.error
                    }
                    text: root.exportCap ? root.exportCap.status : ""
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: exportFormatCombo.currentText === "Schematic PDF" ? "Save PDF\u2026" : "Generate"
                    font.pixelSize: 11
                    enabled: !!(root.exportCap && root.exportCap.isSupported && (!root.exportCap.requiresConfirmation || simplifyCheck.checked))
                    onClicked: root.doExport()
                }
                Button {
                    text: "Save File\u2026"
                    font.pixelSize: 11
                    visible: root.isVectorFormat
                    enabled: !!(root.exportCap && root.exportCap.isSupported)
                    onClicked: {
                        if (exportFormatCombo.currentText === "Schematic PDF") {
                            vectorSaveDialog.nameFilters = ["PDF Files (*.pdf)"]
                        } else {
                            vectorSaveDialog.nameFilters = ["SVG Files (*.svg)"]
                        }
                        vectorSaveDialog.open()
                    }
                }
                Button {
                    text: "Copy"
                    font.pixelSize: 11
                    enabled: exportArea.text.length > 0
                    onClicked: {
                        if (root.sketch) root.sketch.setOsClipboardText(exportArea.text)
                        root.statusIsError = false
                        root.statusMessage = "Copied to clipboard."
                    }
                }
            }

            RowLayout {
                visible: root.isVectorFormat
                Layout.fillWidth: true
                spacing: 8
                CheckBox { id: vecNumberCheck; text: "Numbering"; checked: true; font.pixelSize: 11 }
                CheckBox { id: vecDirCheck; text: "Direction"; checked: true; font.pixelSize: 11 }
                CheckBox { id: vecLegendCheck; text: "Legend"; checked: true; font.pixelSize: 11 }
                CheckBox { id: vecMonoCheck; text: "Monochrome"; checked: false; font.pixelSize: 11 }
            }

            FileDialog {
                id: vectorSaveDialog
                fileMode: FileDialog.SaveFile
                title: "Export Biopolymer Schematic"
                nameFilters: ["SVG Files (*.svg)", "PDF Files (*.pdf)"]
                onAccepted: {
                    if (!root.bio) return
                    const fmt = exportFormatCombo.currentText === "Schematic PDF" ? "pdf" : "svg"
                    const res = root.bio.exportVectorToFile(
                        selectedFile, fmt,
                        vecNumberCheck.checked, vecDirCheck.checked,
                        vecLegendCheck.checked, vecMonoCheck.checked)
                    if (res && res.ok) {
                        root.lastVectorSaveRevision = Math.round(res.documentRevision)
                        root.statusIsError = false
                        root.statusMessage = "Saved " + fmt.toUpperCase() + " (" + res.byteCount + " bytes)."
                    } else {
                        root.statusIsError = true
                        root.statusMessage = (res && res.error) ? res.error : "Save failed."
                    }
                }
            }

            Label {
                visible: root.exportCap && root.exportCap.blockedReasons && root.exportCap.blockedReasons.length > 0
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                font.pixelSize: 11
                color: "#a4262c"
                text: root.exportCap && root.exportCap.blockedReasons ? root.exportCap.blockedReasons.join("; ") : ""
            }

            CheckBox {
                id: simplifyCheck
                visible: !!(root.exportCap && root.exportCap.requiresConfirmation)
                text: "Confirm lossy simplification for export"
                font.pixelSize: 11
            }

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 48
                TextArea {
                    id: exportArea
                    readOnly: true
                    selectByMouse: true
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                    wrapMode: TextArea.Wrap
                    placeholderText: "Generated export appears here."
                }
            }
        }

        Label {
            visible: root.statusMessage.length > 0
            Layout.fillWidth: true
            font.pixelSize: 11
            color: root.statusIsError ? Theme.error : Theme.textSecondary
            text: root.statusMessage
            elide: Text.ElideRight
        }
        }
    }
}
