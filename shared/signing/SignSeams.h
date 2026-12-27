// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
#pragma once

#include "CardSelection.h" // LibreKDE::CardChooser

/// @file
/// @brief The QtWidgets questions of a sign flow: which card and which signing
///        certificate. Co-located with the `SignJob` core so the signing path
///        and its default GUI live in ONE lib (Qt6::Widgets is a PRIVATE dep of
///        librekde-signing). Consumed by the Purpose plugin, a QApplication
///        host; the plasmoid answers the job from its own popup instead (a
///        QML/Plasma popup must never raise a parentless QWidget dialog), so it
///        does NOT consume these.
///
/// Both dialogs list every candidate, choose none of them beforehand and keep
/// OK disabled until the user does. The answer is the row's POSITION, never its
/// text: two candidates can legitimately read the same (certificates issued
/// together, identical readers holding unread cards), and a lookup by text
/// would silently take the first of them.

namespace LibreKDE {
class SignJob;
}

namespace LibreKDE::Signing {

/// @brief Answer @p job's `certificateChoiceRequested` from a modal dialog
///        listing each certificate's name, purpose, issuer and expiry date.
///        Closing the dialog declines. The dialog goes away with the question:
///        when the job ends first (the card was pulled) or is destroyed.
///        No nested event loop runs. Creates nothing until the job asks.
void askForCertificateInDialog(LibreKDE::SignJob& job);

/// @brief A `CardChooser` backed by a modal dialog listing the candidate cards,
///        labelled by the reader holding each one.
///
/// Only ever invoked with more than one candidate (see `chooseSigningCard`), so
/// constructing it costs nothing on the single-card desk that never sees it.
[[nodiscard]] LibreKDE::CardChooser widgetCardChooser();

} // namespace LibreKDE::Signing
