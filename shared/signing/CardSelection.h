// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
#pragma once

#include <LibreSCRS/AgentClient/AgentCard.h>
#include <LibreSCRS/AgentClient/AgentClient.h>

#include <QList>
#include <QString>

#include <functional>
#include <optional>

/// @file
/// @brief Which card a sign flow uses, when the desk holds more than one that
///        could serve. The policy, separated from the dialog that implements
///        the asking (SignSeams) so it can be driven headlessly. Which
///        CERTIFICATE signs is asked by the `SignJob` itself.

namespace LibreKDE {

/// @brief One card put before the user by a `CardChooser`.
///
/// Value type, not a live `AgentCard*`: a chooser renders a list and answers
/// with an id, and giving it card proxies would let a dialog reach the card.
struct CardChoice
{
    QString cardId;     ///< Opaque card id — the value handed back; never parsed.
    QString readerName; ///< The reader holding it: what actually tells two cards apart on a desk.
    QString cardType;   ///< The card's type identifier; EMPTY until a read resolves it.
    /// The agent is still recognising this card: shown, so the user knows it is
    /// there, but not yet an answer. `cardId` may be empty.
    bool recognising = false;
};

/// @brief Choose one card to sign with from @p candidates (length ≥ 2).
///
/// Return the chosen card's `cardId`, or `std::nullopt` to cancel the
/// operation. Called only when the choice is genuinely AMBIGUOUS. With no
/// signing-capable card there is nothing to ask about, and with exactly one the
/// prompt would be a dialog whose only answer is the one already known — so the
/// single-card desk, which is nearly every desk, never sees it.
using CardChooser = std::function<std::optional<QString>(const QList<CardChoice>& candidates)>;

} // namespace LibreKDE

namespace LibreKDE::Signing {

/// @brief The outcome of resolving which card signs.
struct SigningCardSelection
{
    /// The card to sign with; null when none was resolved.
    LibreSCRS::AgentClient::AgentCard* card = nullptr;
    /// True only when the user was ASKED and declined. "You have no card that
    /// can sign" and "you changed your mind" are different things to tell
    /// someone, and a bare null pointer cannot tell them apart.
    bool cancelled = false;
    /// True when no card can sign yet and the agent is still recognising one: a
    /// card IS in a reader, so nobody is to be told to insert one.
    bool recognising = false;
};

/// @brief The card to sign with, asking @p chooser only when the answer is
///        genuinely ambiguous.
///
/// The rule, in full:
///   - no signing-capable card present → null card, @p chooser NOT called, and
///     `recognising` when one may still turn out to be;
///   - exactly one, and no other card still being recognised → that card,
///     @p chooser NOT called;
///   - otherwise → @p chooser is called with all of them, in the client's
///     deterministic reader order and those still being recognised last (it is
///     not waited for them), and the card whose id it returns is the
///     result. A declined choice reports `cancelled`; an id naming no card
///     yields a null card rather than a silent substitution.
///
/// @p chooser is assumed to be MODAL, and therefore to run a nested event loop
/// in which the card registry can change under it. Only values are handed to it,
/// and its answer is resolved against the registry as it stands when it returns
/// — so a card pulled out of its reader while the dialog was open comes back as
/// a null card (NOT a cancellation: the user chose, the card left) rather than
/// as a pointer to a card the client has already deleted.
///
/// The two silent cases are the point, not an optimisation: a desk with a
/// single card must never gain a dialog whose only answer is the card already
/// in the reader. The same rule governs the certificate question one step later
/// in the flow.
///
/// An empty @p chooser (a caller with no way to ask) counts as a declined
/// choice in the ambiguous case rather than silently picking one: guessing
/// between two cards is exactly what this function exists to stop.
[[nodiscard]] SigningCardSelection chooseSigningCard(LibreSCRS::AgentClient::AgentClient& client,
                                                     const LibreKDE::CardChooser& chooser);

} // namespace LibreKDE::Signing
