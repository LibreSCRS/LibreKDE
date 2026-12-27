// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PlasmaComponents
import org.librescrs.smartcard

// "Sign a file…" — the card-first signing entry, shown only in the PKI-capable
// states. Asks for an input through the FileDialog in CardView, which hands it
// to smartCard.signFile(); that drives the shared SignJob core (the same one
// the Purpose Share action uses). The agent raises its own PIN prompter. The
// action is never-blank: the certificate question when the card holds several,
// a busy-disabled button while a sign is in flight, and an inline result
// affordance (success confirmation / localized error) after.
//
// Every surface here is READER-SCOPED: signingBusy, signPhase, signQuestion and
// signResult all answer for the card currently displayed, so a sign running on
// another reader neither spins this card's spinner nor disables its button, and
// neither its question nor its outcome ever lands on this card.
ColumnLayout {
    id: signAction

    // This widget's own controller instance (per-widget state; see main.qml).
    required property SmartCard smartCard

    // SmartCardHandler::SignOutcome, mirrored here as named constants the same
    // way CardActionBar mirrors the card states — no C++/QML enum plumbing for
    // a presentation-only value.
    readonly property int outcomeNone: 0
    readonly property int outcomeSucceeded: 1
    readonly property int outcomeFailed: 2

    readonly property var result: smartCard.signResult

    Layout.alignment: Qt.AlignHCenter
    Layout.fillWidth: true
    spacing: Kirigami.Units.smallSpacing

    // The banner's text, composed from the displayed reader's outcome.
    // plainDisplay on both payloads: the filename is user/download-controlled
    // and the error text is agent-derived, while InlineMessage's label renders
    // AutoText (no textFormat knob) — a name like "<a href=…>doc</a>.pdf" must
    // never become a styled link in the result banner.
    readonly property string resultText: {
        if (result.outcome === outcomeFailed)
            return smartCard.plainDisplay(result.message)
        if (result.outcome !== outcomeSucceeded)
            return ""

        const outputPath = result.outputPath
        const shown = smartCard.plainDisplay(outputPath.substring(outputPath.lastIndexOf("/") + 1))
        // certLabel is non-empty only when the card carried SEVERAL signing
        // certificates and the user chose one: the result confirms which.
        //
        // The level is what the agent REPORTS having produced, not what was
        // asked for — nothing here asks. It is shown uppercased, the way the
        // AdES levels are written (B-T), and omitted entirely when the agent
        // reported none rather than shown as a blank.
        const certLabel = result.certLabel
        const level = result.level
        if (level.length > 0) {
            return certLabel.length > 0
                ? i18nc("@info:status a file was signed with the certificate the user chose; %1 file name, %2 certificate name, %3 AdES conformance level such as B-T",
                        "Signed %1 with certificate %2 at %3",
                        shown,
                        smartCard.plainDisplay(certLabel),
                        level.toUpperCase())
                : i18nc("@info:status a file was signed; %1 file name, %2 AdES conformance level such as B-T",
                        "Signed %1 at %2", shown, level.toUpperCase())
        }
        return certLabel.length > 0
            ? i18nc("@info:status a file was signed with the certificate the user chose; %1 file name, %2 certificate name",
                    "Signed %1 with certificate %2",
                    shown,
                    smartCard.plainDisplay(certLabel))
            : i18nc("@info:status a file was signed", "Signed %1", shown)
    }

    // Inline result affordance (never-blank / "wow"): a success confirmation
    // naming the written artifact, or the agent's own localized error. It
    // PERSISTS until the user dismisses it or a new sign on THIS card
    // supersedes it — including across a chip switch and a popup close, since
    // the handler holds it per reader and this is a pure binding onto that.
    //
    // Dismissal goes through an action rather than `showCloseButton`: Kirigami's
    // built-in close button writes `visible = false` on the message itself,
    // which would destroy the binding below for good — the next result would
    // then never appear.
    Kirigami.InlineMessage {
        Layout.fillWidth: true
        visible: signAction.result.outcome !== signAction.outcomeNone
        text: signAction.resultText
        type: signAction.result.outcome === signAction.outcomeFailed
              ? Kirigami.MessageType.Error : Kirigami.MessageType.Positive
        actions: [
            Kirigami.Action {
                icon.name: "dialog-close"
                text: i18nc("@action:button dismiss the signing result message", "Dismiss")
                displayHint: Kirigami.DisplayHint.IconOnly
                onTriggered: signAction.smartCard.dismissSignResult()
            }
        ]
    }

    // The card holds several signing certificates and the sign waits for the
    // user to say which one. Asked here, in the popup itself; nothing is
    // chosen beforehand, and a click on a row is the choice.
    ColumnLayout {
        id: question

        readonly property var certificates: signAction.smartCard.signQuestion

        Layout.fillWidth: true
        visible: certificates.length > 0
        spacing: Kirigami.Units.smallSpacing

        PlasmaComponents.Label {
            Layout.fillWidth: true
            text: i18nc("@label above the list of signing certificates on the card", "Which certificate do you want to sign with?")
            wrapMode: Text.Wrap
        }

        PlasmaComponents.ScrollView {
            Layout.fillWidth: true
            // Grows with the rows up to a bound, then scrolls: the popup's
            // height is fixed and the card's own view needs room above.
            Layout.preferredHeight: Math.min(certificateRows.implicitHeight, Kirigami.Units.gridUnit * 12)

            contentWidth: availableWidth

            // A plain column, not a ListView: a view makes one of its rows the
            // current one by itself, which would read as a suggestion.
            ColumnLayout {
                id: certificateRows
                width: parent.width
                spacing: 0

                Repeater {
                    objectName: "signQuestionRows"
                    model: question.certificates
                    delegate: PlasmaComponents.ItemDelegate {
                        id: row
                        required property var modelData
                        readonly property string details:
                            [modelData.purpose, modelData.issuer, modelData.validUntil].filter(part => part.length > 0).join(" — ")

                        Layout.fillWidth: true
                        onClicked: signAction.smartCard.answerSignQuestion(modelData.certId)
                        Accessible.role: Accessible.Button
                        Accessible.name: details.length > 0 ? modelData.name + " — " + details : modelData.name

                        // PlainText: the names come from the card.
                        contentItem: ColumnLayout {
                            spacing: 0
                            PlasmaComponents.Label {
                                Layout.fillWidth: true
                                text: row.modelData.name
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                            }
                            PlasmaComponents.Label {
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: row.details
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                font: Kirigami.Theme.smallFont
                                opacity: 0.8
                            }
                        }
                    }
                }
            }
        }

        PlasmaComponents.Button {
            Layout.alignment: Qt.AlignHCenter
            text: i18nc("@action:button do not sign with any of the listed certificates", "Cancel")
            icon.name: "dialog-cancel"
            onClicked: signAction.smartCard.cancelSignQuestion()
            Accessible.role: Accessible.Button
            Accessible.name: text
        }
    }

    // In-flight progress: a running spinner + phase-aware status line
    // so the popup is never a frozen disabled button. Covers the pre-PIN card
    // read AND the post-PIN AdES work. signPhase, not operationPhase: the two
    // can genuinely run at once now (a read on this card while another reader
    // signs), so the sign spinner reads the sign's own phase.
    RowLayout {
        Layout.alignment: Qt.AlignHCenter
        spacing: Kirigami.Units.smallSpacing
        visible: signAction.smartCard.signingBusy && !question.visible
        PlasmaComponents.BusyIndicator {
            running: parent.visible
            Layout.preferredHeight: Kirigami.Units.iconSizes.small
            Layout.preferredWidth: Kirigami.Units.iconSizes.small
        }
        PlasmaComponents.Label {
            text: signAction.smartCard.operationPhaseLabel(signAction.smartCard.signPhase)
            opacity: 0.8
        }
    }

    PlasmaComponents.Button {
        Layout.alignment: Qt.AlignHCenter
        text: i18nc("@action:button sign a document with the smart card", "Sign a file…")
        // "document-sign" is a stock Breeze action icon (breeze-icons actions/*),
        // verified present, so the button always renders with an icon.
        icon.name: "document-sign"
        visible: !question.visible
        // Never a dead affordance while THIS card's sign is in flight
        // (never-blank). Another reader signing leaves this button live — that
        // is the whole point of the reader-scoped flag.
        enabled: !signAction.smartCard.signingBusy
        // The card is taken here, not when the file is accepted: another card
        // may be on display by then. The dialog is CardView's, for the same
        // reason: this very button may be gone.
        onClicked: signAction.smartCard.beginFileChoice()

        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.description: i18nc("@info:whatsthis sign a file button",
                                      "Choose a file and sign it with this card.")
    }
}
