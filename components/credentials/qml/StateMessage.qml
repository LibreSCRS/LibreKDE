// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.librescrs.credentials

// The full-page placeholder shown for every non-dashboard state: the agent is
// down, the reader is missing, no card is present or several are, the card can't
// be managed here, the list is being fetched, or the card exposes no manageable
// credentials. `Empty` is a distinct, gentler message than `NotManageable` — a
// manageable card that simply has nothing to act on, versus a card outside this
// window's scope.
//
// `Loading` is the one state with live affordances: a spinner
// plus a Cancel action — the list op is cancellable, and the agent may raise a
// CAN prompt during the read, so the window must offer its own way out.
Kirigami.PlaceholderMessage {
    id: root

    required property var controller

    // Item.state is a reserved string property, so the controller state is
    // carried on a purpose-named int.
    readonly property int uiState: root.controller.state

    anchors.centerIn: parent
    width: parent.width - Kirigami.Units.gridUnit * 4
    visible: true
    text: switch (root.uiState) {
    case CredentialController.AgentUnavailable:
        return root.controller.agentInstalled ? i18n("The smart-card service isn't running.")
                                              : i18n("The smart-card service isn't installed.")
    case CredentialController.NoCard:
        if (root.controller.cardDetected)
            return i18nc("@info a card is in the reader but not yet readable", "Detecting a card…")
        // Name the reader to insert into when one is bound —
        // after a card removal the binding survives, so the name is available.
        // plainDisplay: the reader name is hardware/agent-derived and
        // PlaceholderMessage's internals render AutoText (no textFormat knob) —
        // neutralize markup-looking names (hostile-device hardening).
        return root.controller.readerLabel.length > 0
            ? i18nc("@info %1 is the reader name", "Insert the card in reader %1.",
                    root.controller.plainDisplay(root.controller.readerLabel))
            : i18n("Insert the card in the reader.")
    case CredentialController.ReaderMissing:
        return i18nc("@info the card reader this window was opened for", "The reader isn't connected.")
    case CredentialController.ChooseReader:
        return i18nc("@info several readers hold a card", "Which card do you want to manage?")
    case CredentialController.NotManageable:
        return i18n("This card doesn't support credential management here.")
    case CredentialController.Loading:
        return i18n("Reading credentials…")
    case CredentialController.Empty:
        return i18n("No manageable credentials on this card.")
    case CredentialController.ReadFailed:
        return i18n("The card's credentials couldn't be read. Try removing and reinserting the card.")
    default:
        return ""
    }

    // A mutation terminated by a card pull surfaces its truthful outcome here:
    // the removal lands where the Result banner never renders, so the
    // card-removed copy rides the placeholder's explanation until the next card
    // arrives (the controller clears the notice on the next card bind).
    explanation: root.uiState === CredentialController.NoCard
        || root.uiState === CredentialController.ReaderMissing
        || root.uiState === CredentialController.ChooseReader ? root.controller.removalNotice : ""

    // The window-side escape hatch for a stalled / CAN-prompting read, and the
    // next step when there is no agent to talk to.
    helpfulAction: {
        if (root.uiState === CredentialController.Loading)
            return cancelReadAction
        if (root.uiState === CredentialController.AgentUnavailable)
            return root.controller.agentInstalled ? startServiceAction : installHelpAction
        return null
    }
    Kirigami.Action {
        id: startServiceAction
        text: i18nc("@action:button start smart card service", "Start service")
        icon.name: "system-run"
        enabled: !root.controller.agentStarting
        onTriggered: root.controller.startAgent()
    }
    Kirigami.Action {
        id: installHelpAction
        text: i18nc("@action:button open online installation help", "Installation help")
        icon.name: "help-contents"
        onTriggered: Qt.openUrlExternally(root.controller.installHelpUrl)
    }
    Kirigami.Action {
        id: cancelReadAction
        text: i18nc("@action:button", "Cancel")
        icon.name: "dialog-cancel"
        onTriggered: root.controller.cancel()
    }

    // The readers holding a card, when this window has none of its own to manage.
    // None is taken without a click: the next step is a PIN on that very card.
    ColumnLayout {
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing
        visible: root.controller.readerChoices.length > 0

        QQC2.Label {
            Layout.alignment: Qt.AlignHCenter
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            visible: root.uiState !== CredentialController.ChooseReader
            text: i18nc("@info above buttons naming the readers that hold a card", "Or manage the card in another reader:")
        }
        Repeater {
            model: root.controller.readerChoices
            delegate: QQC2.Button {
                required property var modelData
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: root.width
                // plainDisplay: the label is hardware/agent-derived and a button
                // renders AutoText.
                text: root.controller.plainDisplay(modelData.label)
                icon.name: "auth-sim"
                // From the event loop: the pick takes this very button away.
                onClicked: Qt.callLater(root.controller.bindReader, modelData.id)
                Accessible.name: modelData.label
            }
        }
    }

    QQC2.BusyIndicator {
        Layout.alignment: Qt.AlignHCenter
        visible: root.uiState === CredentialController.Loading
        running: visible
    }
}
