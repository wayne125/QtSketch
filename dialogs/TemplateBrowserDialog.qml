pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Sketch.App

TaskDialog {
    id: root
    title: "Template Window"
    width: Math.min(960, parent ? Math.max(720, parent.width - 56) : 960)
    height: Math.min(640, parent ? Math.max(480, parent.height - 64) : 640)
    standardButtons: Dialog.Close

    property var win: null
    property var sketch: null
    property string currentTool: ""
    property string activeCategoryId: "builtin:fg"

    signal templateSelected(string toolId)

    property var _catalog: ({})
    property var _categories: []
    property var _filteredItems: []
    property var _savedItems: []
    property var _retainedSavedKeys: []
    property int _totalBundledCount: 0

    Connections {
        target: DocumentManager
        function onTemplateLibraryReloaded() {
            root._catalog = ({})
            if (root.visible) root.refreshCatalog()
        }
    }

    function _categoryIdForNameOrId(raw) {
        if (!raw || raw.length === 0) return ""
        if (raw.startsWith("builtin:") || raw.startsWith("lib:")) return raw
        if (raw === "All Templates") return "builtin:all"
        if (raw === "Functional Groups") return "builtin:fg"
        if (raw === "Salts & Solvents") return "builtin:ss"
        if (raw === "Saved Templates") return "builtin:saved"
        return "lib:" + raw
    }

    function openCategory(categoryName) {
        const mapped = _categoryIdForNameOrId(categoryName)
        if (mapped.length > 0) {
            root.activeCategoryId = mapped
        }
        searchField.text = ""
        refreshCatalog()
        open()
    }

    function refreshCatalog() {
        const sk = root.sketch || (root.win ? root.win.activeSketch : null)
        if (!sk) return
        const cat = sk.getTemplateCatalog() || {}
        root._catalog = cat

        const fgs = cat.functionalGroups || []
        const libs = cat.libraryItems || []
        const libGroups = cat.libraryGroups || []
        const salts = cat.saltsAndSolvents || []
        const saved = (root.win && root.win._userTemplates) ? root.win._userTemplates : []

        const groupCounts = Object.create(null)
        for (let i = 0; i < libs.length; ++i) {
            const g = libs[i].category || "Other"
            groupCounts[g] = (groupCounts[g] || 0) + 1
        }

        const totalAll = fgs.length + libs.length + salts.length + saved.length
        root._totalBundledCount = totalAll

        const cats = []
        cats.push({ id: "builtin:all", name: "All Templates", count: totalAll })
        cats.push({ id: "builtin:fg", name: "Functional Groups", count: fgs.length })
        for (let j = 0; j < libGroups.length; ++j) {
            const lg = libGroups[j]
            cats.push({ id: "lib:" + lg, name: lg, count: groupCounts[lg] || 0 })
        }
        cats.push({ id: "builtin:ss", name: "Salts & Solvents", count: salts.length })
        cats.push({ id: "builtin:saved", name: "Saved Templates", count: saved.length })
        root._categories = cats

        let foundActive = false
        for (let k = 0; k < cats.length; ++k) {
            if (cats[k].id === root.activeCategoryId) {
                foundActive = true
                break
            }
        }
        if (!foundActive) {
            root.activeCategoryId = "builtin:fg"
        }

        _rebuildSavedItems()
        rebuildFilteredItems()
    }

    function _releaseSavedKeys() {
        if (root._retainedSavedKeys.length > 0) {
            DocumentManager.releaseTransientDepictions(root._retainedSavedKeys)
            root._retainedSavedKeys = []
        }
    }

    function _rebuildSavedItems() {
        const nextItems = []
        const nextKeys = []
        const saved = (root.win && root.win._userTemplates) ? root.win._userTemplates : []
        for (let i = 0; i < saved.length; ++i) {
            const entry = saved[i]
            if (!entry) continue
            const nm = entry.name || ("Template " + (i + 1))
            const key = entry.data ? DocumentManager.retainTransientDepiction(entry.data) : ""
            if (key) nextKeys.push(key)
            nextItems.push({
                label: nm,
                displayName: nm,
                category: "Saved Templates",
                isSavedUserTemplate: true,
                toolId: "USER_" + i,
                imgKey: key,
                userIndex: i
            })
        }
        const prevKeys = root._retainedSavedKeys
        root._retainedSavedKeys = nextKeys
        root._savedItems = nextItems
        if (prevKeys.length > 0) {
            DocumentManager.releaseTransientDepictions(prevKeys)
        }
    }

    function rebuildFilteredItems() {
        const cat = root._catalog || {}
        const fgs = cat.functionalGroups || []
        const libs = cat.libraryItems || []
        const salts = cat.saltsAndSolvents || []
        const saved = root._savedItems

        const query = searchField.text.trim().toLowerCase()
        const searchAll = query.length > 0 && searchAllCheck.checked
        const activeId = root.activeCategoryId

        let pool = []
        if (searchAll || activeId === "builtin:all") {
            pool = fgs.concat(libs, salts, saved)
        } else if (activeId === "builtin:fg") {
            pool = fgs
        } else if (activeId === "builtin:ss") {
            pool = salts
        } else if (activeId === "builtin:saved") {
            pool = saved
        } else if (activeId.startsWith("lib:")) {
            const groupName = activeId.substring(4)
            for (let i = 0; i < libs.length; ++i) {
                if ((libs[i].category || "Other") === groupName) {
                    pool.push(libs[i])
                }
            }
        }

        if (query.length === 0) {
            root._filteredItems = pool
            return
        }

        const matched = []
        for (let j = 0; j < pool.length; ++j) {
            const it = pool[j]
            const disp = (it.displayName || "").toLowerCase()
            const raw = (it.label || "").toLowerCase()
            const grp = (it.category || "").toLowerCase()
            if (disp.indexOf(query) !== -1 || raw.indexOf(query) !== -1 || (searchAll && grp.indexOf(query) !== -1)) {
                matched.push(it)
            }
        }
        root._filteredItems = matched
    }

    function deleteSavedTemplate(deletedIdx) {
        if (!root.win || !root.win._userTemplates) return
        if (deletedIdx < 0 || deletedIdx >= root.win._userTemplates.length) return
        if (root.currentTool.indexOf("USER_") === 0) {
            const activeIdx = parseInt(root.currentTool.substring(5), 10)
            if (activeIdx === deletedIdx) {
                root.templateSelected("SELECT")
            } else if (activeIdx > deletedIdx) {
                root.templateSelected("USER_" + (activeIdx - 1))
            }
        }
        root.win._userTemplates.splice(deletedIdx, 1)
        root.win.saveUserTemplates()
        const tmp = root.win._userTemplates
        root.win._userTemplates = []
        root.win._userTemplates = tmp
        root.refreshCatalog()
    }

    onOpened: {
        refreshCatalog()
        searchField.forceActiveFocus()
    }

    onClosed: {
        root._filteredItems = []
        root._savedItems = []
        root._releaseSavedKeys()
    }

    Component.onDestruction: root._releaseSavedKeys()

    Connections {
        target: root.win
        ignoreUnknownSignals: true
        function on_UserTemplatesChanged() {
            if (root.opened) root.refreshCatalog()
        }
    }

    ColumnLayout {
        width: parent.width
        height: parent.height
        spacing: 8

        // Top toolbar strip
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            TextField {
                id: searchField
                Layout.preferredWidth: 280
                implicitHeight: 28
                topPadding: 3
                bottomPadding: 3
                placeholderText: "Search templates (e.g. Alanine, Boc, Indole, THF)…"
                font.pixelSize: Theme.fontSizeBody
                onTextChanged: root.rebuildFilteredItems()
                Keys.onEscapePressed: (event) => {
                    if (text.length > 0) {
                        text = ""
                        event.accepted = true
                    } else {
                        event.accepted = false
                    }
                }
            }

            CheckBox {
                id: searchAllCheck
                visible: searchField.text.trim().length > 0
                checked: true
                implicitHeight: 24
                topPadding: 1
                bottomPadding: 1
                text: "Search all categories"
                font.pixelSize: Theme.fontSizeLabel
                onToggled: root.rebuildFilteredItems()
            }

            RowLayout {
                visible: root.activeCategoryId === "builtin:fg" && searchField.text.trim().length === 0
                spacing: 6
                Label {
                    text: "Insert as:"
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSizeLabel
                }
                SegmentedControl {
                    model: ["Full structure", "Shortcut"]
                    currentValue: AppController.fgFullStructure ? "Full structure" : "Shortcut"
                    onValueSelected: (value) => {
                        AppController.fgFullStructure = (value === "Full structure")
                    }
                }
            }

            Item { Layout.fillWidth: true }

            Label {
                text: root._filteredItems.length + (root._filteredItems.length === 1 ? " template" : " templates")
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSizeLabel
            }

            Button {
                text: "Save Selection as Template…"
                implicitHeight: 28
                topPadding: 3
                bottomPadding: 3
                visible: !!root.win
                onClicked: {
                    if (root.win) root.win.saveSelectionAsTemplate()
                }
            }
        }

        // Two-pane body: Left category list + Right responsive structure card grid
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            // Left Category Sidebar
            Rectangle {
                Layout.preferredWidth: 210
                Layout.fillHeight: true
                radius: 6
                color: Theme.paneBackground
                border.color: Theme.outline
                border.width: 1
                clip: true

                ListView {
                    id: categoryList
                    anchors.fill: parent
                    anchors.margins: 4
                    clip: true
                    spacing: 2
                    model: root._categories
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: ItemDelegate {
                        id: catRow
                        required property var modelData
                        required property int index
                        width: categoryList.width
                        height: 30
                        hoverEnabled: true

                        readonly property bool isCurrent: root.activeCategoryId === modelData.id &&
                                                          !(searchField.text.trim().length > 0 && searchAllCheck.checked)

                        background: Rectangle {
                            radius: 4
                            color: catRow.isCurrent
                                   ? (Theme.isDark ? "#2D333B" : "#E8F1FB")
                                   : (catRow.hovered ? Theme.hover : "transparent")

                            Rectangle {
                                visible: catRow.isCurrent
                                width: 3
                                height: 16
                                radius: 1.5
                                anchors.left: parent.left
                                anchors.leftMargin: 2
                                anchors.verticalCenter: parent.verticalCenter
                                color: Theme.accent
                            }
                        }

                        contentItem: RowLayout {
                            spacing: 6
                            Text {
                                Layout.fillWidth: true
                                Layout.leftMargin: 8
                                text: catRow.modelData.name
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontSizeBody
                                font.weight: catRow.isCurrent ? Font.DemiBold : Font.Normal
                                color: catRow.isCurrent ? Theme.textPrimary : Theme.textSecondary
                                verticalAlignment: Text.AlignVCenter
                            }
                            Rectangle {
                                radius: 9
                                color: Theme.isDark ? "#333842" : "#E4E7EB"
                                implicitWidth: Math.max(24, countLbl.implicitWidth + 10)
                                implicitHeight: 18
                                Text {
                                    id: countLbl
                                    anchors.centerIn: parent
                                    text: String(catRow.modelData.count)
                                    textFormat: Text.PlainText
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 10
                                    color: Theme.textSecondary
                                }
                            }
                        }

                        onClicked: {
                            root.activeCategoryId = modelData.id
                            if (searchField.text.trim().length > 0 && searchAllCheck.checked) {
                                searchAllCheck.checked = false
                            }
                            root.rebuildFilteredItems()
                        }
                    }
                }
            }

            // Right Structure Depiction Grid
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 6
                color: Theme.isDark ? "#1E1E1E" : "#F8F9FA"
                border.color: Theme.outline
                border.width: 1
                clip: true

                StatusPlaceholder {
                    anchors.centerIn: parent
                    visible: templateGrid.count === 0
                    mode: "empty"
                    message: root.activeCategoryId === "builtin:saved" && searchField.text.trim().length === 0
                             ? "No saved user templates yet"
                             : "No matching templates"
                    detail: root.activeCategoryId === "builtin:saved" && searchField.text.trim().length === 0
                            ? "Select a structure on the canvas and click \"Save Selection as Template…\"."
                            : "No templates match \"" + searchField.text.trim() + "\"."
                }

                GridView {
                    id: templateGrid
                    anchors.fill: parent
                    anchors.margins: 8
                    clip: true
                    readonly property int columns: Math.max(3, Math.floor((width - 8) / 142))
                    cellWidth: Math.floor((width - 8) / columns)
                    cellHeight: 128
                    cacheBuffer: 640
                    model: root._filteredItems
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: Item {
                        id: cellWrap
                        required property var modelData
                        required property int index
                        width: templateGrid.cellWidth
                        height: templateGrid.cellHeight

                        ThumbnailGridItem {
                            anchors.fill: parent
                            anchors.margins: 4
                            label: cellWrap.modelData.displayName || cellWrap.modelData.label || ""
                            subtitle: (searchField.text.trim().length > 0 && searchAllCheck.checked)
                                      ? (cellWrap.modelData.category || "")
                                      : ""
                            imgKey: cellWrap.modelData.imgKey || ""
                            selected: root.currentTool === cellWrap.modelData.toolId
                            deletable: !!cellWrap.modelData.isSavedUserTemplate
                            onClicked: {
                                root.templateSelected(cellWrap.modelData.toolId)
                                root.close()
                            }
                            onDeleteRequested: {
                                if (cellWrap.modelData.userIndex !== undefined) {
                                    root.deleteSavedTemplate(cellWrap.modelData.userIndex)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
