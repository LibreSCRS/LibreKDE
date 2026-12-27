// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
//
// How a certificate is described where a person has to choose one.
#include "CertificateText.h"

#include <QDateTime>
#include <QLocale>
#include <QTimeZone>

#include <gtest/gtest.h>

using namespace LibreKDE;
using LibreSCRS::AgentClient::CertificateInfo;

namespace {

constexpr quint32 kDigitalSignature = 1u << 0;
constexpr quint32 kNonRepudiation = 1u << 1;
constexpr quint32 kKeyCertSign = 1u << 5;

CertificateInfo certificate(quint32 keyUsageBits, std::optional<bool> qualified)
{
    CertificateInfo cert;
    cert.id = QStringLiteral("cert-1");
    cert.subject = QStringLiteral("Ana");
    cert.issuer = QStringLiteral("Test CA");
    cert.notAfter = QDateTime(QDate(2030, 12, 31), QTime(23, 59, 59), QTimeZone::UTC);
    cert.keyUsageBits = keyUsageBits;
    cert.qualifiedESignature = qualified;
    return cert;
}

} // namespace

TEST(CertificateText, PurposeIsQualificationFirstThenKeyUsage)
{
    const quint32 both = kDigitalSignature | kNonRepudiation;
    EXPECT_EQ(certificatePurpose(certificate(both, true)), CertificatePurpose::QualifiedSignature);
    EXPECT_EQ(certificatePurpose(certificate(both, false)), CertificatePurpose::Signature);
    EXPECT_EQ(certificatePurpose(certificate(kDigitalSignature, false)), CertificatePurpose::Authentication);
    EXPECT_EQ(certificatePurpose(certificate(kKeyCertSign, false)), CertificatePurpose::Other);
    EXPECT_EQ(certificatePurpose(certificate(0, std::nullopt)), CertificatePurpose::Other);
}

// An agent that does not say leaves the key usage to answer, in the same words.
TEST(CertificateText, UnknownQualificationReadsAsTheKeyUsageSays)
{
    EXPECT_EQ(certificateRowText(certificate(kNonRepudiation, std::nullopt)),
              certificateRowText(certificate(kNonRepudiation, false)));
    EXPECT_EQ(certificateRow(certificate(kNonRepudiation, std::nullopt)).purpose, QStringLiteral("Signature"));
}

// The date reads the same in every language and names the century.
TEST(CertificateText, ARowIsNamePurposeIssuerExpiry)
{
    const QLocale previous;
    for (const char* locale : {"de_DE", "en_US", "sr_RS"}) {
        QLocale::setDefault(QLocale(QLatin1String(locale)));
        EXPECT_EQ(certificateRowText(certificate(kNonRepudiation, true)),
                  QStringLiteral("Ana — Qualified electronic signature — issuer: Test CA — valid until 31.12.2030"))
            << locale;
    }
    QLocale::setDefault(previous);
}

// What the agent did not say is left out, not shown as a blank; the id stands in
// for a missing name, so no row is empty.
TEST(CertificateText, MissingPartsAreLeftOut)
{
    CertificateInfo cert;
    cert.id = QStringLiteral("cert-1");
    EXPECT_EQ(certificateRowText(cert), QStringLiteral("cert-1"));
    cert.keyUsageBits = kDigitalSignature;
    EXPECT_EQ(certificateRowText(cert), QStringLiteral("cert-1 — Authentication"));
}

// The parts come from the card: a "%2" in a name is a "%2".
TEST(CertificateText, PlaceholdersInACertificateAreText)
{
    CertificateInfo cert = certificate(0, std::nullopt);
    cert.subject = QStringLiteral("A %1 B");
    cert.issuer = QStringLiteral("CA %1 %2");
    cert.notAfter = {};
    EXPECT_EQ(certificateRowText(cert), QStringLiteral("A %1 B — issuer: CA %1 %2"));
}
