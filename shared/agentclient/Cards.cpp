// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
#include "Cards.h"

#include <LibreSCRS/AgentClient/AgentCapabilities.h> // capabilityBits(), has()
#include <LibreSCRS/AgentClient/AgentReader.h>

#include "Readers.h"

namespace LibreKDE::Cards {

bool hasCapability(const LibreSCRS::AgentClient::AgentCard& card, std::uint32_t cap)
{
    return LibreSCRS::AgentClient::has(LibreSCRS::AgentClient::capabilityBits(card.capabilities()), cap);
}

CardsPresent cardsPresent(LibreSCRS::AgentClient::AgentClient& client, std::optional<std::uint32_t> cap)
{
    CardsPresent out;
    for (LibreSCRS::AgentClient::AgentReader* reader : client.readers()) {
        if (reader == nullptr) {
            continue;
        }
        // A card still being resolved has no capabilities yet; it is told apart
        // by rule, not because its empty set happens to match nothing.
        if (LibreSCRS::AgentClient::AgentCard* card = Readers::resolvedCard(*reader)) {
            if (!cap.has_value() || hasCapability(*card, *cap)) {
                out.ready << card;
            }
        } else if (reader->hasCard()) {
            out.recognising << reader;
        }
    }
    return out;
}

} // namespace LibreKDE::Cards
