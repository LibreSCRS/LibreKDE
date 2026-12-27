// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
#include "CertificateText.h"

#include <KLocalizedString>

#include <QStringList>

namespace LibreKDE {

namespace {

constexpr quint32 kDigitalSignature = 1u << 0;
constexpr quint32 kNonRepudiation = 1u << 1;

QString purposeName(CertificatePurpose purpose)
{
    switch (purpose) {
    case CertificatePurpose::QualifiedSignature:
        return ki18ndc("librekde", "@item what a certificate is for", "Qualified electronic signature").toString();
    case CertificatePurpose::Signature:
        return ki18ndc("librekde", "@item what a certificate is for", "Signature").toString();
    case CertificatePurpose::Authentication:
        return ki18ndc("librekde", "@item what a certificate is for", "Authentication").toString();
    case CertificatePurpose::Other:
        break;
    }
    return {};
}

} // namespace

CertificatePurpose certificatePurpose(quint32 keyUsageBits)
{
    if ((keyUsageBits & kNonRepudiation) != 0u) {
        return CertificatePurpose::Signature;
    }
    if ((keyUsageBits & kDigitalSignature) != 0u) {
        return CertificatePurpose::Authentication;
    }
    return CertificatePurpose::Other;
}

CertificatePurpose certificatePurpose(const LibreSCRS::AgentClient::CertificateInfo& cert)
{
    return cert.qualifiedESignature.value_or(false) ? CertificatePurpose::QualifiedSignature
                                                    : certificatePurpose(cert.keyUsageBits);
}

CertificateRow certificateRow(const LibreSCRS::AgentClient::CertificateInfo& cert)
{
    CertificateRow row;
    row.name = cert.subject.isEmpty() ? cert.id : cert.subject;
    row.purpose = purposeName(certificatePurpose(cert));
    if (!cert.issuer.isEmpty()) {
        row.issuer = ki18ndc("librekde", "@item who issued a certificate", "issuer: %1").subs(cert.issuer).toString();
    }
    if (cert.notAfter.isValid()) {
        // The day in UTC, as the certificate states it: near midnight a local
        // conversion would name a day the certificate does not. One form for
        // every language, four-digit year included, the same as in LibreCelik.
        row.validUntil = ki18ndc("librekde", "@item a certificate's expiry date", "valid until %1")
                             .subs(cert.notAfter.toUTC().toString(QStringLiteral("dd.MM.yyyy")))
                             .toString();
    }
    return row;
}

QString certificateRowText(const LibreSCRS::AgentClient::CertificateInfo& cert)
{
    const CertificateRow row = certificateRow(cert);
    QStringList parts{row.name, row.purpose, row.issuer, row.validUntil};
    parts.removeAll(QString());
    return parts.join(QStringLiteral(" — "));
}

} // namespace LibreKDE
