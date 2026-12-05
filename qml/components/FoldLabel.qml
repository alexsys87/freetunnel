import QtQuick

// A section heading that folds its list away: an arrow that points down while the
// list is open and right while it is folded (the ▾ the config selector has, turned,
// since the app's font has no ▸), the title, and how many entries the list holds,
// so a folded list still says what is in it. A click on it, or Space or Enter
// while it has the focus, toggles it. The title elides when the row is short.
Item {
    id: fold
    required property var theme
    property string title: ""
    property int count: 0
    property bool open: false
    signal toggled()
    readonly property color tint: foldMa.containsMouse || activeFocus ? theme.text : theme.textFaint
    implicitWidth: arrow.width + 6 + foldTitle.implicitWidth + (foldCount.visible ? 6 + foldCount.implicitWidth : 0)
    implicitHeight: foldTitle.implicitHeight + 4
    activeFocusOnTab: true
    Keys.onSpacePressed: fold.toggled()
    Keys.onReturnPressed: fold.toggled()
    Keys.onEnterPressed: fold.toggled()
    Text { id: arrow; objectName: "foldArrow"; text: "▾"; color: fold.tint; font.pixelSize: 12
           y: foldTitle.y + (foldTitle.height - height) / 2
           rotation: fold.open ? 0 : -90
           Behavior on rotation { NumberAnimation { duration: 120 } } }
    Text { id: foldTitle; objectName: "foldTitle"; x: arrow.width + 6
           width: Math.max(0, Math.min(implicitWidth, fold.width - x - (foldCount.visible ? 6 + foldCount.implicitWidth : 0)))
           text: fold.title; elide: Text.ElideRight; color: fold.tint; font.pixelSize: 12 }
    Text { id: foldCount; objectName: "foldCount"; x: foldTitle.x + foldTitle.width + 6
           visible: fold.count > 0; text: "· " + fold.count; color: fold.tint; font.pixelSize: 12 }
    MouseArea { id: foldMa; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true
                cursorShape: Qt.PointingHandCursor; onClicked: fold.toggled() }
}
