// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
#pragma once
#include <LibreSCRS/AgentClient/AgentCard.h>
#include <LibreSCRS/AgentClient/AgentClient.h>
#include <LibreSCRS/AgentClient/AgentReader.h>

#include <QList>

#include <cstdint>
#include <optional>

/// @file
/// @brief Host-side card capability predicates over the agent client's
///        deterministic `readers()` view. Sibling of Readers.h: pure functions
///        of the client's own registry, which the client library deliberately
///        does not carry, so the hosts share ONE copy here instead of each
///        surface re-adding its own.
///
/// Deliberately NOT promoted into `LibreAgent::ClientQt`. Which card a surface
/// reaches for is host POLICY, and the client library's contract is to publish
/// the registry, not to pick from it — the same call this repo already made for
/// the plugin-directory reporting it kept host-side.

namespace LibreKDE::Cards {

/// @brief Does @p card advertise @p cap?
///
/// The client publishes a card's capabilities as stable TOKENS; the pure
/// resolvers consume a bitfield. `capabilityBits()` is the exact inverse of the
/// tokenizer — a bit this build has no name for round-trips as `bit<i>` rather
/// than being dropped — so the round-trip is lossless, which is why every
/// caller may ask this question in bit terms.
[[nodiscard]] bool hasCapability(const LibreSCRS::AgentClient::AgentCard& card, std::uint32_t cap);

/// @brief The cards on the desk, as far as picking one of them for the user goes.
struct CardsPresent
{
    /// The cards that would do, in the client's deterministic id-sorted reader
    /// order, so two surfaces asking of the same registry see the same list.
    QList<LibreSCRS::AgentClient::AgentCard*> ready;
    /// Readers with a card the agent is still recognising. Any of them may turn
    /// out to do as well, so they count: taking the one that is ready would be
    /// a pick made by reading speed.
    QList<LibreSCRS::AgentClient::AgentReader*> recognising;

    /// The user has to say which: something can be picked, and it is not all
    /// there is. An answer for this moment that waits for nothing, so a card
    /// that is never recognised costs a question, not a stall.
    [[nodiscard]] bool isChoice() const
    {
        return !ready.isEmpty() && ready.size() + recognising.size() > 1;
    }
    /// The one card that needs no question, else null.
    [[nodiscard]] LibreSCRS::AgentClient::AgentCard* only() const
    {
        return ready.size() == 1 && recognising.isEmpty() ? ready.first() : nullptr;
    }
};

/// @brief What is on the desk for a caller that needs @p cap, or that any card
///        will do for. The one rule for every surface that may pick a card by
///        itself.
[[nodiscard]] CardsPresent cardsPresent(LibreSCRS::AgentClient::AgentClient& client,
                                        std::optional<std::uint32_t> cap = std::nullopt);

} // namespace LibreKDE::Cards
