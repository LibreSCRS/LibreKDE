// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
#pragma once

#include <LibreSCRS/AgentClient/CredentialTypes.h> // CredentialList / CredentialRecord / CredentialKind
#include <LibreSCRS/AgentClient/Types.h>           // KeyInfo

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QVariant>

#include <optional>

namespace LibreKDE::Credentials {

/// @brief Read-only list model over a `CredentialList` for the dashboard's
///        `ListView`.
///
/// One row per `CredentialRecord`; the roles expose the localized display
/// strings (`CredentialText::kindName/stateName/guidance` + an
/// attribution-labelled counters line) and the per-record capability flags the
/// delegate gates its action buttons on. Owned by the `CredentialController`
/// (its `credentials` property); populated via `setRecords()` when a
/// `ListCredentials` operation completes. Pure presentation — no card I/O, no
/// secrets, no LibreMiddleware.
class CredentialModel : public QAbstractListModel
{
    Q_OBJECT
public:
    /// Roles the delegate binds against. `StateRole` carries the
    /// `CredentialState` enum (as int) for QML-side styling; every other role is
    /// a ready-to-render display value. The ORDER is not wire-visible (roles are
    /// addressed by their `roleNames()` string in QML), so it may grow freely.
    enum Roles {
        IdRole = Qt::UserRole + 1, ///< Opaque credential id — the verb invokables' argument.
        KindNameRole,              ///< Localized credential-kind name (User PIN / Signing PIN / PUK / …).
        StateNameRole,             ///< Localized state name (Operational / Transport — activation needed / …).
        StateRole,                 ///< `CredentialState` cast to int, for QML styling of the state chip.
        CountersRole,              ///< Attribution-labelled counters line (empty when the record carries none).
        GuidanceRole,              ///< Localized guidance for the record's state (empty when none applies).
        CanChangeRole,             ///< The "Change…" verb applies.
        UnblockableRole,           ///< The "Unblock…" verb applies.
        ActivatableRole,           ///< The "Activate…" verb applies (the agent's `activatable`).
        /// The keys this PIN offers to activate on their own, one button each: a
        /// list of `{identity: <hex>, label: <card label>}` maps. Empty while the
        /// keys are unknown, for a PIN still in its transport state, and for a
        /// key the agent cannot activate.
        ActivationKeysRole,
    };
    Q_ENUM(Roles)

    explicit CredentialModel(QObject* parent = nullptr);
    ~CredentialModel() override;

    CredentialModel(const CredentialModel&) = delete;
    CredentialModel& operator=(const CredentialModel&) = delete;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    /// @brief Replace the backing records (a full model reset). An empty list is
    ///        a legitimate value (the controller renders the Empty placeholder).
    void setRecords(const LibreSCRS::AgentClient::CredentialList& records);

    /// @brief Replace the card's keys, as the last certificate read described
    ///        them; `std::nullopt` while they are unknown (not read yet, the read
    ///        failed or was cancelled, or a mutation that named a key has made
    ///        them stale). Every row's key-derived roles change with it.
    void setKeys(std::optional<QList<LibreSCRS::AgentClient::KeyInfo>> keys);

    /// @brief The record with the given opaque id, or `std::nullopt` when the
    ///        current list no longer carries it (a stale id — the controller then
    ///        lets the agent's `UnknownCredential` recovery re-list). Used by the
    ///        verb flow to read the presented kind.
    [[nodiscard]] std::optional<LibreSCRS::AgentClient::CredentialRecord> recordById(const QString& id) const;

    /// @brief The key the combined "activate the PIN" step names for @p id: the
    ///        identity of the ONE key of that PIN on offer. `std::nullopt` when
    ///        none is, when more than one is (no implicit choice), and while the
    ///        keys are unknown.
    [[nodiscard]] std::optional<QByteArray> combinedStepKey(const QString& id) const;

    /// @brief The key with @p identity when some PIN offers it for activation
    ///        on its own (the `activationKeys` of that PIN's row), else
    ///        `std::nullopt`.
    [[nodiscard]] std::optional<LibreSCRS::AgentClient::KeyInfo> keyOnOffer(const QByteArray& identity) const;

    /// @brief Row of the first record of @p kind, or -1 when none is listed. Used
    ///        by the unblock pre-flight to locate the PUK row, whose usage budget
    ///        (`usesLeft`/`usesMax`) the confirm sheet surfaces.
    [[nodiscard]] int rowOfKind(LibreSCRS::AgentClient::CredentialKind kind) const;

private:
    LibreSCRS::AgentClient::CredentialList m_records;
    std::optional<QList<LibreSCRS::AgentClient::KeyInfo>> m_keys;
};

} // namespace LibreKDE::Credentials
