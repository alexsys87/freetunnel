import QtQuick
import QtQuick.Layouts

// "Subscription" in the Configs page's add menu: the URL of a TrustTunnel
// subscription. Nothing is fetched from here: Backend::beginSubscriptionImport()
// asks first (Main.qml, onSubscriptionConsentRequired), and the server the
// subscription gives is then confirmed as a tt:// link's is.
Item {
    id: subRoot
    objectName: "subscriptionOverlay"
    required property var shell
    required property var backend
    required property var theme
    anchors.fill: parent

    readonly property bool canAdd: source.text.trim().length > 0
    function submit() {
        if (!canAdd)
            return
        if (backend.beginSubscriptionImport(source.text.trim()))
            shell.overlay = ""
    }

    // Dimmed backdrop; a click closes, and hover stops at it as in the editor.
    Rectangle { anchors.fill: parent; color: "#000000"; opacity: 0.45
        MouseArea { anchors.fill: parent; hoverEnabled: true; onClicked: shell.overlay = "" } }
    Shortcut { sequences: ["Escape"]; enabled: !shell.windowPopupOpen; onActivated: shell.overlay = "" }

    Rectangle {
        objectName: "subscriptionCard"
        x: (parent.width - width) / 2
        y: Math.max(shell.titlebarSafeTop, (parent.height - height) / 2)
        width: Math.min(parent.width - 28, 372)
        height: content.implicitHeight + 32; radius: 14; color: theme.bg
        border.color: theme.border; border.width: 1
        // Clicks on the card stay on the card, not on the backdrop under it.
        MouseArea { anchors.fill: parent; hoverEnabled: true }
        ColumnLayout {
            id: content; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.margins: 16; spacing: 12
            Text { text: qsTr("Add a subscription"); font.pixelSize: 16; color: theme.text }
            Field {
                id: source; objectName: "subscriptionSource"; Layout.fillWidth: true
                label: qsTr("HTTPS subscription URL")
                placeholder: "https://"
                labelColor: theme.textDim; fieldBg: theme.inputBg; fieldBorder: theme.inputBorder
                fieldFocus: theme.accent; textColor: theme.text; placeholderColor: theme.textFaint
                // The address holds the VPN password: no suggestions, no history.
                Component.onCompleted: {
                    source.input.inputMethodHints = Qt.ImhNoPredictiveText | Qt.ImhSensitiveData | Qt.ImhUrlCharactersOnly
                    source.input.forceActiveFocus()
                }
                Connections {
                    target: source.input
                    function onAccepted() { subRoot.submit() }
                }
            }
            Text {
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                color: theme.textFaint; font.pixelSize: 12
                text: qsTr("FreeTunnel asks before it fetches the address. The config it adds updates itself from the subscription, and the address is kept in the system's credential store.")
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight; spacing: 8
                Rectangle { objectName: "subscriptionCancel"
                    implicitWidth: Math.max(88, subCancelText.implicitWidth + 26); implicitHeight: 32; radius: 8
                    color: subCancelMa.containsMouse ? theme.surface : theme.bg
                    border.color: theme.border; border.width: 1
                    Behavior on color { ColorAnimation { duration: 120 } }
                    Text { id: subCancelText; anchors.centerIn: parent; text: qsTr("Cancel"); color: theme.text; font.pixelSize: 14 }
                    MouseArea { id: subCancelMa; anchors.fill: parent; hoverEnabled: true; onClicked: shell.overlay = "" } }
                Rectangle { objectName: "subscriptionAdd"
                    implicitWidth: Math.max(88, subAddText.implicitWidth + 26); implicitHeight: 32; radius: 8
                    opacity: subRoot.canAdd ? 1 : 0.5
                    color: subAddMa.containsMouse && subRoot.canAdd ? Qt.darker(theme.accent, 1.12) : theme.accent
                    Behavior on color { ColorAnimation { duration: 120 } }
                    Text { id: subAddText; anchors.centerIn: parent; text: qsTr("Add"); color: theme.accentText; font.pixelSize: 14 }
                    MouseArea { id: subAddMa; anchors.fill: parent; hoverEnabled: true; enabled: subRoot.canAdd
                        onClicked: subRoot.submit() } }
            }
        }
    }
}
