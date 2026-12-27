// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0

#include "CredentialController.h"

#include "Cards.h" // LibreKDE::Cards::hasCapability
#include "CredentialText.h"
#include "DisplayText.h"
#include "ErrorText.h"
#include "Readers.h"

#include <LibreSCRS/AgentClient/AgentCapabilities.h>
#include <LibreSCRS/AgentClient/AgentCard.h>
#include <LibreSCRS/AgentClient/AgentClient.h>
#include <LibreSCRS/AgentClient/AgentOperation.h>
#include <LibreSCRS/AgentClient/AgentReader.h>
#include <LibreSCRS/AgentClient/SharedAgentClient.h>
#include <LibreSCRS/AgentClient/SignOptions.h> // PinVerb, ManagePinOptions

#include <KLocalizedString>

#include <QLoggingCategory>

#include <optional>
#include <utility>

namespace {
Q_LOGGING_CATEGORY(lcCredentials, "librekde.credentials.controller")
} // namespace

namespace LibreKDE::Credentials {

// Short local spelling for the agent client library, whose credential
// vocabulary and error taxonomy this window consumes directly. The localized
// copy for that vocabulary (CredentialText, ErrorText) is keyed on these very
// types — translation stays with the host, the types stay with the library, and
// there is no second spelling of either to cross.
namespace Client = LibreSCRS::AgentClient;

CredentialController::CredentialController(QObject* parent) : CredentialController(Client::sharedAgentClient(), parent)
{}

CredentialController::CredentialController(std::shared_ptr<Client::AgentClient> client, QObject* parent)
    : QObject(parent), m_client(std::move(client))
{
    // The model must exist before the first refresh() (classify may populate /
    // clear it) and for the whole controller lifetime (CONSTANT property).
    m_model = new CredentialModel(this);
    wireClient();
    // Defer the FIRST classify to the event loop: the launcher applies the
    // explicit --reader target via bindReader() only AFTER construction (the
    // QML engine builds this object during load; main() binds afterwards, still
    // before exec()). A synchronous first refresh would take the window for one
    // with no reader named and read the only card on the desk — possibly not
    // the target's, with a CAN prompt this window could never dismiss.
    // Deferred, an explicit bind always lands first; a no-arg launch resolves
    // on the first loop turn.
    QMetaObject::invokeMethod(this, &CredentialController::refresh, Qt::QueuedConnection);
}

CredentialController::~CredentialController() = default;

void CredentialController::wireClient()
{
    if (!m_client) {
        return;
    }
    // Any registry change re-resolves the bound reader/card and re-classifies.
    connect(m_client.get(), &Client::AgentClient::readersChanged, this, &CredentialController::refresh);
    connect(m_client.get(), &Client::AgentClient::cardChanged, this, [this](const QString&) { refresh(); });
    connect(m_client.get(), &Client::AgentClient::availabilityChanged, this, [this](bool) { refresh(); });
    connect(m_client.get(), &Client::AgentClient::agentStartFinished, this, [this](Client::AgentStartResult) {
        // Every answer ends the start this window asked for; reaching the agent
        // has already re-resolved through availabilityChanged.
        if (!m_agentStarting) {
            return;
        }
        m_agentStarting = false;
        Q_EMIT agentStartingChanged();
        refresh();
    });
}

void CredentialController::bindReader(const QString& readerId)
{
    // Always refresh — a re-bind of the SAME id is a legitimate re-target (a
    // second window launch raises the existing one and re-classifies, since the
    // card may have been swapped while the window was hidden).
    //
    // An explicit re-bind that targets a DIFFERENT reader than the one the
    // binding currently resolves to is user intent to abandon the in-flight
    // verb: detach it here so refresh()'s mutation guard no longer defers the
    // re-target. A re-bind of the reader ALREADY being managed (same id, or the
    // one the window found by itself) keeps the running verb — a second launch
    // must never cancel the user's own PIN change on that card.
    if (m_mutationOp != nullptr && readerId != m_resolvedReaderId) {
        detachMutation();
        // The detach abandons the verb's mandatory post-mutation re-list, and the
        // aborted mutation may have reached the card and invalidated the agent's
        // listing cache. Clearing the list state HERE keeps the settled latch
        // from holding the window in Working — a focus-trapped scrim with a dead
        // Cancel — should the new target resolve to the very same card. Only
        // this EXPLICIT user re-bind detaches — registry events stay deferred by
        // refresh()'s mutation guard.
        resetListState();
    }
    m_readerId = readerId;
    // What is meant is the reader the number stands for NOW; kept by name, since
    // an agent restarted at any later moment numbers the readers anew.
    const Client::AgentReader* reader = m_client ? m_client->reader(readerId) : nullptr;
    m_readerName = reader != nullptr ? reader->name() : QString();
    m_readerNumberVoid = false;
    refresh();
}

bool CredentialController::agentInstalled() const
{
    return m_client && m_client->agentState() != Client::AgentState::Missing;
}

QString CredentialController::installHelpUrl()
{
    return Client::AgentClient::installHelpUrl();
}

void CredentialController::startAgent()
{
    // The start waits for the agent in local event loops, and what they deliver
    // re-binds the view the action lives in; run under the trigger, that would
    // pull the view out from under its own handler. The client library runs it
    // from the event loop instead and answers with agentStartFinished. A second
    // trigger before then starts nothing.
    if (m_agentStarting) {
        return;
    }
    if (!m_client) {
        refresh();
        return;
    }
    m_agentStarting = true;
    Q_EMIT agentStartingChanged();
    m_client->requestAgentStartLater();
}

Client::AgentReader* CredentialController::namedReader()
{
    // The agent numbers readers anew when it restarts, so after that the id may
    // belong to another reader. The raw name decides; an id that named no reader
    // while its agent was there names none afterwards.
    if (m_readerNumberVoid) {
        return nullptr;
    }
    Client::AgentReader* reader = m_client->reader(m_readerId);
    if (reader != nullptr && m_readerName.isEmpty()) {
        m_readerName = reader->name(); // it arrived after the binding
    }
    if (m_readerName.isEmpty() || (reader != nullptr && reader->name() == m_readerName)) {
        return reader;
    }
    for (Client::AgentReader* candidate : m_client->readers()) {
        if (candidate->name() == m_readerName) {
            m_readerId = candidate->id();
            return candidate;
        }
    }
    return nullptr;
}

Client::AgentReader* CredentialController::onlyReaderWithCard(bool& several) const
{
    several = false;
    // The card already managed stays managed: another one arriving is no reason
    // to put a question in front of the user in the middle of their work.
    if (Client::AgentReader* current = m_client->reader(m_resolvedReaderId);
        current != nullptr && m_card != nullptr && Readers::resolvedCard(*current) == m_card) {
        return current;
    }
    const Cards::CardsPresent cards = Cards::cardsPresent(*m_client);
    several = cards.isChoice();
    const Client::AgentCard* only = cards.only();
    return only != nullptr ? m_client->reader(only->readerId()) : nullptr;
}

void CredentialController::unbind(State state)
{
    m_resolvedReaderId.clear();
    bindCard(nullptr);
    m_model->setRecords({});
    setReaderLabel({});
    setReaderChoices(state != State::AgentUnavailable);
    setCardDetected(state == State::NoCard && !Cards::cardsPresent(*m_client).recognising.isEmpty());
    transitionTo(state);
}

void CredentialController::setReaderChoices(bool offer)
{
    QVariantList choices;
    if (offer) {
        for (Client::AgentReader* reader : m_client->readers()) {
            if (Readers::resolvedCard(*reader) != nullptr) {
                choices.append(QVariantMap{{QStringLiteral("id"), reader->id()},
                                           {QStringLiteral("label"), Readers::readerLabel(*reader)}});
            }
        }
    }
    if (choices != m_readerChoices) {
        m_readerChoices = choices;
        Q_EMIT readerChoicesChanged();
    }
}

void CredentialController::setCardDetected(bool detected)
{
    if (detected != m_cardDetected) {
        m_cardDetected = detected;
        Q_EMIT cardDetectedChanged();
    }
}

void CredentialController::refresh()
{
    // Availability first: an unreachable agent is a client-level state, not a
    // NoCard. isAvailable() is a cached, non-blocking flag.
    if (!m_client || !m_client->isAvailable()) {
        m_readerNumberVoid = !m_readerId.isEmpty() && m_readerName.isEmpty();
        unbind(State::AgentUnavailable);
        return;
    }

    // A live mutation PINS the current binding: a registry event must not
    // re-resolve/re-target it mid-verb: re-targeting bindCard() would, through
    // detachMutation(), silently cancel the user's in-flight PIN change and
    // dismiss the secure prompt. Deferring is safe: the client's death/removal
    // sweeps terminalize the op FIRST (clearing m_mutationOp in
    // onMutationDone), so the registry event that follows a genuine card loss
    // re-resolves normally, and everything else is covered by the mandatory
    // post-mutation re-list / the next registry event. An explicit re-target
    // detaches in bindReader() before reaching this guard.
    if (m_mutationOp != nullptr) {
        return;
    }

    // A named reader is the only one this window manages. When it is not there
    // the window says so and lets the user turn to another; falling back by
    // itself would aim a PIN change at a card the user did not mean.
    bool several = false;
    const bool named = !m_readerId.isEmpty();
    Client::AgentReader* reader = named ? namedReader() : onlyReaderWithCard(several);
    if (reader == nullptr) {
        unbind(named ? State::ReaderMissing : several ? State::ChooseReader : State::NoCard);
        return;
    }

    m_resolvedReaderId = reader->id();
    // Shown, never matched on: the binding is m_readerId / m_resolvedReaderId.
    // A relabel reaches here as a change of this reader (cardChanged), so the
    // label follows the agent's.
    setReaderLabel(Readers::readerLabel(*reader));
    // A card the agent is still resolving is not bound: its capabilities are
    // not judged yet, so the window rests on NoCard (never NotManageable) until
    // the end of the resolution reaches it as cardChanged and refreshes.
    bindCard(Readers::resolvedCard(*reader));
    // Not while the reader's own card is being recognised: it is about to be
    // managed.
    setReaderChoices(m_card == nullptr && !reader->hasCard());
    setCardDetected(m_card == nullptr && reader->hasCard());
    classify();
}

void CredentialController::classify()
{
    if (m_card == nullptr) {
        resetListState();
        m_model->setRecords({});
        transitionTo(State::NoCard);
        return;
    }
    // A card that does not advertise PIN management has no surface here (identity
    // reading / signing live in the plasmoid + Purpose plugin, not this window).
    if (!LibreKDE::Cards::hasCapability(*m_card, Client::Cap::PinManagement)) {
        resetListState();
        m_model->setRecords({});
        transitionTo(State::NotManageable);
        return;
    }
    // Manageable: fetch the credential list (once per bound card) and let its
    // result drive Loading → Ready/Empty.
    //
    // DELIBERATE: this runs with no user gesture beyond opening the window,
    // and on a pre-read-gated card (CAN) the listing itself raises the CAN
    // prompt. Accepted, with the reason on record: this window IS the
    // credential manager — opening it is the request for its content, unlike
    // an identity viewer firing side verbs — and only for the reader it was
    // opened for, the user's pick, or the only card on the desk.
    // If the prompt-on-open ever needs to go, the gate belongs HERE, keyed on
    // the card's pre-read method, with an explicit "load" affordance in the
    // window.
    startListCredentials();
}

void CredentialController::startListCredentials()
{
    // The mandatory post-mutation re-list (or an incidental re-classify) can run
    // after the bound card was unbound (a mid-mutation re-target or removal
    // race): with no card there is nothing to list — mirror classify()'s null
    // branch instead of dereferencing the nulled QPointer.
    if (m_card == nullptr) {
        resetListState();
        m_model->setRecords({});
        transitionTo(State::NoCard);
        return;
    }
    // Never auto-start a list while a verb is in flight: the Loading transition
    // would drop the Working scrim mid-mutation and two ops would run
    // concurrently. The mandatory relistAfterMutation() re-fetches once the
    // mutation lands (m_mutationOp is already null by then).
    if (m_mutationOp != nullptr) {
        return;
    }
    // Skip when a fetch is already in flight (m_listOp) or the list is settled
    // (a successful load, or a user-cancelled read we must not auto-re-prompt).
    // A card (re)bind clears both (resetListState), so a genuine swap/reinsert
    // re-fetches; a transient read error leaves m_listSettled false, so the next
    // card/availability event (or an explicit refresh()) re-fetches.
    if (m_listOp != nullptr || m_listSettled) {
        return;
    }
    // Non-null by contract, including for a refusal the agent makes at method
    // entry: that comes back as an operation which terminalizes immediately, so
    // the refusal reaches onListFinished as a non-Ok terminal and lands on
    // ReadFailed there — a transient read failure (NOT "unsupported"), left
    // re-fetchable, since an entry refusal never reached a prompt and
    // re-attempting cannot re-prompt.
    //
    // Which means a refused read now shows the Loading spinner for the one
    // event-loop turn before its queued terminal arrives, where it used to reach
    // ReadFailed with no spinner at all. The list-path counterpart of the mutation
    // path's extra Working state, and benign for the same reason — but stated here
    // because it IS a visible difference, and pinned as a sequence by
    // ListRefusedAtEntryLandsReadFailed rather than left to drift.
    Client::AgentOperation* op = m_card->listCredentials();
    m_listOp = op;
    // Suppress the Loading spinner while a just-finished verb's Result banner is
    // still up (the mandatory post-mutation re-list): the outcome must stay visible
    // until fresh rows land. Every other list fetch shows Loading normally.
    if (!m_showingResult) {
        transitionTo(State::Loading);
    }
    // Drive the whole outcome off the terminal `finished` alone. The Credentials
    // Result races Finished (the agent delivers it for EVERY completed attempt, Ok
    // AND error), so keying off a result signal would be order-dependent; the
    // library settles every polled value and the typed result BEFORE `finished`
    // fires, so reading them in the slot is race-free. The terminal carries no
    // arguments — the slot polls the operation instead.
    connect(op, &Client::AgentOperation::finished, this, [this, op]() { onListFinished(op); });
}

void CredentialController::onListFinished(Client::AgentOperation* op)
{
    // Release the op-latch on EVERY terminal path so a later re-classify/refresh
    // is never blocked by a stale pointer (the op is parented to the card; we just
    // drop our reference — the QPointer auto-nulls when the card reaps it).
    m_listOp = nullptr;
    // Consume the cancel-request flag on EVERY terminal path (a too-late cancel
    // can still land Ok; the flag must not leak into the next fetch).
    const bool cancelRequested = m_listCancelRequested;
    m_listCancelRequested = false;
    // Fresh rows (or a failure) have now landed: release the result-hold so the
    // Ready/Empty/ReadFailed transition below actually clears the Result banner.
    m_showingResult = false;

    const Client::OperationStatus status = op->status();
    if (status == Client::OperationStatus::Ok) {
        m_listSettled = true; // loaded — don't re-fetch on an incidental re-classify
        // Read the list ONCE. It is returned by value, so a second call would be
        // correct today — but hoisting means a later change turning it into a
        // take-once accessor cannot silently leave the second read empty.
        const Client::CredentialList records = op->credentialsResult();
        m_model->setRecords(records);
        // What a successful listing leads to is decided here, in one place, in
        // this order. First, a standalone key activation the agent answered
        // `unsupported` because its own listing had expired is tried again, and
        // nothing else happens in this turn: the window stays Working and that
        // second outcome is the one shown. The retry flag stays set until it.
        if (m_afterList.has_value()) {
            const QByteArray identity = *m_afterList;
            m_afterList.reset();
            startKeyActivation(identity, m_pendingPresentedKind);
            return;
        }
        // An empty list is a manageable card with nothing to act on (distinct from
        // NotManageable — a card outside this window's scope).
        transitionTo(records.isEmpty() ? State::Empty : State::Ready);
        // Otherwise, the keys of a PKI card are read once per binding: the PIN
        // records name the keys they protect by identity, and only the
        // certificate read describes those keys. A failed read is tried again
        // after the next listing.
        if (!m_keysRead && m_keysOp == nullptr && m_card != nullptr &&
            LibreKDE::Cards::hasCapability(*m_card, Client::Cap::Pki)) {
            startKeysRead();
        }
        return;
    }

    // A non-Ok read: the card is present but its list couldn't be read. Show the
    // neutral ReadFailed message (NOT "unsupported"). Distinguish intent:
    //   * user cancel  -> latch (re-listing after a cancelled CAN re-prompts, so
    //                     the user's choice to stop must stick until a card event).
    //                     Belt-and-braces like the mutation path: the request flag
    //                     is authoritative (a no-Result abort arrives rewritten as
    //                     Error/CommunicationError), a preserved Cancelled status
    //                     also counts;
    //   * transient err -> leave re-fetchable (next card/availability event or an
    //                     explicit refresh() retries) — no tight auto-retry loop,
    //                     since only discrete external events call classify().
    //
    // A retry the listing was to lead to cannot run without fresh ids, so the
    // `unsupported` it held back is the activation's outcome after all: shown
    // the way any mutation's outcome is shown before a re-list that failed.
    if (m_afterList.has_value()) {
        forgetKeys();
        setResult(true, m_heldKeyMessage);
        transitionTo(State::Result);
    }
    m_afterList.reset();
    m_keyRetryUsed = false;
    m_heldKeyMessage.clear();
    m_model->setRecords({});
    m_listSettled = cancelRequested || status == Client::OperationStatus::Cancelled;
    transitionTo(State::ReadFailed);
}

void CredentialController::startKeysRead()
{
    Client::AgentOperation* op = m_card->readCertificates();
    m_keysOp = op;
    connect(op, &Client::AgentOperation::finished, this, [this, op]() { onKeysFinished(op); });
}

void CredentialController::onKeysFinished(Client::AgentOperation* op)
{
    m_keysOp = nullptr;
    if (op->status() == Client::OperationStatus::Ok) {
        m_model->setKeys(op->keysResult());
        m_keysRead = true;
        return;
    }
    // Failed or cancelled: the keys stay unknown, which is never a dead end —
    // the PIN's own Activate is still offered (naming no key), and the next
    // listing reads them again.
    forgetKeys();
}

void CredentialController::forgetKeys()
{
    m_keysRead = false;
    m_model->setKeys(std::nullopt);
}

void CredentialController::forgetKeysNamedBy(bool mutationNamedKey)
{
    // A mutation that named a key may have changed that key's state, which only
    // a new certificate read can tell: the keys are unknown until the re-list
    // that follows reads them again.
    if (mutationNamedKey) {
        forgetKeys();
    }
}

void CredentialController::resetListState()
{
    if (m_listOp != nullptr) {
        // Mirror detachMutation()'s ordering — stop listening BEFORE the
        // agent-side cancel, then reap. The fire-and-forget Cancel dismisses
        // any secure prompt the abandoned read may have raised (a re-target
        // must never leave an orphaned CAN prompt behind).
        m_listOp->disconnect(this);
        m_listOp->cancel();
        m_listOp->deleteLater(); // parented to the card; reap our fetch early
        m_listOp = nullptr;
    }
    m_listSettled = false;
    m_listCancelRequested = false;
    m_showingResult = false;
}

void CredentialController::bindCard(Client::AgentCard* card)
{
    // Short-circuit only when re-binding the SAME, still-live card. With
    // `card == nullptr` we must NOT short-circuit on `m_card == card`: a removed
    // card destroys the AgentCard, so the QPointer has already auto-nulled, and
    // `nullptr == nullptr` would skip disconnecting the (already-dead) card.
    if (card != nullptr && m_card == card) {
        return;
    }
    // Binding a different (or null) card: the previous card's list is stale, so
    // reap the in-flight fetch and mark not-loaded — the ensuing classify()
    // re-fetches for the new card. An in-flight MUTATION belongs to the previous
    // binding too: detach it, or its terminal would fire the old card's result
    // banner + mandatory re-list over the new target (and, with the card
    // unbound, deref a nulled QPointer).
    resetListState();
    detachMutation();
    // The key read is the previous card's too, and only a new binding reaps it
    // — in resetListState()'s order, so the agent-side read is cancelled. The
    // model must never hold the old card's keys against the new card's PINs.
    if (m_keysOp != nullptr) {
        m_keysOp->disconnect(this);
        m_keysOp->cancel();
        m_keysOp->deleteLater();
        m_keysOp = nullptr;
    }
    forgetKeys();
    if (m_card != nullptr) {
        m_card->disconnect(this);
    }
    m_card = card;
    if (m_card != nullptr) {
        // A live card supersedes any card-removed notice still on the NoCard
        // surface (the notice must NOT be cleared on the null bind — the
        // removal itself unbinds, and the notice's whole purpose is to explain
        // that NoCard).
        setRemovalNotice({});
        // A live capability change (e.g. the agent surfaces PinManagement after a
        // pre-read unlock) re-classifies the active card.
        connect(m_card, &Client::AgentCard::changed, this, &CredentialController::classify);
    }
}

void CredentialController::detachMutation()
{
    if (m_mutationOp != nullptr) {
        // Stop listening BEFORE cancelling: the aborted op's terminal must not
        // reach onMutationDone (it describes the previous binding). The agent-side
        // Cancel also dismisses any secure prompt still up for the old card.
        m_mutationOp->disconnect(this);
        m_mutationOp->cancel();
        m_mutationOp = nullptr;
    }
    m_mutationCancelRequested = false;
    m_pendingPresentedKind = Client::CredentialKind::Unknown;
    m_mutationNamesKey = false;
    m_mutationKey.clear();
    m_afterList.reset();
    m_keyRetryUsed = false;
    m_heldKeyMessage.clear();
}

void CredentialController::cancel()
{
    // Abort whatever is in flight. A cancelled LIST emits finished(Cancelled),
    // which onListFinished lands on ReadFailed AND latches (m_listSettled) so a
    // cancelled read is not silently re-attempted (re-listing after a cancelled CAN
    // would re-prompt). A cancelled MUTATION finishes with a userCancelled/
    // Unspecified outcome, which onMutationDone renders neutrally and then re-lists.
    // At most one is live at a time (Working ⇒ mutation, Loading ⇒ list), but a
    // re-list can be in flight while Result is shown — cancelling both is safe.
    if (m_mutationOp != nullptr) {
        // Latch the user's intent BEFORE the async Cancel: the aborted op may finish
        // Error/CommunicationError with no outcome (the agent delivered no
        // userCancelled Result), so onMutationDone can only know this was a cancel
        // from this flag — and a cancel must never render as a red error banner.
        m_mutationCancelRequested = true;
        m_mutationOp->cancel();
    }
    if (m_listOp != nullptr) {
        // Latch the user's intent BEFORE the async Cancel, mirroring the mutation
        // path: an aborted list the agent answers with NO Result arrives at
        // onListFinished as Error/CommunicationError (finalizeTerminal rewrites a
        // Cancelled terminal it cannot back with a payload), so the preserved
        // status alone cannot carry the cancel latch in that half.
        m_listCancelRequested = true;
        m_listOp->cancel();
    }
}

// --- Verb flow --------------------------------------------------------------
//
// Every verb is secret-free here: the agent's secure prompter collects the PIN/
// PUK/CAN. We only mint the mutation, reflect its typed PinResult, and run the
// mandatory post-mutation re-list. Attribution: the presented kind is
// stashed at invoke time, while the record it names is still in the model.

Client::CredentialKind CredentialController::kindOf(const QString& id) const
{
    const std::optional<Client::CredentialRecord> rec = m_model->recordById(id);
    return rec ? rec->kind : Client::CredentialKind::Unknown;
}

bool CredentialController::canStartMutation() const
{
    // A verb needs a bound (manageable) card and no verb already in flight — the
    // Working scrim blocks a second click in the UI, but the invokable is public,
    // so guard here too (never mint two overlapping mutations).
    return m_card != nullptr && m_mutationOp == nullptr;
}

void CredentialController::changePin(const QString& id)
{
    if (!canStartMutation()) {
        return;
    }
    m_pendingPresentedKind = kindOf(id);
    // Change: the holder replaces a known-good secret with a new one — the verb
    // whose documented meaning is exactly that, not merely the one spelled alike.
    beginMutation(m_card->managePin(id, Client::PinVerb::Change), m_pendingPresentedKind);
}

void CredentialController::activate(const QString& id)
{
    if (!canStartMutation()) {
        return;
    }
    m_pendingPresentedKind = kindOf(id);
    // Name in the same flow the ONE key of this PIN on offer, so the holder is
    // not asked for the (spent) transport value a second time. None, several,
    // or keys not known yet: the step names no key and offers no choice — such
    // keys are activated one by one afterwards. The option bag is a typed struct
    // with a CLOSED field set and no pass-through, so this is the only
    // structural option this verb can carry.
    const QByteArray key = m_model->combinedStepKey(id).value_or(QByteArray());
    const Client::ManagePinOptions options{.activateKey = key};
    // ActivatePin: this record is a TRANSPORT secret being moved to operational
    // (first use), which is the enumerator's documented meaning.
    beginMutation(m_card->managePin(id, Client::PinVerb::ActivatePin, options), m_pendingPresentedKind, key);
}

void CredentialController::activateSigningKey(const QString& keyIdentityHex)
{
    if (!canStartMutation()) {
        return;
    }
    // Only an identity the model offers: 32 bytes, spelled exactly in hex, and
    // listed in some PIN's activationKeys. Anything else starts nothing.
    const QByteArray hex = keyIdentityHex.toLatin1();
    const QByteArray identity = QByteArray::fromHex(hex);
    if (identity.size() != 32 || identity.toHex() != hex.toLower()) {
        return;
    }
    const std::optional<Client::KeyInfo> key = m_model->keyOnOffer(identity);
    if (!key.has_value()) {
        return;
    }
    // A fresh activation: its own one retry.
    m_afterList.reset();
    m_keyRetryUsed = false;
    m_heldKeyMessage.clear();
    // Attribution: the PIN that guards this key, not a presumed signing PIN.
    startKeyActivation(identity, key->pinId.has_value() ? kindOf(*key->pinId) : Client::CredentialKind::Unknown);
}

void CredentialController::startKeyActivation(const QByteArray& identity, Client::CredentialKind presented)
{
    m_pendingPresentedKind = presented;
    beginMutation(m_card->activateSigningKey(identity), presented, identity, /*standalone=*/true);
}

void CredentialController::requestUnblock(const QString& id)
{
    // Don't raise the confirm sheet mid-mutation: a later confirmUnblock would
    // silently no-op on canStartMutation(), leaving a dead-end sheet. Gate the
    // pre-flight on the same condition as the verbs it leads to.
    if (!canStartMutation()) {
        return;
    }
    // Client-side pre-flight only: surface the PUK's remaining unblock budget and
    // launch the sheet. No card I/O here — the PUK is entered in the agent's
    // prompter after the user confirms (confirmUnblock).
    QString budget;
    const int pukRow = m_model->rowOfKind(Client::CredentialKind::Puk);
    if (pukRow >= 0) {
        const QString pukId = m_model->data(m_model->index(pukRow), CredentialModel::IdRole).toString();
        if (const auto puk = m_model->recordById(pukId)) {
            // The PUK's remaining unblock capacity is its usage budget ("a PUK
            // good for N unblocks", usesLeft/usesMax) — the count the holder
            // spends one of here. Attributed to the PUK (the sheet carries no
            // header). NOT the DOCP reset counter (unblocksLeft), which counts
            // retry-counter resets, not PIN unblocks.
            const QString who = LibreKDE::CredentialText::kindName(Client::CredentialKind::Puk);
            if (puk->usesLeft.has_value()) {
                budget = puk->usesMax.has_value()
                             ? ki18ndc("librekde", "unblock sheet: %1 PUK name, %2/%3 remaining/total unblocks",
                                       "%1: %2 of %3 unblocks left")
                                   .subs(who)
                                   .subs(*puk->usesLeft)
                                   .subs(*puk->usesMax)
                                   .toString()
                             : ki18ndc("librekde", "unblock sheet: %1 PUK name, %2 remaining unblocks",
                                       "%1: %2 unblocks left")
                                   .subs(who)
                                   .subs(*puk->usesLeft)
                                   .toString();
            }
        }
    }
    Q_EMIT unblockConfirmRequested(id, budget);
}

void CredentialController::confirmUnblock(const QString& id)
{
    if (!canStartMutation()) {
        return;
    }
    // Attribution: unblock presents the PUK, so the result's counters
    // describe the PUK — regardless of which PIN is being unblocked.
    m_pendingPresentedKind = Client::CredentialKind::Puk;
    // Unblock: a blocked credential recovered through its PUK path — the
    // enumerator that names that recovery, which is what this flow does.
    beginMutation(m_card->managePin(id, Client::PinVerb::Unblock), m_pendingPresentedKind);
}

void CredentialController::beginMutation(Client::AgentOperation* op, Client::CredentialKind presented,
                                         const QByteArray& namedKey, bool standalone)
{
    m_pendingPresentedKind = presented;
    m_mutationNamesKey = !namedKey.isEmpty();
    m_mutationKey = standalone ? namedKey : QByteArray();
    // A fresh verb obsoletes any earlier removal notice — INCLUDING one whose
    // verb the agent refuses at method entry: a refusal now travels through the
    // ordinary terminal, which lands after this, so a stale card-removed notice
    // can no longer survive under the new verb's own Result surface.
    setRemovalNotice({});
    // The verb was launched from the Result state while the previous mutation's
    // mandatory re-list was still in flight (its rows not yet landed). Detach that
    // re-list so its terminal doesn't clobber the Working state we're entering — the
    // new mutation runs its own re-list afterwards. (canStartMutation already barred
    // re-entry while a mutation op is live, so only a re-list can be in flight here.)
    // This now also covers a verb the agent refuses: the refusal's own terminal
    // arrives on the event loop, so a re-list left attached could still land first.
    // The already-loaded rows stay in the model, so the dashboard under a refusal
    // notice remains actionable; dropping the settled latch only means the next
    // card/availability event (or an explicit refresh()) re-fetches.
    if (m_listOp != nullptr) {
        resetListState();
    }
    m_mutationOp = op;
    m_mutationCancelRequested = false; // a fresh verb — no cancel requested yet
    // Entered even for a verb the agent refuses at method entry, whose terminal is
    // already known at minting time: the library QUEUES that terminal rather than
    // emitting it from the minting call, so Working is real (briefly) and the
    // window bounces to Result on the next event-loop turn. Nothing may return
    // before this point — a refusal that skipped Working would leave the scrim's
    // state sequence different from every other outcome's.
    transitionTo(State::Working);
    // Drive the outcome off the terminal `finished` alone — NOT a result signal
    // (which races Finished). By `finished`, pinResult() is guaranteed populated (the
    // Credentials Result is delivered for every completed attempt, Ok AND soft-fail),
    // so reading it in onMutationDone is race-free. The terminal carries no
    // arguments — the slot polls the operation. Connecting AFTER the mint is safe:
    // an operation already terminal when minted queued its terminal, delivered once
    // we return to the event loop.
    connect(op, &Client::AgentOperation::finished, this, [this, op]() { onMutationDone(op); });
}

void CredentialController::onMutationDone(Client::AgentOperation* op)
{
    m_mutationOp = nullptr;
    // Read the mutation result ONCE. It is returned by value, so a second call
    // would be correct today — but hoisting means a later change turning it into a
    // take-once accessor cannot silently leave the second read empty.
    const Client::PinResult result = op->pinResult();
    const Client::CredentialOutcome outcome = result.outcome;
    const Client::ErrorCode errorCode = op->errorCode();
    // Whether this mutation named a key, and which key a standalone activation
    // named — consumed here, on every terminal path.
    const bool namedKey = m_mutationNamesKey;
    const QByteArray standaloneKey = m_mutationKey;
    m_mutationNamesKey = false;
    m_mutationKey.clear();

    // A cancel is the user's OWN action — it must never render as a red error banner.
    // Detect it from either the request flag (authoritative: an aborted op the agent
    // didn't answer with a userCancelled Result finishes Error/CommunicationError
    // with `pinResult` at default Unspecified, so only the flag knows) OR a terminal
    // Cancelled status — EXCEPT when that status was manufactured by the client-side
    // death sweeps: the client terminates live ops with Cancelled + CardRemoved
    // (card pulled) / CommunicationError (agent vanished). Those are external
    // terminations, not the user's choice, and deserve truthful feedback.
    const bool sweepTerminated =
        errorCode == Client::ErrorCode::CardRemoved || errorCode == Client::ErrorCode::CommunicationError;
    const bool cancelled =
        m_mutationCancelRequested || (op->status() == Client::OperationStatus::Cancelled && !sweepTerminated);
    // Consumed on EVERY terminal path, INCLUDING the refusal branch below, or the
    // flag would leak into the next verb and render it a silent cancel.
    m_mutationCancelRequested = false;

    // A refusal the AGENT NAMED: the verb was rejected at method entry, so it never
    // reached the card and there is no outcome to render — which of the several
    // names sharing one coarse classification it was decides the recovery, and only
    // this axis carries that. Deliberately BEFORE the outcome path, whose
    // Unspecified arm would otherwise paint every refusal with one red "the
    // operation did not complete".
    //
    // A DISENGAGED optional is NOT this case and must not be swept in here: it is
    // what every operation that genuinely ran reports (success, invalidPin, a card
    // pull, a cancel), and also what a failure the peer never named reports (no
    // agent, timeout, broken connection, a reply outside the wire contract). Those
    // fall through to the outcome path, where the shared rule composes the
    // transport failure's own localized copy from both failure axes. Attributing
    // them to a refusal the agent never made would name the card as the author of
    // a local fault and offer the wrong recovery.
    if (const std::optional<Client::SyncError> named = op->syncError(); named.has_value()) {
        // A refusal is the attempt's final outcome: no retry of it follows.
        m_afterList.reset();
        m_keyRetryUsed = false;
        m_heldKeyMessage.clear();
        handleRefusal(*named, op, namedKey);
        return;
    }

    // A card pulled mid-verb usually terminalizes client-side (the sweep) before the
    // agent's own Result(cardRemoved) can arrive, leaving the outcome Unspecified —
    // surface the truthful cardRemoved copy instead of a generic failure sentence.
    Client::CredentialOutcome effective = outcome;
    if (!cancelled && outcome == Client::CredentialOutcome::Unspecified &&
        errorCode == Client::ErrorCode::CardRemoved) {
        effective = Client::CredentialOutcome::CardRemoved;
    }

    // resultIsError: neutral (Ok / userCancelled) → not an
    // error; everything else (invalidPin, blocked, keyActivationFailed, …) → error —
    // EXCEPT a cancel is forced neutral regardless of the raw outcome. A partial
    // bring-up (keyActivationFailed) needs no special
    // case: the message says the key step failed, and the re-list and key read below
    // then offer that key's own Activate button — we never re-request the spent
    // transport value.
    const bool isError =
        !cancelled && !LibreKDE::CredentialText::isNeutral(effective) && effective != Client::CredentialOutcome::Ok;
    const QString message = [&]() -> QString {
        if (cancelled) {
            // A cancel with no real outcome shows no banner; when a genuine outcome
            // IS present its text still renders (informationally — never red, since
            // isError is false). Gated OUT of the composed rule below, which can
            // never return empty and would hand someone who pressed Cancel a "did
            // not finish" sentence they did not need.
            return effective == Client::CredentialOutcome::Unspecified
                       ? QString()
                       : LibreKDE::CredentialText::outcomeMessage(effective, m_pendingPresentedKind,
                                                                  result.retriesLeft);
        }
        if (effective == Client::CredentialOutcome::Unspecified) {
            // The attempt reported no outcome at all and was not a card pull: the
            // failure lives on the operation's two failure axes, not in the
            // credential vocabulary. Compose it with the shared rule, which
            // consults both and can never return empty — rather than the credential
            // vocabulary's one generic sentence, which names neither axis.
            return LibreKDE::ErrorText::forOutcome(errorCode, op->callError(), op->messageKey(), op->messageFallback());
        }
        return LibreKDE::CredentialText::outcomeMessage(effective, m_pendingPresentedKind, result.retriesLeft);
    }();

    // The agent finds the key in the snapshot of its last listing, which
    // expires after a while idle, so a FIRST `unsupported` of a standalone
    // activation may mean only that. It is not shown and is not the end: the
    // identity waits for the next successful listing (onListFinished), which
    // the ordinary re-list below provides, and is then tried once more. That
    // retry presents nothing — `unsupported` arrives before any prompt — and
    // its outcome, whatever it is, is final.
    if (!standaloneKey.isEmpty() && !cancelled && effective == Client::CredentialOutcome::Unsupported &&
        !m_keyRetryUsed) {
        m_keyRetryUsed = true;
        m_afterList = standaloneKey;
        m_heldKeyMessage = message;
        relistAfterMutation();
        return;
    }
    m_afterList.reset();
    m_keyRetryUsed = false;
    m_heldKeyMessage.clear();
    setResult(isError, message);
    forgetKeysNamedBy(namedKey);

    // A mutation terminated by a card pull has no dashboard to return to and no
    // card to re-list: the removal registry event that follows the sweep lands
    // NoCard, where the Result banner never renders. Carry the truthful outcome
    // on the NoCard surface instead (removalNotice — the placeholder's
    // explanation) and skip the mandatory re-list. Result is still entered so
    // the outcome renders even if the card object outlives the pull (e.g. the
    // agent reported cardRemoved while the registry still lists the card).
    if (effective == Client::CredentialOutcome::CardRemoved) {
        setRemovalNotice(message);
        transitionTo(State::Result);
        return;
    }

    transitionTo(State::Result);

    // Mandatory re-list: this mutation reached the card, so the agent invalidated its
    // listing cache. We ALWAYS re-list — including a neutral userCancelled, where the
    // re-list is harmless (the agent's secret cache is untouched, so the cached CAN is
    // reused and nothing re-prompts). Always re-listing is the simplest rule that
    // guarantees the listing-cache invalidation contract before any further action.
    relistAfterMutation();
}

void CredentialController::handleRefusal(Client::SyncError named, Client::AgentOperation* op, bool namedKey)
{
    // The arms that re-list treat the keys as the outcome path does; the two
    // that do not re-list leave them as they were (the request never reached
    // the card, and nothing would read them again).
    // Four arms, and what separates them is not only the copy: it is whether the
    // listing the dashboard is showing is still TRUE. Re-listing where the ids went
    // stale and NOT re-listing where the request never reached the card are opposite
    // decisions for opposite reasons, and swapping them would be invisible to a
    // build. The coarse classifications cannot tell these four apart —
    // UnknownCredential and InvalidRequest share one, and the rate-limit refusal
    // reports no call-level failure at all — which is why the branch is on the name.
    switch (named) {
    case Client::SyncError::UnknownCredential:
        // The agent dropped its listing cache (the id we sent is stale). Recover the
        // fresh ids with a re-list; show a neutral "refreshed" notice, never a red
        // error — the user did nothing wrong.
        setResult(false, ki18nd("librekde", "The card's credentials changed; the list was refreshed.").toString());
        transitionTo(State::Result);
        forgetKeysNamedBy(namedKey);
        relistAfterMutation();
        return;
    case Client::SyncError::RateLimited:
        // The request never reached the card, so the listing is still valid — no
        // re-list. A neutral "please wait" over the (still usable) dashboard; the user
        // retries when ready.
        setResult(false, ki18nd("librekde", "Please wait a moment before trying again.").toString());
        transitionTo(State::Result);
        return;
    case Client::SyncError::InvalidRequest:
        // Not a client-bug invariant: the agent maps a REAL, user-reachable card
        // condition — two records with identical labels — onto this wire error, so a
        // user clicking Change on such a card lands here. Log for diagnostics and
        // surface a neutral notice; NO re-list — the condition is persistent for the
        // card, so a re-fetch cannot clear it. A dedicated wire error for ambiguous
        // credentials is the planned follow-up once every mirror can be extended
        // together; the client keeps handling this one gracefully regardless.
        // Quoted deliberately: the fallback can carry card-derived text, and
        // QDebug's quoting escapes control characters — an embedded newline must
        // not be able to forge a journal line. The UI side already treats these
        // strings as hostile (plainDisplay); the log side does too.
        qCWarning(lcCredentials) << "credential verb refused as InvalidRequest:" << op->messageFallback();
        setResult(false, ki18nd("librekde", "The card refused the request.").toString());
        transitionTo(State::Result);
        return;
    default:
        break;
    }
    // Any OTHER name the agent refused with: a neutral generic notice plus a
    // defensive re-list, so the window recovers to a fresh, actionable dashboard
    // rather than a red banner. Reached only for a name that IS in the wire
    // vocabulary but is not one of the three above — the arm deliberately keeps a
    // `default`, because that vocabulary is append-only and a name added to it must
    // land somewhere sensible without this file changing.
    //
    // The two coarse axes are logged rather than the name, whose own integers are
    // explicitly not wire-significant and would mislead a reader comparing logs
    // across builds. Only `errorCode` is wire-frozen and append-only, so only it is
    // stable in that sense; `callError` is a client-local classification with no
    // such promise and is logged for the extra separation it gives between refusals
    // sharing an error code, not because its number is durable.
    // Quoted deliberately (see the InvalidRequest arm): the fallback is
    // agent-supplied and must not be able to forge journal lines.
    qCWarning(lcCredentials) << "credential verb refused at method entry (error code"
                             << static_cast<int>(op->errorCode()) << ", call error" << static_cast<int>(op->callError())
                             << "):" << op->messageFallback();
    setResult(false, ki18nd("librekde", "The action could not be started.").toString());
    transitionTo(State::Result);
    forgetKeysNamedBy(namedKey);
    relistAfterMutation();
}

void CredentialController::relistAfterMutation()
{
    // Drop the settled latch + any stale list op, then re-fetch — but hold the Result
    // banner up (m_showingResult) so the just-computed outcome stays visible while the
    // fresh list loads underneath. onListFinished releases the hold and moves to
    // Ready/Empty (or ReadFailed) once new rows land, which is what finally clears the
    // banner. resetListState() clears m_showingResult, so it is set AFTER.
    resetListState();
    m_showingResult = true;
    startListCredentials();
}

QString CredentialController::plainDisplay(const QString& text)
{
    // The shared rule (see the header note and DisplayText.h): one rich-text
    // neutralizer for every host surface, re-exposed here as the QML seam.
    return DisplayText::plainDisplay(text);
}

void CredentialController::setResult(bool isError, const QString& message)
{
    if (m_resultIsError == isError && m_resultMessage == message) {
        return;
    }
    m_resultIsError = isError;
    m_resultMessage = message;
    Q_EMIT resultChanged();
}

void CredentialController::setRemovalNotice(const QString& notice)
{
    if (m_removalNotice == notice) {
        return;
    }
    m_removalNotice = notice;
    Q_EMIT removalNoticeChanged();
}

void CredentialController::transitionTo(State next)
{
    if (next == m_state) {
        return;
    }
    m_state = next;
    Q_EMIT stateChanged();
}

void CredentialController::setReaderLabel(const QString& label)
{
    if (m_readerLabel == label) {
        return;
    }
    m_readerLabel = label;
    Q_EMIT readerLabelChanged();
}

} // namespace LibreKDE::Credentials
