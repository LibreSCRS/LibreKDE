// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
#pragma once

#include <LibreSCRS/AgentClient/Types.h>

#include <QString>

/// @file
/// @brief How a certificate is described where a person has to choose one:
///        whose it is, what it is for, who issued it, until when it is valid.
///        One place, so every surface that asks shows the same facts in the
///        same order.

namespace LibreKDE {

/// @brief What a certificate is FOR, as opposed to what its key may do.
enum class CertificatePurpose {
    Other,              ///< Neither signing nor authentication, or nothing said.
    QualifiedSignature, ///< Qualified for electronic signatures.
    Signature,          ///< Signing.
    Authentication,     ///< Authentication.
};

/// @brief The purpose the X.509 key usage alone tells (bit i == KeyUsage
///        ordinal i). `nonRepudiation` marks a signing certificate;
///        `digitalSignature` is set on authentication certificates too, so it
///        means authentication only when it stands without the former. Never
///        answers `QualifiedSignature`: key usage cannot say it.
[[nodiscard]] CertificatePurpose certificatePurpose(quint32 keyUsageBits);

/// @brief The purpose of @p cert. When it is not known whether the certificate
///        is qualified, the key usage answers; the unknown is never turned
///        into a "not qualified".
[[nodiscard]] CertificatePurpose certificatePurpose(const LibreSCRS::AgentClient::CertificateInfo& cert);

/// @brief The parts of one row in a certificate choice, localized. A part the
///        agent gave nothing for is empty.
struct CertificateRow
{
    QString name;       ///< The subject, or the opaque id when there is none.
    QString purpose;    ///< "Qualified electronic signature", "Signature", "Authentication".
    QString issuer;     ///< "issuer: <name>".
    QString validUntil; ///< "valid until <date>", the date as dd.MM.yyyy in UTC.
};
[[nodiscard]] CertificateRow certificateRow(const LibreSCRS::AgentClient::CertificateInfo& cert);

/// @brief `certificateRow()` on one line. Two certificates may read the same:
///        a choice is answered by the row's position or the certificate's id,
///        never by this text.
[[nodiscard]] QString certificateRowText(const LibreSCRS::AgentClient::CertificateInfo& cert);

} // namespace LibreKDE
