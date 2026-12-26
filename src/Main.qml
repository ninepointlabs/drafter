import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1180
    height: 760
    minimumWidth: 820
    minimumHeight: 540
    visible: true
    title: backend.currentFile.length > 0
           ? (backend.dirty ? "• " : "") + backend.currentFile + " — Drafter"
           : qsTr("Drafter")
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    // 0 = none, 1 = metadata, 2 = history
    property int rightDrawer: 0
    property bool syncLock: false

    function syncMetaFields() {
        const m = backend.meta
        const sync = function(field, val) {
            const next = val || ""
            if (field.text !== next)
                field.text = next
        }
        sync(metaTitleField, m.title)
        sync(metaDateField, m.date)
        sync(metaUpdatedField, m.updated)
        sync(metaTagsField, m.tags)
        sync(metaSummaryField, m.summary)
        sync(metaImageField, m.image)
        sync(metaSlugField, m.slug)
        sync(metaUrlField, m.url)
        sync(metaLayoutField, m.layout)
        sync(metaWeightField, m.weight)
        const isDraft = m.draft === true
        if (metaDraftCheck.checked !== isDraft)
            metaDraftCheck.checked = isDraft
    }

    function syncPublishFields() {
        const blogIdx = Math.max(0, backend.blogs.indexOf(backend.targetBlog))
        if (publishBlogBox.currentIndex !== blogIdx)
            publishBlogBox.currentIndex = blogIdx
        const kindIdx = backend.targetKind === "pages" ? 1 : 0
        if (publishKindBox.currentIndex !== kindIdx)
            publishKindBox.currentIndex = kindIdx
        if (publishSlugField.text !== backend.targetSlug)
            publishSlugField.text = backend.targetSlug
    }

    function syncProviderBox() {
        const idx = Math.max(0, backend.aiProviders.indexOf(backend.aiProvider))
        if (providerBox.currentIndex !== idx)
            providerBox.currentIndex = idx
    }

    Component.onCompleted: {
        syncMetaFields()
        syncPublishFields()
        syncProviderBox()
    }

    // Keep editor TextArea synchronized with backend changes (open, restore, AI stream)
    // without breaking cursor position during normal typing.
    Connections {
        target: backend
        function onEditorBodyChanged() {
            if (editor.text !== backend.editorBody) {
                win.syncLock = true
                const pos = editor.cursorPosition
                editor.text = backend.editorBody
                editor.cursorPosition = Math.min(pos, editor.text.length)
                win.syncLock = false
            }
        }
        function onCurrentFileChanged() {
            win.syncLock = true
            editor.text = backend.editorBody
            editor.cursorPosition = 0
            win.syncLock = false
            win.syncMetaFields()
            win.syncPublishFields()
        }
        function onMetaChanged() { win.syncMetaFields() }
        function onPublishTargetChanged() { win.syncPublishFields() }
        function onBlogsChanged() { win.syncPublishFields() }
        function onAiProviderChanged() { win.syncProviderBox() }
        function onAiProvidersChanged() { win.syncProviderBox() }
    }

    // Editor shortcuts use Ctrl/F-keys so typing works uninterrupted.
    Shortcut { sequence: "Ctrl+N"; onActivated: newDocDialog.open() }
    Shortcut { sequence: "Ctrl+S"; enabled: backend.currentFile.length > 0; onActivated: backend.saveDocument() }
    Shortcut { sequence: "Ctrl+M"; onActivated: win.rightDrawer = (win.rightDrawer === 1 ? 0 : 1) }
    Shortcut { sequence: "Ctrl+H"; onActivated: win.rightDrawer = (win.rightDrawer === 2 ? 0 : 2) }
    Shortcut { sequence: "Ctrl+P"; enabled: backend.currentFile.length > 0; onActivated: publishDialog.open() }
    Shortcut { sequence: "Ctrl+K"; onActivated: aiPromptField.forceActiveFocus() }
    Shortcut { sequence: "Ctrl+,"; onActivated: settingsDialog.open() }
    Shortcut { sequences: ["F1", "Ctrl+?"]; onActivated: helpPopup.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Top toolbar
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                color: theme.colors.lighter_background || theme.background

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 8

                    Label {
                        text: qsTr("Drafter")
                        font.bold: true
                        font.pixelSize: 15
                    }

                    Rectangle {
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 20
                        color: theme.colors.selection || theme.foreground
                        opacity: 0.5
                    }

                    Label {
                        objectName: "currentFileLabel"
                        Layout.fillWidth: true
                        text: backend.currentFile.length > 0
                              ? (backend.dirty ? "• " : "") + backend.currentFile
                              : qsTr("No document open")
                        elide: Text.ElideRight
                        color: theme.colors.dark_foreground || theme.foreground
                    }

                    Button {
                        objectName: "newButton"
                        text: qsTr("New")
                        flat: true
                        Material.roundedScale: theme.radius
                        onClicked: newDocDialog.open()
                    }

                    Button {
                        objectName: "saveButton"
                        text: qsTr("Save")
                        flat: true
                        enabled: backend.currentFile.length > 0
                        Material.roundedScale: theme.radius
                        onClicked: backend.saveDocument()
                    }

                    Button {
                        id: metaToggle
                        objectName: "metaToggle"
                        text: qsTr("Meta")
                        flat: true
                        checked: win.rightDrawer === 1
                        highlighted: win.rightDrawer === 1
                        Material.roundedScale: theme.radius
                        onClicked: win.rightDrawer = (win.rightDrawer === 1 ? 0 : 1)
                        contentItem: Label {
                            text: metaToggle.text
                            color: metaToggle.highlighted ? theme.accentForeground : theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }

                    Button {
                        id: historyToggle
                        objectName: "historyToggle"
                        text: qsTr("Versions")
                        flat: true
                        checked: win.rightDrawer === 2
                        highlighted: win.rightDrawer === 2
                        Material.roundedScale: theme.radius
                        onClicked: win.rightDrawer = (win.rightDrawer === 2 ? 0 : 2)
                        contentItem: Label {
                            text: historyToggle.text
                            color: historyToggle.highlighted ? theme.accentForeground : theme.foreground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }

                    Button {
                        id: publishButton
                        objectName: "publishButton"
                        text: qsTr("Publish")
                        enabled: backend.currentFile.length > 0
                        onClicked: publishDialog.open()
                        background: Rectangle {
                            radius: theme.radius
                            color: publishButton.enabled ? theme.accent : (theme.colors.selection || theme.foreground)
                            opacity: publishButton.enabled ? (publishButton.down ? 0.85 : 1.0) : 0.35
                        }
                        contentItem: Label {
                            text: publishButton.text
                            color: publishButton.enabled ? theme.accentForeground : theme.foreground
                            opacity: publishButton.enabled ? 1.0 : 0.6
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            leftPadding: 10
                            rightPadding: 10
                        }
                    }

                    Button {
                        objectName: "settingsButton"
                        text: qsTr("Keys")
                        flat: true
                        Material.roundedScale: theme.radius
                        onClicked: settingsDialog.open()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: theme.colors.selection || theme.foreground
                opacity: 0.4
            }

            // Main workspace row: document sidebar | editor + AI bar | optional right drawer
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Left sidebar: documents in ~/Writing
                Rectangle {
                    Layout.preferredWidth: 220
                    Layout.fillHeight: true
                    color: theme.colors.lighter_background || theme.background

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 6

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Drafts")
                            font.pixelSize: 12
                            font.bold: true
                            leftPadding: 6
                            color: theme.colors.muted || theme.foreground
                        }

                        Label {
                            Layout.fillWidth: true
                            visible: backend.documents.length === 0
                            text: qsTr("Press Ctrl+N to start a draft")
                            wrapMode: Text.Wrap
                            horizontalAlignment: Text.AlignHCenter
                            color: theme.colors.muted || theme.foreground
                            font.pixelSize: 12
                            topPadding: 16
                            padding: 8
                        }

                        ListView {
                            id: docList
                            objectName: "docList"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: backend.documents.length > 0
                            clip: true
                            spacing: 2
                            model: backend.documents
                            delegate: Rectangle {
                                required property string modelData
                                width: ListView.view.width
                                height: 36
                                radius: Math.min(4, theme.radius)
                                color: modelData === backend.currentFile
                                       ? (theme.colors.selection || theme.accent)
                                       : "transparent"

                                Label {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    verticalAlignment: Text.AlignVCenter
                                    text: modelData
                                    elide: Text.ElideRight
                                    font.pixelSize: 13
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: backend.openDocument(modelData)
                                }
                            }
                        }

                        Item {
                            Layout.fillHeight: true
                            visible: backend.documents.length === 0
                        }
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    color: theme.colors.selection || theme.foreground
                    opacity: 0.4
                }

                // Center: Editor + AI review banner + AI prompt bar
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0

                    // Inline AI review banner shown when a streaming edit completes
                    Rectangle {
                        objectName: "aiReviewBanner"
                        Layout.fillWidth: true
                        Layout.preferredHeight: visible ? 44 : 0
                        visible: backend.aiPendingReview
                        color: theme.colors.selection || theme.background

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 10

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("AI edit applied — keep this version or revert?")
                                elide: Text.ElideRight
                            }

                            Button {
                                objectName: "revertAiButton"
                                text: qsTr("Revert")
                                flat: true
                                Material.roundedScale: theme.radius
                                onClicked: backend.revertAiEdit()
                            }

                            Button {
                                id: keepAiButton
                                objectName: "keepAiButton"
                                text: qsTr("Keep")
                                highlighted: true
                                Material.roundedScale: theme.radius
                                onClicked: backend.keepAiEdit()
                                contentItem: Label {
                                    text: keepAiButton.text
                                    color: theme.accentForeground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    leftPadding: 6
                                    rightPadding: 6
                                }
                            }
                        }
                    }

                    // Editor area
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ScrollView {
                            anchors.fill: parent
                            visible: backend.currentFile.length > 0
                            clip: true

                            TextArea {
                                id: editor
                                objectName: "editor"
                                text: backend.editorBody
                                wrapMode: TextEdit.Wrap
                                readOnly: backend.aiBusy
                                font.family: "monospace"
                                font.pixelSize: 15
                                leftPadding: 28
                                rightPadding: 28
                                topPadding: 22
                                bottomPadding: 22
                                background: null
                                placeholderText: qsTr("Write in Markdown…")
                                onTextChanged: {
                                    if (!win.syncLock && !backend.aiBusy) {
                                        backend.editorBody = text
                                    }
                                }
                            }
                        }

                        // Empty state when no document is open
                        ColumnLayout {
                            anchors.centerIn: parent
                            visible: backend.currentFile.length === 0
                            spacing: 12

                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("No draft selected")
                                font.pixelSize: 20
                                color: theme.colors.muted || theme.foreground
                            }

                            Button {
                                id: createEmptyButton
                                text: qsTr("Create draft")
                                Layout.alignment: Qt.AlignHCenter
                                implicitWidth: 140
                                implicitHeight: 38
                                onClicked: newDocDialog.open()
                                background: Rectangle {
                                    radius: theme.radius
                                    color: theme.accent
                                    opacity: createEmptyButton.down ? 0.85 : 1.0
                                }
                                contentItem: Label {
                                    text: createEmptyButton.text
                                    color: theme.accentForeground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    font.bold: true
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        color: theme.colors.selection || theme.foreground
                        opacity: 0.4
                    }

                    // Bottom AI editing bar
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 56
                        color: theme.colors.lighter_background || theme.background

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 8

                            ComboBox {
                                id: providerBox
                                objectName: "providerBox"
                                Layout.preferredWidth: 140
                                model: backend.aiProviders
                                onActivated: backend.aiProvider = currentText
                            }

                            TextField {
                                id: aiPromptField
                                objectName: "aiPromptField"
                                Layout.fillWidth: true
                                placeholderText: qsTr("Ask AI to edit this draft (Ctrl+K)…")
                                enabled: !backend.aiBusy && backend.currentFile.length > 0
                                onAccepted: {
                                    if (text.trim().length > 0) {
                                        backend.runAi(text)
                                        text = ""
                                    }
                                }
                            }

                            Button {
                                id: aiRunButton
                                objectName: "aiRunButton"
                                text: backend.aiBusy ? qsTr("Stop") : qsTr("Apply")
                                enabled: backend.aiBusy || (backend.currentFile.length > 0 && aiPromptField.text.trim().length > 0)
                                onClicked: {
                                    if (backend.aiBusy) {
                                        backend.cancelAi()
                                    } else {
                                        backend.runAi(aiPromptField.text)
                                        aiPromptField.text = ""
                                    }
                                }
                                background: Rectangle {
                                    radius: theme.radius
                                    color: (aiRunButton.enabled && !backend.aiBusy)
                                           ? theme.accent
                                           : (theme.colors.selection || theme.foreground)
                                    opacity: aiRunButton.enabled ? (aiRunButton.down ? 0.85 : 1.0) : 0.35
                                }
                                contentItem: Label {
                                    text: aiRunButton.text
                                    color: (aiRunButton.enabled && !backend.aiBusy)
                                           ? theme.accentForeground
                                           : theme.foreground
                                    opacity: aiRunButton.enabled ? 1.0 : 0.6
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    leftPadding: 10
                                    rightPadding: 10
                                }
                            }
                        }
                    }
                }

                // Right drawer divider
                Rectangle {
                    Layout.preferredWidth: win.rightDrawer === 0 ? 0 : 1
                    Layout.fillHeight: true
                    visible: win.rightDrawer !== 0
                    color: theme.colors.selection || theme.foreground
                    opacity: 0.4
                }

                // Right drawer: StackLayout for Metadata (index 0) and Versions (index 1)
                Rectangle {
                    Layout.preferredWidth: win.rightDrawer === 0 ? 0 : 300
                    Layout.fillHeight: true
                    visible: win.rightDrawer !== 0
                    color: theme.colors.lighter_background || theme.background

                    StackLayout {
                        anchors.fill: parent
                        currentIndex: win.rightDrawer === 2 ? 1 : 0

                        // Metadata drawer (folderblog front matter)
                        Item {
                            ScrollView {
                                anchors.fill: parent
                                anchors.margins: 12
                                clip: true

                                ColumnLayout {
                                    width: parent.availableWidth
                                    spacing: 10

                                    Label {
                                        text: qsTr("folderblog metadata")
                                        font.bold: true
                                        font.pixelSize: 13
                                    }

                                    TextField {
                                        id: metaTitleField
                                        objectName: "metaTitleField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Title")
                                        onTextEdited: backend.setMetaField("title", text)
                                    }

                                    TextField {
                                        id: metaDateField
                                        objectName: "metaDateField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Date (YYYY-MM-DD)")
                                        onTextEdited: backend.setMetaField("date", text)
                                    }

                                    TextField {
                                        id: metaUpdatedField
                                        objectName: "metaUpdatedField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Updated (YYYY-MM-DD)")
                                        onTextEdited: backend.setMetaField("updated", text)
                                    }

                                    TextField {
                                        id: metaTagsField
                                        objectName: "metaTagsField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Tags (comma separated)")
                                        onTextEdited: backend.setMetaField("tags", text)
                                    }

                                    TextField {
                                        id: metaSummaryField
                                        objectName: "metaSummaryField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Summary")
                                        onTextEdited: backend.setMetaField("summary", text)
                                    }

                                    TextField {
                                        id: metaImageField
                                        objectName: "metaImageField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Image (cover.jpg or URL)")
                                        onTextEdited: backend.setMetaField("image", text)
                                    }

                                    TextField {
                                        id: metaSlugField
                                        objectName: "metaSlugField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Slug")
                                        onTextEdited: backend.setMetaField("slug", text)
                                    }

                                    TextField {
                                        id: metaUrlField
                                        objectName: "metaUrlField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("URL override")
                                        onTextEdited: backend.setMetaField("url", text)
                                    }

                                    TextField {
                                        id: metaLayoutField
                                        objectName: "metaLayoutField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Layout")
                                        onTextEdited: backend.setMetaField("layout", text)
                                    }

                                    TextField {
                                        id: metaWeightField
                                        objectName: "metaWeightField"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Weight (pages only)")
                                        onTextEdited: backend.setMetaField("weight", text)
                                    }

                                    CheckBox {
                                        id: metaDraftCheck
                                        objectName: "metaDraftCheck"
                                        text: qsTr("Draft (hide from live site)")
                                        onToggled: backend.setMetaField("draft", checked)
                                    }
                                }
                            }
                        }

                        // Versions drawer (git commits + diff + restore)
                        Item {
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                Label {
                                    text: qsTr("Version history")
                                    font.bold: true
                                    font.pixelSize: 13
                                }

                                ListView {
                                    objectName: "versionsList"
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 220
                                    clip: true
                                    spacing: 4
                                    model: backend.versions
                                    delegate: Rectangle {
                                        required property var modelData
                                        width: ListView.view.width
                                        height: 52
                                        radius: Math.min(4, theme.radius)
                                        color: modelData.hash === backend.selectedVersionHash
                                               ? (theme.colors.selection || theme.accent)
                                               : "transparent"

                                        ColumnLayout {
                                            anchors.fill: parent
                                            anchors.margins: 8
                                            spacing: 2

                                            Label {
                                                Layout.fillWidth: true
                                                text: modelData.message
                                                elide: Text.ElideRight
                                                font.pixelSize: 12
                                                font.bold: true
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: modelData.shortHash + " · " + modelData.date
                                                elide: Text.ElideRight
                                                font.pixelSize: 11
                                                color: theme.colors.muted || theme.foreground
                                            }
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            onClicked: backend.previewVersion(modelData.hash)
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    visible: backend.versions.length === 0
                                    text: qsTr("Save to create the first version.")
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                    color: theme.colors.muted || theme.foreground
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    visible: backend.selectedVersionHash.length > 0

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Diff vs working copy")
                                        font.pixelSize: 11
                                        color: theme.colors.muted || theme.foreground
                                    }

                                    Button {
                                        id: restoreButton
                                        text: qsTr("Restore")
                                        highlighted: true
                                        Material.roundedScale: theme.radius
                                        onClicked: backend.restoreVersion(backend.selectedVersionHash)
                                        contentItem: Label {
                                            text: restoreButton.text
                                            color: theme.accentForeground
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                            leftPadding: 6
                                            rightPadding: 6
                                        }
                                    }
                                }

                                ScrollView {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    clip: true
                                    visible: backend.selectedVersionHash.length > 0

                                    TextArea {
                                        readOnly: true
                                        font.family: "monospace"
                                        font.pixelSize: 11
                                        wrapMode: TextEdit.NoWrap
                                        text: backend.versionDiff.length > 0
                                              ? backend.versionDiff
                                              : qsTr("No differences.")
                                        background: Rectangle {
                                            color: theme.background
                                            radius: Math.min(4, theme.radius)
                                        }
                                    }
                                }

                                Item {
                                    Layout.fillHeight: true
                                    visible: backend.selectedVersionHash.length === 0
                                }
                            }
                        }
                    }
                }
            }

            // Status bar
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 28
                color: theme.colors.lighter_background || theme.background

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 12

                    Label {
                        objectName: "statusLabel"
                        Layout.fillWidth: true
                        text: backend.statusMessage.length > 0
                              ? backend.statusMessage
                              : backend.workspacePath
                        elide: Text.ElideRight
                        font.pixelSize: 11
                        color: backend.statusIsError
                               ? (theme.colors.red || theme.foreground)
                               : (theme.colors.muted || theme.foreground)
                    }

                    Label {
                        text: qsTr("F1 shortcuts")
                        font.pixelSize: 11
                        color: theme.colors.muted || theme.foreground
                    }
                }
            }
        }
    }

    // New document dialog
    Dialog {
        id: newDocDialog
        objectName: "newDocDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("New draft")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection || theme.foreground
            radius: theme.radius
        }
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: {
            newDocField.text = ""
            newDocField.forceActiveFocus()
        }
        onAccepted: {
            if (newDocField.text.trim().length > 0)
                backend.createDocument(newDocField.text.trim())
        }

        ColumnLayout {
            implicitWidth: 340
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            TextField {
                id: newDocField
                Layout.fillWidth: true
                placeholderText: qsTr("Title")
                onAccepted: newDocDialog.accept()
            }
        }
    }

    // Publish to folderblog dialog
    Dialog {
        id: publishDialog
        objectName: "publishDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Publish to folderblog")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection || theme.foreground
            radius: theme.radius
        }
        onOpened: {
            backend.refreshBlogs()
            win.syncPublishFields()
        }

        ColumnLayout {
            implicitWidth: 360
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                visible: backend.blogs.length === 0
                wrapMode: Text.Wrap
                text: qsTr("No blogs found in ~/Blogs.")
                color: theme.colors.red || theme.foreground
            }

            ComboBox {
                id: publishBlogBox
                objectName: "publishBlogBox"
                Layout.fillWidth: true
                visible: backend.blogs.length > 0
                model: backend.blogs
                onActivated: backend.targetBlog = currentText
            }

            ComboBox {
                id: publishKindBox
                objectName: "publishKindBox"
                Layout.fillWidth: true
                model: ["posts", "pages"]
                onActivated: backend.targetKind = currentText
            }

            TextField {
                id: publishSlugField
                objectName: "publishSlugField"
                Layout.fillWidth: true
                placeholderText: qsTr("Slug")
                onTextEdited: backend.targetSlug = text
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Button {
                    text: qsTr("Cancel")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: publishDialog.close()
                }

                Item { Layout.fillWidth: true }

                Button {
                    text: qsTr("Publish draft")
                    flat: true
                    enabled: backend.blogs.length > 0
                    Material.roundedScale: theme.radius
                    onClicked: {
                        backend.publish(true)
                        publishDialog.close()
                    }
                }

                Button {
                    id: publishLiveButton
                    text: qsTr("Publish live")
                    highlighted: true
                    enabled: backend.blogs.length > 0
                    Material.roundedScale: theme.radius
                    onClicked: {
                        backend.publish(false)
                        publishDialog.close()
                    }
                    contentItem: Label {
                        text: publishLiveButton.text
                        color: theme.accentForeground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        leftPadding: 8
                        rightPadding: 8
                    }
                }
            }
        }
    }

    // Optional API keys dialog
    Dialog {
        id: settingsDialog
        objectName: "settingsDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("AI API keys (optional)")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection || theme.foreground
            radius: theme.radius
        }
        standardButtons: Dialog.Save | Dialog.Cancel
        onOpened: {
            geminiKeyField.text = ""
            anthropicKeyField.text = ""
        }
        onAccepted: backend.saveApiKeys(geminiKeyField.text, anthropicKeyField.text)

        ColumnLayout {
            implicitWidth: 380
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: theme.colors.muted || theme.foreground
                text: qsTr("Local claude and agy CLIs work with no API keys. Add keys here only if you want direct API streaming.")
            }

            TextField {
                id: geminiKeyField
                Layout.fillWidth: true
                echoMode: TextInput.Password
                placeholderText: backend.geminiKeyConfigured.length > 0
                                 ? qsTr("Gemini API key (configured)")
                                 : qsTr("Gemini API key")
            }

            TextField {
                id: anthropicKeyField
                Layout.fillWidth: true
                echoMode: TextInput.Password
                placeholderText: backend.anthropicKeyConfigured.length > 0
                                 ? qsTr("Anthropic API key (configured)")
                                 : qsTr("Anthropic API key")
            }
        }
    }

    // Shortcuts overlay
    Popup {
        id: helpPopup
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 20
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection || theme.foreground
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 6
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Keyboard shortcuts")
                font.bold: true
                font.pixelSize: 14
            }
            Label { text: qsTr("Ctrl+N — New draft") }
            Label { text: qsTr("Ctrl+S — Save & commit version") }
            Label { text: qsTr("Ctrl+K — Focus AI prompt") }
            Label { text: qsTr("Ctrl+M — Toggle metadata") }
            Label { text: qsTr("Ctrl+H — Toggle version history") }
            Label { text: qsTr("Ctrl+P — Publish to folderblog") }
            Label { text: qsTr("Ctrl+, — AI API keys") }
            Label { text: qsTr("F1 / Ctrl+? — This help") }
            Label { text: qsTr("Ctrl+Q — Quit") }
        }
    }
}
