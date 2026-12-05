import QtQuick
import QtQuick.Layouts
import "../components"
import ".."

Item {
    id: splitRoot
    required property var shell
    required property var backend
    required property var theme

    // The three lists fold away to save room, each under a heading that says how
    // many it holds; whether each is open is remembered across launches.
    property bool rulesOpen: backend.splitSectionOpen("rules")
    property bool appsOpen: backend.splitSectionOpen("apps")
    property bool vpnOnlyOpen: backend.splitSectionOpen("vpnonly")
    function setOpen(section, open) {
        if (section === "rules") rulesOpen = open
        else if (section === "apps") appsOpen = open
        else vpnOnlyOpen = open
        backend.setSplitSectionOpen(section, open)
    }

    // The built-in profile is stored as "Default" and shown in the UI's language.
    function profileLabel(name) { return name === "Default" ? qsTr("Default") : name }

    // Geo routing. The rules below keep the meaning the Mode switch
    // gives them under it too: they add to the lists or take sites off them.
    readonly property bool geoOn: backend.geoRoutingAvailable && backend.geoMode !== "off"
    readonly property bool rulesSelective: backend.vpnMode === "selective"
    property bool geoSourcesOpen: false

    // Clicking empty page area clears focus from a text field.
    TapHandler { onTapped: splitRoot.forceActiveFocus() }
    Flickable {
        anchors.fill: parent
        contentWidth: width // pin content to the viewport so margins stay symmetric
        contentHeight: scol.height; clip: true
        interactive: contentHeight > height // don't steal clicks from inputs when it fits
        ColumnLayout {
            id: scol
            anchors.left: parent.left; anchors.right: parent.right
            anchors.leftMargin: 18; anchors.rightMargin: 18
            spacing: 0
            Item { Layout.preferredHeight: 10 }
            // ----- Routing by geo lists -----
            // Three rows with a line of explanation each, rather than a dropdown:
            // what each choice sends around the tunnel is the whole question, and
            // a dropdown's value column has no room to say it.
            SectionLabel { text: qsTr("Routing"); theme: splitRoot.theme; visible: backend.geoRoutingAvailable }
            Repeater {
                model: backend.geoRoutingAvailable ? [
                    { v: "blocked", t: qsTr("Only blocked sites through VPN"),
                      d: qsTr("Sites blocked in Russia go through the VPN. Russian sites, and everything that opens without a VPN, go direct.") },
                    { v: "except_ru", t: qsTr("Everything through VPN except Russian sites"),
                      d: qsTr("Russian sites and addresses go direct; everything else goes through the VPN.") },
                    { v: "off", t: qsTr("Everything through VPN"),
                      d: qsTr("Only your own rules below decide what goes around the tunnel.") }
                ] : []
                Rectangle {
                    id: geoRow
                    required property var modelData
                    readonly property bool chosen: backend.geoMode === modelData.v
                    objectName: "geoMode_" + modelData.v
                    Layout.fillWidth: true; Layout.topMargin: 4
                    Layout.preferredHeight: geoRowText.implicitHeight + 16
                    radius: 8
                    color: chosen ? theme.surface : (geoRowMa.containsMouse ? theme.surfaceHover : "transparent")
                    border.width: 1; border.color: chosen ? theme.accent : theme.border
                    Behavior on color { ColorAnimation { duration: 120 } }
                    Rectangle {
                        id: geoDot
                        width: 14; height: 14; radius: 7
                        anchors.left: parent.left; anchors.leftMargin: 10
                        anchors.top: parent.top; anchors.topMargin: 10
                        color: "transparent"; border.width: 2
                        border.color: geoRow.chosen ? theme.accent : theme.textFaint
                        Rectangle { anchors.centerIn: parent; width: 6; height: 6; radius: 3
                                    color: theme.accent; visible: geoRow.chosen }
                    }
                    Column {
                        id: geoRowText
                        anchors.left: geoDot.right; anchors.leftMargin: 10
                        anchors.right: parent.right; anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text { width: parent.width; wrapMode: Text.WordWrap
                               text: geoRow.modelData.t; color: theme.text; font.pixelSize: 13 }
                        Text { width: parent.width; wrapMode: Text.WordWrap
                               text: geoRow.modelData.d; color: theme.textFaint; font.pixelSize: 11 }
                    }
                    MouseArea { id: geoRowMa; anchors.fill: parent; hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.geoMode = geoRow.modelData.v }
                }
            }
            // Where the lists are: in, being downloaded, or not in yet and what the
            // tunnel does until they are.
            Text {
                objectName: "geoStatus"
                Layout.fillWidth: true; Layout.topMargin: 6
                visible: splitRoot.geoOn && text.length > 0
                wrapMode: Text.WordWrap; font.pixelSize: 12
                text: backend.geoStatus
                color: backend.geoActive ? theme.textDim : theme.warn
            }
            RowLayout { Layout.fillWidth: true; Layout.topMargin: 4; spacing: 14
                visible: splitRoot.geoOn
                Text { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: Math.ceil(implicitWidth); elide: Text.ElideRight
                       objectName: "geoUpdateNow"
                       text: qsTr("Update now"); font.pixelSize: 12
                       color: backend.geoBusy ? theme.textFaint : (geoUpdMa.containsMouse ? theme.text : theme.accent)
                       font.underline: geoUpdMa.containsMouse && !backend.geoBusy
                    MouseArea { id: geoUpdMa; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true
                        enabled: !backend.geoBusy
                        cursorShape: Qt.PointingHandCursor; onClicked: backend.updateGeoLists() } }
                Text { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: Math.ceil(implicitWidth); elide: Text.ElideRight
                       objectName: "geoSourcesLink"
                       text: splitRoot.geoSourcesOpen ? qsTr("Hide sources") : qsTr("Sources…"); font.pixelSize: 12
                       color: geoSrcMa.containsMouse ? theme.text : theme.accent; font.underline: geoSrcMa.containsMouse
                    MouseArea { id: geoSrcMa; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor; onClicked: splitRoot.geoSourcesOpen = !splitRoot.geoSourcesOpen } }
                Item { Layout.fillWidth: true }
            }
            // The two lists the chosen mode uses: any https text list, or a .dat
            // file with its category after '#'. Applied on Enter or when the field
            // is left; an address that is not one is refused with the reason.
            ColumnLayout {
                Layout.fillWidth: true; Layout.topMargin: 6; spacing: 4
                visible: splitRoot.geoOn && splitRoot.geoSourcesOpen
                Text { text: qsTr("Sites list"); color: theme.textDim; font.pixelSize: 12 }
                Rectangle {
                    Layout.fillWidth: true; Layout.preferredHeight: 34; radius: 8
                    color: theme.inputBg; border.width: 1
                    border.color: geoSitesInput.activeFocus ? theme.accent : theme.inputBorder
                    TextInput {
                        id: geoSitesInput
                        objectName: "geoSitesInput"
                        anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                        verticalAlignment: TextInput.AlignVCenter; clip: true
                        font.pixelSize: 12; color: theme.text
                        text: backend.geoSitesSource
                        onEditingFinished: if (text !== backend.geoSitesSource && !backend.setGeoSitesSource(text)) text = Qt.binding(function() { return backend.geoSitesSource })
                        Keys.onEscapePressed: { text = Qt.binding(function() { return backend.geoSitesSource }); focus = false }
                    }
                }
                Text { text: qsTr("Addresses list"); color: theme.textDim; font.pixelSize: 12; Layout.topMargin: 4 }
                Rectangle {
                    Layout.fillWidth: true; Layout.preferredHeight: 34; radius: 8
                    color: theme.inputBg; border.width: 1
                    border.color: geoAddrInput.activeFocus ? theme.accent : theme.inputBorder
                    TextInput {
                        id: geoAddrInput
                        objectName: "geoAddressesInput"
                        anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                        verticalAlignment: TextInput.AlignVCenter; clip: true
                        font.pixelSize: 12; color: theme.text
                        text: backend.geoAddressesSource
                        onEditingFinished: if (text !== backend.geoAddressesSource && !backend.setGeoAddressesSource(text)) text = Qt.binding(function() { return backend.geoAddressesSource })
                        Keys.onEscapePressed: { text = Qt.binding(function() { return backend.geoAddressesSource }); focus = false }
                    }
                }
                RowLayout { Layout.fillWidth: true; Layout.topMargin: 4; spacing: 10
                    Text { Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.WordWrap
                           text: qsTr("Check for new lists every day"); color: theme.text; font.pixelSize: 13 }
                    Toggle { objectName: "geoAutoUpdateToggle"; accent: theme.accent; offColor: theme.toggleOff
                             checked: backend.geoAutoUpdate; onToggled: function(v){ backend.geoAutoUpdate = v } }
                }
                Text { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: Math.ceil(implicitWidth); elide: Text.ElideRight
                       visible: backend.geoSourcesCustomized
                       text: qsTr("Restore the default lists"); font.pixelSize: 12
                       color: geoRstMa.containsMouse ? theme.text : theme.accent; font.underline: geoRstMa.containsMouse
                    MouseArea { id: geoRstMa; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor; onClicked: backend.resetGeoSources() } }
            }
            Item { Layout.preferredHeight: 8; visible: backend.geoRoutingAvailable }
            RowLayout { Layout.fillWidth: true; Layout.preferredHeight: 42
                Text { text: qsTr("Split Tunneling"); color: theme.text; font.pixelSize: 14 }
                Item { Layout.fillWidth: true }
                Toggle { accent: theme.accent; offColor: theme.toggleOff; checked: backend.splitEnabled; onToggled: function(v){ backend.splitEnabled = v } }
            }
            Dropdown { label: qsTr("Mode"); value: backend.vpnMode; shell: splitRoot.shell; theme: splitRoot.theme
                model: [{v:"general",t:qsTr("Bypass VPN")},{v:"selective",t:qsTr("Through VPN")}]
                onPicked: function(v){ backend.vpnMode = v } }
            // Under geo routing the rules do not decide the mode, only what is
            // taken off the lists or added to them; said, since the page's own
            // words ("Rules — bypass VPN") would not tell it.
            Text {
                objectName: "geoRulesHint"
                Layout.fillWidth: true; Layout.topMargin: 2
                visible: splitRoot.geoOn
                wrapMode: Text.WordWrap; font.pixelSize: 11; color: theme.textFaint
                text: (backend.geoMode === "blocked") === splitRoot.rulesSelective
                      ? qsTr("Your rules below are added to the lists.")
                      : qsTr("Your rules below take sites off the lists.")
            }
            // "Through VPN" with no rules would route nothing; the backend keeps the
            // full tunnel instead. Standing notice rather than a one-off toast: the
            // mode stays chosen but inactive, so the explanation has to stay visible
            // for as long as that is true.
            Rectangle {
                Layout.fillWidth: true; Layout.topMargin: 6
                visible: backend.selectiveModeWouldLeak
                // Layout.preferredHeight, not height: a Rectangle's implicitHeight
                // is 0, so a ColumnLayout sizes this slot from the first pass —
                // before the Text has its final width and has re-wrapped — and a
                // plain height binding never invalidates that. The slot then stays
                // at the first-pass size while the panel paints the real one, over
                // the section below it. The Settings banner already does this.
                Layout.preferredHeight: visible ? warnText.implicitHeight + 16 : 0
                radius: 8; color: theme.infoBg
                Text {
                    id: warnText
                    objectName: "throughVpnNotice"
                    anchors.centerIn: parent; width: parent.width - 20
                    wrapMode: Text.WordWrap; font.pixelSize: 12; color: theme.warn
                    // One literal, not a concatenation: lupdate can only extract a
                    // literal argument, and a split string silently drops out of the
                    // catalogue.
                    //
                    // It names the config and the profile it uses. That profile is
                    // what the tunnel follows, and it need not be the one on screen:
                    // "add a rule" under a profile that already had rules left the
                    // user adding rules that could not change anything.
                    //
                    // "Rules that can be used", not "rules": a profile can list
                    // program rules that name nothing on this computer, a Windows
                    // path in settings moved to a Mac, say. They stay listed under
                    // this notice and do not count, and "has no rules" over a list
                    // of them read as a mistake.
                    text: backend.configs.length === 0
                          ? qsTr("Add a rule to use \"Through VPN\" — with an empty list nothing would go through the tunnel, so the full tunnel stays on.")
                          : qsTr("“%1” uses the profile “%2”, which has no rules that can be used, so \"Through VPN\" would send nothing through the tunnel. The full tunnel stays on until that profile has a rule that can be used.")
                                .arg(backend.activeConfig).arg(splitRoot.profileLabel(backend.activeConfigProfile))
                }
            }
            // WebRTC's STUN: a page learns this computer's address from a STUN
            // server, and a request that goes around the VPN gives away the real
            // one. The core moves it into the VPN, or refuses it, by this setting
            // (vendor/trusttunnel/13-*.patch); program rules still win.
            Dropdown { objectName: "stunPolicy"; label: qsTr("WebRTC (STUN)"); value: String(backend.stunPolicy)
                shell: splitRoot.shell; theme: splitRoot.theme
                model: [{v:"0",t:qsTr("Automatic")},{v:"1",t:qsTr("By the route")},
                        {v:"2",t:qsTr("Always through VPN")},{v:"3",t:qsTr("Blocked outside VPN")}]
                onPicked: function(v){ backend.stunPolicy = parseInt(v) } }
            Text {
                objectName: "stunPolicyHint"
                Layout.fillWidth: true; Layout.topMargin: 2
                wrapMode: Text.WordWrap; font.pixelSize: 11; color: theme.textFaint
                text: qsTr("A browser's WebRTC asks a STUN server for this computer's address, and a page can read it. Sent around the VPN, the request gives away the real address. Automatic sends it through the VPN in \"Bypass VPN\" mode and by the route in \"Through VPN\" mode, where a site reached directly would otherwise see a VPN address beside the real one.")
            }
            // Every name resolved through the VPN, whichever way its traffic goes
            // (vendor/trusttunnel/15-*.patch): no DNS leak, and no provider's
            // spoofed answer for a site the rules send directly.
            RowLayout { Layout.fillWidth: true; Layout.preferredHeight: 42; Layout.topMargin: 4
                Text { Layout.fillWidth: true; elide: Text.ElideRight
                       text: qsTr("DNS always through VPN"); color: theme.text; font.pixelSize: 14 }
                Toggle { objectName: "dnsThroughVpnToggle"; accent: theme.accent; offColor: theme.toggleOff
                         checked: backend.dnsThroughVpn; onToggled: function(v){ backend.dnsThroughVpn = v } }
            }
            Text {
                objectName: "dnsThroughVpnHint"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap; font.pixelSize: 11; color: theme.textFaint
                text: qsTr("Every site's address is looked up through the VPN, also for sites the rules send directly: a DNS leak test sees no lookups from this network, and the provider cannot answer for blocked sites. A direct site may then load from a server nearer the VPN than to you.")
            }
            Item { Layout.preferredHeight: 6 }
            SectionLabel { text: qsTr("Profile"); theme: splitRoot.theme }
            Flow {
                Layout.fillWidth: true; Layout.topMargin: 2; spacing: 6
                Repeater {
                    model: backend.profiles
                    Rectangle {
                        id: chip
                        required property string modelData
                        property bool isActive: modelData === backend.activeProfile
                        property bool isDefault: modelData === "Default"
                        radius: 13; height: 28
                        implicitWidth: plabel.width + (chip.isDefault ? 22 : 39)
                        color: isActive ? theme.accent : (chipMa.containsMouse ? theme.surfaceHover : theme.surface)
                        Behavior on color { ColorAnimation { duration: 120 } }
                        MouseArea { id: chipMa; anchors.fill: parent; hoverEnabled: true
                                    onClicked: backend.selectProfile(chip.modelData) }
                        Text { id: plabel; anchors.left: parent.left; anchors.leftMargin: 11
                               anchors.verticalCenter: parent.verticalCenter; text: splitRoot.profileLabel(chip.modelData)
                               // Cut only where the row cannot hold it, not at a fixed
                               // width with room to spare.
                               width: Math.min(implicitWidth, chip.parent ? chip.parent.width - 39 : 130)
                               elide: Text.ElideRight
                               color: chip.isActive ? theme.accentText : theme.text; font.pixelSize: 13 }
                        ChipX { visible: !chip.isDefault; overAccent: chip.isActive; theme: splitRoot.theme
                                anchors.left: plabel.right; anchors.leftMargin: 5
                                anchors.verticalCenter: parent.verticalCenter
                                onClicked: shell.showConfirm(qsTr("Delete profile “%1”?").arg(shell.elideMiddle(chip.modelData, 36)),
                                    qsTr("Delete"), function(){ backend.removeProfile(chip.modelData) }) }
                    }
                }
                Rectangle {
                    radius: 13; height: 28; implicitWidth: 34
                    color: addChipMa.containsMouse ? theme.surfaceHover : theme.surface
                    Behavior on color { ColorAnimation { duration: 120 } }
                    border.color: theme.border; border.width: 1
                    Text { anchors.centerIn: parent; text: "+"; color: theme.accent; font.pixelSize: 17 }
                    MouseArea { id: addChipMa; anchors.fill: parent; hoverEnabled: true
                                onClicked: { npRow.visible = true; npInput.forceActiveFocus() } }
                }
            }
            Rectangle {
                id: npRow; visible: false
                Layout.fillWidth: true; Layout.topMargin: 6; Layout.preferredHeight: 36; radius: 8
                color: theme.inputBg; border.color: theme.accent; border.width: 1
                TextInput {
                    id: npInput; anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12
                    verticalAlignment: TextInput.AlignVCenter; clip: true; font.pixelSize: 13; color: theme.text
                    maximumLength: 16
                    onAccepted: { backend.addProfile(text); text = ""; npRow.visible = false }
                    Keys.onEscapePressed: { text = ""; npRow.visible = false }
                    // Collapse the field when it loses focus (e.g. clicking elsewhere).
                    onActiveFocusChanged: if (!activeFocus) { text = ""; npRow.visible = false }
                }
                Text { anchors.left: parent.left; anchors.leftMargin: 12; anchors.verticalCenter: parent.verticalCenter
                       anchors.right: parent.right; anchors.rightMargin: 12; elide: Text.ElideRight
                       text: qsTr("profile name, then Enter"); color: theme.textFaint; font.pixelSize: 13
                       visible: npInput.text.length === 0 }
            }
            Item { Layout.preferredHeight: 14 }
            RowLayout { Layout.fillWidth: true; spacing: 10
                // Every item fills, the links up to their own width: a link that does
                // not fill keeps its full width however little room is left, and ran
                // off the edge. Short of room, they all narrow and elide instead.
                FoldLabel { objectName: "rulesFold"
                    Layout.fillWidth: true; Layout.minimumWidth: 0; theme: splitRoot.theme
                    title: splitRoot.rulesSelective ? qsTr("Rules — via VPN") : qsTr("Rules — bypass VPN")
                    count: backend.domains.length; open: splitRoot.rulesOpen
                    onToggled: splitRoot.setOpen("rules", !open) }
                Text { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: Math.ceil(implicitWidth); elide: Text.ElideRight
                       text: qsTr("Recommended for Russia"); font.pixelSize: 12
                       color: recMa.containsMouse ? theme.text : theme.accent; font.underline: recMa.containsMouse
                    MouseArea { id: recMa; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { backend.addRecommendedRussia(); splitRoot.setOpen("rules", true) } } }
                Text { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: Math.ceil(implicitWidth); elide: Text.ElideRight
                       text: qsTr("Clear all"); font.pixelSize: 12; visible: splitRoot.rulesOpen && backend.domains.length > 0
                       color: clrDomMa.containsMouse ? Qt.lighter(theme.danger, 1.25) : theme.danger
                       font.underline: clrDomMa.containsMouse
                    MouseArea { id: clrDomMa; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor; onClicked: shell.showConfirm(qsTr("Clear all domains?"),
                        qsTr("Clear"), function(){ backend.clearDomains() }) } }
            }
            Flow {
                Layout.fillWidth: true; spacing: 6
                visible: splitRoot.rulesOpen && backend.domains.length > 0
                Layout.topMargin: visible ? 6 : 0
                Layout.preferredHeight: visible ? implicitHeight : 0
                Repeater {
                    model: backend.domains
                    Rectangle {
                        id: domChip
                        required property string modelData
                        required property int index
                        radius: 13; color: theme.surface
                        implicitWidth: dlabel.width + 39; implicitHeight: 28
                        Text { id: dlabel; anchors.left: parent.left; anchors.leftMargin: 11
                               anchors.verticalCenter: parent.verticalCenter; text: domChip.modelData
                               width: Math.min(implicitWidth, domChip.parent ? domChip.parent.width - 39 : 190)
                               elide: Text.ElideRight
                               color: theme.text; font.pixelSize: 13 }
                        ChipX { theme: splitRoot.theme; anchors.left: dlabel.right; anchors.leftMargin: 5
                                anchors.verticalCenter: parent.verticalCenter
                                onClicked: backend.removeDomain(domChip.index) }
                    }
                }
            }
            Rectangle {
                visible: splitRoot.rulesOpen
                Layout.fillWidth: true; Layout.preferredHeight: 36; radius: 8
                Layout.topMargin: 6
                color: theme.inputBg; border.color: domInput.activeFocus ? theme.accent : theme.inputBorder; border.width: 1
                TextInput {
                    id: domInput
                    anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12
                    verticalAlignment: TextInput.AlignVCenter; clip: true
                    font.pixelSize: 13; color: theme.text
                    onAccepted: { if (backend.addDomain(text)) text = "" }
                    Keys.onEscapePressed: focus = false
                }
                Text { anchors.left: parent.left; anchors.leftMargin: 12; anchors.verticalCenter: parent.verticalCenter
                       anchors.right: parent.right; anchors.rightMargin: 12; elide: Text.ElideRight
                       text: qsTr("domains, comma-separated, then Enter"); color: theme.textFaint; font.pixelSize: 13
                       visible: domInput.text.length === 0 && !domInput.activeFocus }
                MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: Qt.IBeamCursor }
            }

            Item { Layout.preferredHeight: 14 }

            // ----- Applications -----
            // Here rather than in Settings, because the Mode control at the top of
            // this page is what decides which way this list points: the same names
            // mean "only these go through the tunnel" or "these alone stay out of
            // it". A list whose meaning is flipped from another screen is a list
            // nobody can read with confidence.
            RowLayout { Layout.fillWidth: true; spacing: 10
                FoldLabel { objectName: "appsFold"
                    Layout.fillWidth: true; Layout.minimumWidth: 0; theme: splitRoot.theme
                    title: splitRoot.rulesSelective ? qsTr("Applications — via VPN")
                                                    : qsTr("Applications — bypass VPN")
                    count: backend.appRules.length; open: splitRoot.appsOpen
                    onToggled: splitRoot.setOpen("apps", !open) }
                Text { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: Math.ceil(implicitWidth); elide: Text.ElideRight
                       text: qsTr("Choose…"); font.pixelSize: 12
                       color: pickMa.containsMouse ? theme.text : theme.accent; font.underline: pickMa.containsMouse
                    MouseArea { id: pickMa; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { splitRoot.setOpen("apps", true); shell.appPickerTarget = "rules"; shell.overlay = "apps" } } }
                Text { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: Math.ceil(implicitWidth); elide: Text.ElideRight
                       text: qsTr("Clear all"); font.pixelSize: 12; visible: splitRoot.appsOpen && backend.appRules.length > 0
                       color: clrApMa.containsMouse ? Qt.lighter(theme.danger, 1.25) : theme.danger
                       font.underline: clrApMa.containsMouse
                    MouseArea { id: clrApMa; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor; onClicked: shell.showConfirm(qsTr("Clear all applications?"),
                        qsTr("Clear"), function(){ backend.clearAppRules() }) } }
            }
            Flow {
                Layout.fillWidth: true; spacing: 6
                visible: splitRoot.appsOpen && backend.appRules.length > 0
                Layout.topMargin: visible ? 6 : 0
                Layout.preferredHeight: visible ? implicitHeight : 0
                Repeater {
                    model: backend.appRules
                    Rectangle {
                        id: apChip
                        required property string modelData
                        required property int index
                        radius: 13; color: theme.surface
                        implicitWidth: alabel.width + 39; implicitHeight: 28
                        // The name the picker showed, not the file on disk. A rule
                        // is stored as a path, and the file at the end of it is
                        // called "firefox" where the list says "Firefox Web
                        // Browser" — the person chose the second one.
                        Text { id: alabel; anchors.left: parent.left; anchors.leftMargin: 11
                               anchors.verticalCenter: parent.verticalCenter
                               text: apChip.index < backend.appRuleLabels.length
                                     ? backend.appRuleLabels[apChip.index]
                                     : apChip.modelData.split(/[\\/]/).pop()
                               width: Math.min(implicitWidth, apChip.parent ? apChip.parent.width - 39 : 190)
                               elide: Text.ElideRight
                               color: theme.text; font.pixelSize: 13 }
                        ChipX { theme: splitRoot.theme; anchors.left: alabel.right; anchors.leftMargin: 5
                                anchors.verticalCenter: parent.verticalCenter
                                onClicked: backend.removeAppRule(apChip.index) }
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 36; radius: 8
                Layout.topMargin: 6
                visible: splitRoot.appsOpen
                // Above its neighbours so the suggestions below can be drawn over
                // what follows on the page instead of between it.
                z: 5
                color: apDrop.containsDrag ? theme.surface : theme.inputBg
                border.width: 1
                border.color: apDrop.containsDrag || apInput.activeFocus ? theme.accent : theme.inputBorder

                // Typing a name finds the program, the same way the picker does.
                // A name on its own is not a rule anyone should be asked to spell
                // — it is only a way of pointing at one of these — so what gets
                // stored is always the path from the row, never the typed text.
                //
                // It opens upward: this is the last thing on the page, and a list
                // dropping down would be cut off by the edge of the view.
                Rectangle {
                    id: apSuggest
                    objectName: "appSuggestions"
                    property var rows: []
                    property int highlighted: 0
                    function refresh() {
                        rows = apInput.text.length > 0 ? backend.matchingApplications(apInput.text, 24) : []
                        highlighted = 0
                    }
                    function take(i) {
                        if (i < 0 || i >= rows.length) return false
                        backend.addAppRule(rows[i].path)
                        apInput.text = ""
                        rows = []
                        return true
                    }
                    visible: apInput.activeFocus && rows.length > 0
                    anchors.left: parent.left; anchors.right: parent.right
                    anchors.bottom: parent.top; anchors.bottomMargin: 4
                    // Three rows visible, and the rest reachable by scrolling.
                    height: Math.min(3, rows.length) * 42 + 8
                    radius: 8; color: theme.bg; border.color: theme.border; border.width: 1
                    ListView {
                        id: apSuggestList
                        anchors.fill: parent; anchors.margins: 4
                        clip: true; model: apSuggest.rows
                        currentIndex: apSuggest.highlighted
                        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            width: apSuggestList.width; height: 42; radius: 6
                            // Faded like the rows of the other lists, from the box's own
                            // colour: from "transparent", black with no alpha, it would
                            // pass through grey.
                            color: index === apSuggest.highlighted ? theme.surface : theme.bg
                            Behavior on color { ColorAnimation { duration: 120 } }
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left; anchors.leftMargin: 8
                                anchors.right: parent.right; anchors.rightMargin: 8
                                spacing: 1
                                Text { text: modelData.name; color: theme.text; font.pixelSize: 13
                                       width: parent.width; elide: Text.ElideRight }
                                Text { text: modelData.path; color: theme.textFaint; font.pixelSize: 11
                                       width: parent.width; elide: Text.ElideLeft }
                            }
                            MouseArea {
                                anchors.fill: parent; hoverEnabled: true
                                onEntered: apSuggest.highlighted = index
                                onClicked: apSuggest.take(index)
                            }
                        }
                    }
                }
                // The list is rebuilt when the text changes, and once more when
                // the scan of installed applications finishes — on a machine
                // where that takes a moment, someone may already be typing.
                Connections {
                    target: backend
                    function onSplitChanged() { apSuggest.refresh() }
                }

                TextInput {
                    id: apInput
                    objectName: "appPathInput"
                    anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12
                    verticalAlignment: TextInput.AlignVCenter; clip: true
                    font.pixelSize: 13; color: theme.text
                    onTextChanged: apSuggest.refresh()
                    // Enter takes the highlighted suggestion when there is one.
                    // Otherwise it is a path, which is the other way in.
                    onAccepted: {
                        if (apSuggest.visible && apSuggest.take(apSuggest.highlighted)) return
                        if (backend.addApplicationFromPath(text)) text = ""
                    }
                    Keys.onDownPressed: function(event) {
                        if (!apSuggest.visible) { event.accepted = false; return }
                        apSuggest.highlighted = Math.min(apSuggest.highlighted + 1, apSuggest.rows.length - 1)
                    }
                    Keys.onUpPressed: function(event) {
                        if (!apSuggest.visible) { event.accepted = false; return }
                        apSuggest.highlighted = Math.max(apSuggest.highlighted - 1, 0)
                    }
                    Keys.onEscapePressed: {
                        // First press puts the suggestions away, second leaves the
                        // field: closing both at once loses what was typed.
                        if (apSuggest.visible) apSuggest.rows = []
                        else focus = false
                    }
                }
                Text { anchors.left: parent.left; anchors.leftMargin: 12; anchors.verticalCenter: parent.verticalCenter
                       anchors.right: parent.right; anchors.rightMargin: 12; elide: Text.ElideRight
                       text: apDrop.containsDrag ? qsTr("Drop to add this application")
                                                 : qsTr("Drop an application here, or paste its full path")
                       color: apDrop.containsDrag ? theme.accent : theme.textFaint; font.pixelSize: 13
                       visible: apInput.text.length === 0 && !apInput.activeFocus }
                // Dropping the icon is the natural gesture, and the only one that
                // works for someone who does not know where their program lives.
                // Whatever lands here — the program, a .desktop entry, a .lnk, an
                // .app bundle — the backend follows it to the executable.
                DropArea {
                    id: apDrop
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onDropped: function(drop) {
                        if (!drop.hasUrls) { drop.accepted = false; return }
                        for (var i = 0; i < drop.urls.length; ++i)
                            backend.addApplicationFromPath(drop.urls[i].toString())
                        drop.accepted = true
                    }
                }
                MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; cursorShape: Qt.IBeamCursor }
            }

            Item { Layout.preferredHeight: 14 }

            // ----- Applications that go only through the VPN -----
            // The app's own list, not the profile's, as on Android: whatever the
            // Mode above, the routing and the profile, a session always carries
            // them. Their own picker target, so a pick lands here and not in the
            // profile's list above.
            RowLayout { Layout.fillWidth: true; spacing: 10
                FoldLabel { objectName: "vpnOnlyTitle"
                    Layout.fillWidth: true; Layout.minimumWidth: 0; theme: splitRoot.theme
                    title: qsTr("Applications — VPN only")
                    count: backend.vpnOnlyApps.length; open: splitRoot.vpnOnlyOpen
                    onToggled: splitRoot.setOpen("vpnonly", !open) }
                Text { objectName: "vpnOnlyChoose"
                       Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: Math.ceil(implicitWidth); elide: Text.ElideRight
                       text: qsTr("Choose…"); font.pixelSize: 12
                       color: vpnOnlyPickMa.containsMouse ? theme.text : theme.accent; font.underline: vpnOnlyPickMa.containsMouse
                    MouseArea { id: vpnOnlyPickMa; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { splitRoot.setOpen("vpnonly", true); shell.appPickerTarget = "vpnonly"; shell.overlay = "apps" } } }
                Text { Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.maximumWidth: Math.ceil(implicitWidth); elide: Text.ElideRight
                       text: qsTr("Clear all"); font.pixelSize: 12; visible: splitRoot.vpnOnlyOpen && backend.vpnOnlyApps.length > 0
                       color: clrVoMa.containsMouse ? Qt.lighter(theme.danger, 1.25) : theme.danger
                       font.underline: clrVoMa.containsMouse
                    MouseArea { id: clrVoMa; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: shell.showConfirm(qsTr("Remove every application that goes only through the VPN?"),
                                                     qsTr("Clear"), function(){ backend.clearVpnOnlyApps() }) } }
            }
            Flow {
                objectName: "vpnOnlyChips"
                Layout.fillWidth: true; spacing: 6
                visible: splitRoot.vpnOnlyOpen && backend.vpnOnlyApps.length > 0
                Layout.topMargin: visible ? 6 : 0
                Layout.preferredHeight: visible ? implicitHeight : 0
                Repeater {
                    model: backend.vpnOnlyApps
                    Rectangle {
                        id: voChip
                        required property string modelData
                        required property int index
                        radius: 13; color: theme.surface
                        implicitWidth: volabel.width + 39; implicitHeight: 28
                        Text { id: volabel; anchors.left: parent.left; anchors.leftMargin: 11
                               anchors.verticalCenter: parent.verticalCenter
                               text: voChip.index < backend.vpnOnlyAppLabels.length
                                     ? backend.vpnOnlyAppLabels[voChip.index]
                                     : voChip.modelData.split(/[\\/]/).pop()
                               width: Math.min(implicitWidth, voChip.parent ? voChip.parent.width - 39 : 190)
                               elide: Text.ElideRight
                               color: theme.text; font.pixelSize: 13 }
                        ChipX { theme: splitRoot.theme; anchors.left: volabel.right; anchors.leftMargin: 5
                                anchors.verticalCenter: parent.verticalCenter
                                onClicked: backend.removeVpnOnlyApp(voChip.index) }
                    }
                }
            }
            Rectangle {
                visible: splitRoot.vpnOnlyOpen
                Layout.fillWidth: true; Layout.preferredHeight: 36; radius: 8
                Layout.topMargin: 6
                color: voDrop.containsDrag ? theme.surface : theme.inputBg
                border.width: 1
                border.color: voDrop.containsDrag ? theme.accent : theme.inputBorder
                Text { anchors.left: parent.left; anchors.leftMargin: 12; anchors.verticalCenter: parent.verticalCenter
                       anchors.right: parent.right; anchors.rightMargin: 12; elide: Text.ElideRight
                       text: voDrop.containsDrag ? qsTr("Drop to add this application")
                                                 : qsTr("Drop an application here, or pick one with Choose…")
                       color: voDrop.containsDrag ? theme.accent : theme.textFaint; font.pixelSize: 13 }
                DropArea {
                    id: voDrop
                    objectName: "vpnOnlyDrop"
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onDropped: function(drop) {
                        if (!drop.hasUrls) { drop.accepted = false; return }
                        for (var i = 0; i < drop.urls.length; ++i)
                            backend.addVpnOnlyAppFromPath(drop.urls[i].toString())
                        drop.accepted = true
                    }
                }
            }
            Text {
                objectName: "vpnOnlyHint"
                visible: splitRoot.vpnOnlyOpen
                Layout.fillWidth: true; Layout.topMargin: 6
                wrapMode: Text.WordWrap
                text: qsTr("While the VPN is on, everything these open goes through it, whatever the mode, the routing, the rules and the profile. While the VPN is off, this computer does not stop them.")
                color: theme.textFaint; font.pixelSize: 11
            }
            Item { Layout.preferredHeight: 16 }
        }
    }
}
