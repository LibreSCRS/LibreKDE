// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
#include "CredentialModel.h"

#include "CredentialText.h"

#include <KLocalizedString>

#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <utility>

namespace LibreKDE::Credentials {

// Short local spelling for the agent client library, which owns the credential
// record and its vocabulary. The localized copy this model renders
// (CredentialText) is keyed on those same types, so a record's kind/state goes
// straight from the wire value to its display string with nothing in between.
namespace Client = LibreSCRS::AgentClient;

namespace {

// The counters line: each present counter as "<Type>: m of n" (or "<Type>: m"
// when the card exposed no max), the type naming retry vs usage. The credential
// kind is shown once in the delegate header, so no per-counter kind prefix. The
// DOCP reset counter (unblocksLeft, tag 99) is intentionally NOT rendered — its
// meaning is applet-specific and it has no max; it stays on the wire, unshown.
// Returns empty when the record carries no rendered counter.
QString countersText(const Client::CredentialRecord& r)
{
    QStringList parts;
    if (r.retriesLeft.has_value()) {
        parts
            << (r.retriesMax.has_value()
                    ? ki18ndc("librekde", "retry counter: remaining of maximum", "Attempts: %1 of %2")
                          .subs(*r.retriesLeft)
                          .subs(*r.retriesMax)
                          .toString()
                    : ki18ndc("librekde", "retry counter: remaining", "Attempts: %1").subs(*r.retriesLeft).toString());
    }
    if (r.usesLeft.has_value()) {
        parts << (r.usesMax.has_value()
                      ? ki18ndc("librekde", "usage counter: remaining of maximum", "Uses: %1 of %2")
                            .subs(*r.usesLeft)
                            .subs(*r.usesMax)
                            .toString()
                      : ki18ndc("librekde", "usage counter: remaining", "Uses: %1").subs(*r.usesLeft).toString());
    }
    return parts.join(QStringLiteral(" · "));
}

// The keys a PIN guards: the known keys whose identity the record protects, in
// `protects` order; an identity the read does not describe is skipped. Empty
// while the keys are unknown.
QList<Client::KeyInfo> keysOfPin(const Client::CredentialRecord& r, const std::optional<QList<Client::KeyInfo>>& keys)
{
    QList<Client::KeyInfo> out;
    if (!keys) {
        return out;
    }
    for (const QByteArray& identity : r.protects) {
        for (const Client::KeyInfo& key : *keys) {
            if (key.keyIdentity == identity) {
                out.append(key);
                break;
            }
        }
    }
    return out;
}

// A key is on offer when the card says it still awaits activation AND the agent
// can activate it.
bool onOffer(const Client::KeyInfo& key)
{
    return key.activationPending && key.activatable;
}

// The keys a PIN offers to activate on their own: its keys on offer, unless the
// PIN is still in its transport state (its own Activate step is the way then).
QList<Client::KeyInfo> keysOnOffer(const Client::CredentialRecord& r, const std::optional<QList<Client::KeyInfo>>& keys)
{
    QList<Client::KeyInfo> out;
    if (r.state == Client::CredentialState::Transport) {
        return out;
    }
    for (const Client::KeyInfo& key : keysOfPin(r, keys)) {
        if (onOffer(key)) {
            out.append(key);
        }
    }
    return out;
}

// The guidance line for a record's current state: the blocked-recovery text when
// blocked; else the guidance of each known key of the PIN that awaits an
// activation the agent cannot perform (a key without guidance adds nothing);
// else empty (the delegate hides the line). Every line resolves through
// CredentialText::guidance, which prefers a shipped translation of the agent's
// frozen key and falls back to the agent's English string.
QString guidanceText(const Client::CredentialRecord& r, const std::optional<QList<Client::KeyInfo>>& keys)
{
    if (r.state == Client::CredentialState::Blocked) {
        return LibreKDE::CredentialText::guidance(r.blockedGuidanceKey, r.blockedGuidanceFallback);
    }
    QStringList lines;
    for (const Client::KeyInfo& key : keysOfPin(r, keys)) {
        if (!key.activationPending || key.activatable) {
            continue;
        }
        const QString line =
            LibreKDE::CredentialText::guidance(key.activationGuidanceKey, key.activationGuidanceFallback);
        if (!line.isEmpty() && !lines.contains(line)) {
            lines.append(line);
        }
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace

CredentialModel::CredentialModel(QObject* parent) : QAbstractListModel(parent) {}
CredentialModel::~CredentialModel() = default;

int CredentialModel::rowCount(const QModelIndex& parent) const
{
    // A flat list: the root has all rows; any valid parent has none.
    return parent.isValid() ? 0 : int(m_records.size());
}

QVariant CredentialModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= int(m_records.size())) {
        return {};
    }
    const Client::CredentialRecord& r = m_records.at(index.row());
    switch (role) {
    case IdRole:
        return r.id;
    case KindNameRole:
        return LibreKDE::CredentialText::kindName(r.kind);
    case StateNameRole:
        return LibreKDE::CredentialText::stateName(r.state);
    case StateRole:
        // The int the QML state chip styles on. Its values are the client
        // library's CredentialState enumerators, whose order the delegate's
        // switch spells out literally (0 Unknown … 4 Blocked) — so a reorder
        // there has to be mirrored in CredentialDelegate.qml, which is why that
        // enum's own documentation ties it to the wire state tokens.
        return int(r.state);
    case CountersRole:
        return countersText(r);
    case GuidanceRole:
        return guidanceText(r, m_keys);
    case CanChangeRole:
        return r.canChange;
    case UnblockableRole:
        return r.unblockable;
    case ActivatableRole:
        return r.activatable;
    case ActivationKeysRole: {
        QVariantList offered;
        for (const Client::KeyInfo& key : keysOnOffer(r, m_keys)) {
            offered.append(QVariantMap{{QStringLiteral("identity"), QString::fromLatin1(key.keyIdentity.toHex())},
                                       {QStringLiteral("label"), key.label}});
        }
        return offered;
    }
    default:
        return {};
    }
}

QHash<int, QByteArray> CredentialModel::roleNames() const
{
    return {
        {IdRole, QByteArrayLiteral("id")},
        {KindNameRole, QByteArrayLiteral("kindName")},
        {StateNameRole, QByteArrayLiteral("stateName")},
        {StateRole, QByteArrayLiteral("state")},
        {CountersRole, QByteArrayLiteral("counters")},
        {GuidanceRole, QByteArrayLiteral("guidance")},
        {CanChangeRole, QByteArrayLiteral("canChange")},
        {UnblockableRole, QByteArrayLiteral("unblockable")},
        {ActivatableRole, QByteArrayLiteral("activatable")},
        {ActivationKeysRole, QByteArrayLiteral("activationKeys")},
    };
}

void CredentialModel::setRecords(const Client::CredentialList& records)
{
    beginResetModel();
    m_records = records;
    endResetModel();
}

void CredentialModel::setKeys(std::optional<QList<Client::KeyInfo>> keys)
{
    m_keys = std::move(keys);
    // Only the key-derived roles move; the rows themselves stay.
    if (!m_records.isEmpty()) {
        Q_EMIT dataChanged(index(0, 0), index(int(m_records.size()) - 1, 0), {GuidanceRole, ActivationKeysRole});
    }
}

std::optional<QByteArray> CredentialModel::combinedStepKey(const QString& id) const
{
    const std::optional<Client::CredentialRecord> r = recordById(id);
    if (!r) {
        return std::nullopt;
    }
    std::optional<QByteArray> named;
    for (const Client::KeyInfo& key : keysOfPin(*r, m_keys)) {
        if (!onOffer(key)) {
            continue;
        }
        if (named) {
            return std::nullopt; // more than one on offer: no implicit choice
        }
        named = key.keyIdentity;
    }
    return named;
}

std::optional<Client::KeyInfo> CredentialModel::keyOnOffer(const QByteArray& identity) const
{
    for (const Client::CredentialRecord& r : m_records) {
        for (const Client::KeyInfo& key : keysOnOffer(r, m_keys)) {
            if (key.keyIdentity == identity) {
                return key;
            }
        }
    }
    return std::nullopt;
}

std::optional<Client::CredentialRecord> CredentialModel::recordById(const QString& id) const
{
    for (const Client::CredentialRecord& r : m_records) {
        if (r.id == id) {
            return r;
        }
    }
    return std::nullopt;
}

int CredentialModel::rowOfKind(Client::CredentialKind kind) const
{
    for (int row = 0; row < int(m_records.size()); ++row) {
        if (m_records.at(row).kind == kind) {
            return row;
        }
    }
    return -1;
}

} // namespace LibreKDE::Credentials
