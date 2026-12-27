// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
import QtQuick
import QtQuick.Dialogs
import org.librescrs.smartcard

// What the popup shows. Auto mode holding two or more cards -> master-detail; a
// single card (or a widget bound to one reader) collapses straight to the
// detail. The capability-state switch itself (incl. UnknownCard /
// AgentUnavailable + the state fade) lives in CardDetail.qml.
Loader {
    id: cardView

    // This widget's own controller instance (per-widget state; see main.qml).
    required property SmartCard smartCard

    sourceComponent: smartCard.boundReaderName === "" && smartCard.readersWithCards.length >= 2
                     ? multiCardComp : detailComp

    // The same fade-in on the master-detail <-> single-detail swap.
    onLoaded: viewFade.reveal(item)
    FadeIn { id: viewFade }

    Component { id: detailComp;    CardDetail     { smartCard: cardView.smartCard } }
    Component { id: multiCardComp; MultiCardState { smartCard: cardView.smartCard } }

    // Here rather than beside the button that asks for it: a card coming or
    // going swaps the page the button is on, and would take the dialog with it.
    FileDialog {
        id: signFileDialog
        title: i18nc("@title:window choose a file to sign", "Choose a file to sign")
        fileMode: FileDialog.OpenFile
        onAccepted: cardView.smartCard.signFile(selectedFile)
    }
    Connections {
        target: cardView.smartCard
        function onFileChoiceRequested() { signFileDialog.open() }
    }
}
