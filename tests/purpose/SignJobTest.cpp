// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
//
// Drives the agent-side SignJob end-to-end against the FakeAgent on a private
// dbus-run-session bus (headless, offscreen). Covers: happy path writes the
// right output name; non-Ok surfaces ErrorText; the one/multi/zero signing-cert
// selection paths with a scripted answer; an existing output is never replaced.
//
// Uses the shared D-Bus harness (its FakeAgent peer + its QCoreApplication
// TestMain), not a harness of its own.
//
// Every Harness here claims the agent's well-known bus name as well as its own
// per-test one: the client binds itself to that name with no hook to point it
// elsewhere, so without it the job would find no card to sign with.

#include "MimeFormatMap.h"
#include "SignJob.h"
#include "TestBus.h"

#include <LibreSCRS/AgentClient/AgentCapabilities.h>
#include <LibreSCRS/AgentClient/AgentCard.h>
#include <LibreSCRS/AgentClient/AgentClient.h>
#include <LibreSCRS/AgentClient/AgentReader.h>
#include <LibreSCRS/AgentClient/OperationPhase.h>
#include <LibreSCRS/AgentClient/Types.h>

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QList>
#include <QSignalSpy>
#include <QStringList>
#include <QTemporaryDir>

#include <memory>
#include <optional>

using namespace LibreKDE;
using namespace LibreSCRS::AgentClient::Fakes;

// The agent client library, spelled through an alias rather than pulled in
// wholesale with a using-directive. NOT a collision fix, and the measurement
// behind that has to be the discriminating one: a using-directive added while
// every name here stays `Client::`-qualified proves nothing, because ambiguity
// between using-directives is diagnosed only at UNQUALIFIED lookup. What was
// actually run is the alias deleted, the directive put in its place, and every
// `Client::` prefix stripped — this file then compiles clean, so no name here
// collides with the host's. The alias stays for readability: it keeps each name
// below visibly the LIBRARY's rather than the host's, in a file that draws value
// types from both.
namespace Client = LibreSCRS::AgentClient;

namespace {

// The way a host answers the certificate question: record what was offered and,
// when the test names one, choose it from inside the signal.
struct Asked
{
    explicit Asked(SignJob& job, std::optional<QString> answer = std::nullopt)
    {
        QObject::connect(&job, &SignJob::certificateChoiceRequested, &job,
                         [this, &job, answer](const QList<Client::CertificateInfo>& candidates) {
                             ++times;
                             offered.clear();
                             for (const Client::CertificateInfo& c : candidates) {
                                 offered << c.id;
                             }
                             if (answer) {
                                 job.chooseCertificate(*answer);
                             }
                         });
    }
    int times = 0;
    QStringList offered;
};

} // namespace

// --- happy path: PDF → report-signed.pdf written next to the input ----------

TEST(SignJob, HappyPathWritesEnvelopedOutput)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana Anić")}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("report.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    Asked asked(job);
    QSignalSpy ok(&job, &SignJob::succeeded);
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();

    ASSERT_TRUE(waitFor([&] { return ok.count() + bad.count() > 0; }));
    EXPECT_EQ(bad.count(), 0);
    ASSERT_EQ(ok.count(), 1);
    EXPECT_EQ(asked.times, 0) << "a lone signing certificate is nothing to ask about";

    const QString out = dir.filePath(QStringLiteral("report-signed.pdf"));
    EXPECT_EQ(job.outputPath(), out);
    EXPECT_TRUE(QFile::exists(out));

    QFile of(out);
    ASSERT_TRUE(of.open(QIODevice::ReadOnly));
    EXPECT_EQ(of.readAll(), QByteArray("FAKE-SIGNED-ARTIFACT"));
}

// --- the agent's own account of what it produced ---------------------------

TEST(SignJob, ExposesTheAgentsResolvedSignMetaAfterSuccess)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    // A level the request did NOT ask for: the point of reading the meta is
    // that the agent resolved it, so scripting the default would prove nothing.
    cfg.signMeta = QVariantMap{{QStringLiteral("format"), QStringLiteral("pades")},
                               {QStringLiteral("level"), QStringLiteral("b-t")},
                               {QStringLiteral("tsaUsed"), true},
                               {QStringLiteral("chainComplete"), true}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("meta.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy ok(&job, &SignJob::succeeded);
    job.start();
    ASSERT_TRUE(waitFor([&] { return ok.count() > 0; }));

    EXPECT_EQ(job.signMeta().value(QStringLiteral("level")).toString(), QStringLiteral("b-t"));
    EXPECT_TRUE(job.signMeta().value(QStringLiteral("tsaUsed")).toBool());
}

TEST(SignJob, DoesNotOverrideTheAgentsConfiguredLevel)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("policy.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy ok(&job, &SignJob::succeeded);
    job.start();
    ASSERT_TRUE(waitFor([&] { return ok.count() > 0; }));

    // The job asks for a format and a packaging; the level is the agent's to
    // choose, so no level reaches the wire.
    const QVariantMap wireOptions = h.lastSignOptions();
    EXPECT_FALSE(wireOptions.contains(QStringLiteral("level")));
    EXPECT_EQ(wireOptions.value(QStringLiteral("format")).toString(), QStringLiteral("pades"));
}

// --- phase relay: the active op's phaseChanged reaches SignJob::phaseChanged --

TEST(SignJob, RelaysPhaseChangedFromActiveOperation)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    cfg.announceConsentPhase = true; // every FakeOperation emits AwaitingConsent(2) at 50 ms
    cfg.operationDelayMs = 120;      // complete AFTER the 50 ms phase so it is observable
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("doc.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy phaseSpy(&job, &SignJob::phaseChanged);
    job.start();

    // The active operation's AwaitingConsent(2) must be relayed through
    // SignJob::phaseChanged (proves the certOp/signOp relay wiring).
    auto sawConsent = [&] {
        for (const auto& args : phaseSpy) {
            if (args.at(0).value<Client::OperationPhase>() == Client::OperationPhase::AwaitingConsent) {
                return true;
            }
        }
        return false;
    };
    EXPECT_TRUE(waitFor(sawConsent));
}

// --- detached CAdES → name.bin.p7s ------------------------------------------

TEST(SignJob, CadesDetachedWritesP7sSidecar)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("data.bin"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("\x01\x02\x03", 3);
    f.close();

    SignJob job(card, input, QStringLiteral("application/octet-stream"), QString());
    QSignalSpy ok(&job, &SignJob::succeeded);
    job.start();
    ASSERT_TRUE(waitFor([&] { return ok.count() > 0; }));
    EXPECT_EQ(job.outputPath(), dir.filePath(QStringLiteral("data.bin.p7s")));
    EXPECT_TRUE(QFile::exists(dir.filePath(QStringLiteral("data.bin.p7s"))));
}

// --- non-Ok finish surfaces ErrorText, writes nothing -----------------------

TEST(SignJob, SignFailureSurfacesErrorText)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    cfg.finalStatus = 2;    // Error
    cfg.finalErrorCode = 2; // CredentialWrong
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("report.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy ok(&job, &SignJob::succeeded);
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();

    ASSERT_TRUE(waitFor([&] { return ok.count() + bad.count() > 0; }));
    EXPECT_EQ(ok.count(), 0);
    ASSERT_EQ(bad.count(), 1);
    EXPECT_FALSE(bad.at(0).at(0).toString().isEmpty());
    EXPECT_FALSE(QFile::exists(dir.filePath(QStringLiteral("report-signed.pdf"))));
}

// --- the agent's specific cause reaches the UI ---------------------

TEST(SignJob, SurfacesAgentMessageForGenericEngineError)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    cfg.finalStatus = 2;     // Error
    cfg.finalErrorCode = 16; // SigningEngineError (the generic catch-all)
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("doc.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();
    ASSERT_TRUE(waitFor([&] { return bad.count() > 0; }));
    // The agent's specific message ("agent fallback") is surfaced below the
    // localized headline for the code, not replaced by it.
    EXPECT_EQ(bad.at(0).at(0).toString(), QStringLiteral("The signing engine reported an error.\nagent fallback"));
}

TEST(SignJob, SurfacesConfigStringForEngineUnavailable)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    cfg.finalStatus = 2;     // Error
    cfg.finalErrorCode = 18; // EngineUnavailable (module/engine could not load)
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("doc.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();
    ASSERT_TRUE(waitFor([&] { return bad.count() > 0; }));
    // EngineUnavailable is a localized client code — it yields its own
    // config-specific message and IGNORES the agent's English fallback.
    const QString msg = bad.at(0).at(0).toString();
    EXPECT_FALSE(msg.isEmpty());
    EXPECT_NE(msg, QStringLiteral("agent fallback"));
}

TEST(SignJob, SurfacesLocalizedStringForInvalidDocument)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    // Without a cert the job aborts at the chooser BEFORE the sign op, so
    // finalErrorCode would never be reached and the test would pass for the
    // wrong reason. Give it one cert exactly as the EngineUnavailable test does.
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    cfg.finalStatus = 2;     // Error
    cfg.finalErrorCode = 19; // InvalidDocument (client input is invalid/unreadable)
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("doc.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();
    ASSERT_TRUE(waitFor([&] { return bad.count() > 0; }));
    // InvalidDocument is a localized client code — it yields its own copy and
    // IGNORES the agent's English fallback; assert that precisely (stronger than
    // !isEmpty(), which would pass even if the fallback leaked through).
    const QString msg = bad.at(0).at(0).toString();
    EXPECT_FALSE(msg.isEmpty());
    EXPECT_NE(msg, QStringLiteral("agent fallback"));
}

// --- multiple signing certs: the user decides ------------------------------

TEST(SignJob, SeveralCertificatesAreAskedAboutAndTheAnswerSigns)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana — sign")},
                      {QStringLiteral("cert-B"), true, QStringLiteral("Ana — auth")}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("doc.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    Asked asked(job);
    QSignalSpy ok(&job, &SignJob::succeeded);
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();
    ASSERT_TRUE(waitFor([&] { return asked.times > 0; }));
    EXPECT_EQ(asked.offered, (QStringList{QStringLiteral("cert-A"), QStringLiteral("cert-B")}));

    // The job waits: nothing is signed, and nothing ends, before the answer.
    waitFor([] { return false; }, 200);
    EXPECT_EQ(h.signCallCount(), 0);
    EXPECT_EQ(ok.count() + bad.count(), 0);

    // An id that was not offered is no answer; the question stays open.
    job.chooseCertificate(QStringLiteral("cert-X"));
    waitFor([] { return false; }, 100);
    EXPECT_EQ(h.signCallCount(), 0);
    EXPECT_EQ(bad.count(), 0);

    job.chooseCertificate(QStringLiteral("cert-B"));
    job.chooseCertificate(QStringLiteral("cert-A")); // too late: already answered
    ASSERT_TRUE(waitFor([&] { return ok.count() > 0; }));
    EXPECT_EQ(asked.times, 1);
    EXPECT_EQ(h.signCallCount(), 1);
    EXPECT_TRUE(QFile::exists(dir.filePath(QStringLiteral("doc-signed.pdf"))));
    // The answer is the id that actually went on the wire.
    EXPECT_EQ(h.lastSignCertId(), QStringLiteral("cert-B"));
}

// A host may answer from inside the signal.
TEST(SignJob, AnAnswerFromInsideTheQuestionSigns)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana — sign")},
                      {QStringLiteral("cert-B"), true, QStringLiteral("Ana — auth")}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("doc.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    Asked asked(job, QStringLiteral("cert-B"));
    QSignalSpy ok(&job, &SignJob::succeeded);
    job.start();
    ASSERT_TRUE(waitFor([&] { return ok.count() > 0; }));
    EXPECT_EQ(h.lastSignCertId(), QStringLiteral("cert-B"));
}

TEST(SignJob, DecliningTheQuestionAborts)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana — sign")},
                      {QStringLiteral("cert-B"), true, QStringLiteral("Ana — auth")}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("doc.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    Asked asked(job);
    QSignalSpy ok(&job, &SignJob::succeeded);
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();
    ASSERT_TRUE(waitFor([&] { return asked.times > 0; }));
    job.declineCertificateChoice();
    EXPECT_EQ(bad.count(), 1); // user-cancelled is surfaced as a failure message
    job.chooseCertificate(QStringLiteral("cert-A"));
    job.declineCertificateChoice();
    waitFor([] { return false; }, 200);
    EXPECT_EQ(ok.count(), 0);
    EXPECT_EQ(bad.count(), 1);
    EXPECT_EQ(h.signCallCount(), 0);
    EXPECT_FALSE(QFile::exists(dir.filePath(QStringLiteral("doc-signed.pdf"))));
}

// Nobody to ask is not a licence to pick: the job ends instead of signing with
// some certificate, and instead of waiting for an answer that cannot come.
TEST(SignJob, WithNobodyToAskNoCertificateIsPicked)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana — sign")},
                      {QStringLiteral("cert-B"), true, QStringLiteral("Ana — auth")}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("doc.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy ok(&job, &SignJob::succeeded);
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();
    ASSERT_TRUE(waitFor([&] { return ok.count() + bad.count() > 0; }));
    EXPECT_EQ(bad.count(), 1);
    EXPECT_EQ(h.signCallCount(), 0);
}

// --- zero signing-capable certs → CapabilityMissing -------------------------

TEST(SignJob, NoSigningCertSurfacesCapabilityMissing)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    // A cert exists but it is NOT signing-capable (e.g. an auth-only key).
    cfg.certScript = {{QStringLiteral("cert-auth"), false, QStringLiteral("Ana — auth")}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("doc.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy ok(&job, &SignJob::succeeded);
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();
    ASSERT_TRUE(waitFor([&] { return ok.count() + bad.count() > 0; }));
    EXPECT_EQ(ok.count(), 0);
    ASSERT_EQ(bad.count(), 1);
    // The CapabilityMissing copy ("does not support signing") is what surfaces.
    EXPECT_TRUE(bad.at(0).at(0).toString().contains(QStringLiteral("sign"), Qt::CaseInsensitive));
}

// --- card pulled around the question: fail cleanly, write nothing ----------

// The card goes while the question is open. No operation is running to be ended
// by it, so the job itself has to notice, or the question would stand forever.
TEST(SignJob, CardRemovedWhileTheQuestionIsOpenFailsCleanly)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana — sign")},
                      {QStringLiteral("cert-B"), true, QStringLiteral("Ana — auth")}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("doc.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    Asked asked(job);
    QSignalSpy ok(&job, &SignJob::succeeded);
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();
    ASSERT_TRUE(waitFor([&] { return asked.times > 0; }));
    ASSERT_EQ(bad.count(), 0);

    h.setCardPresent(false);
    ASSERT_TRUE(waitFor([&] { return bad.count() > 0; })) << "a removed card must end the open question";
    EXPECT_FALSE(bad.at(0).at(0).toString().isEmpty());

    // The answer that was on its way when the card went changes nothing.
    job.chooseCertificate(QStringLiteral("cert-A"));
    waitFor([] { return false; }, 200);
    EXPECT_EQ(ok.count(), 0);
    EXPECT_EQ(bad.count(), 1);
    EXPECT_FALSE(QFile::exists(dir.filePath(QStringLiteral("doc-signed.pdf"))));
}

// The card goes between the answer and the sign call. The queued beginSign()
// must observe the now-null QPointer and fail instead of dereferencing it.
TEST(SignJob, CardRemovedRightAfterTheAnswerFailsCleanly)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana — sign")},
                      {QStringLiteral("cert-B"), true, QStringLiteral("Ana — auth")}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    auto client = std::make_unique<Client::AgentClient>();
    Client::AgentCard* card = client->card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("doc.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    Asked asked(job);
    QSignalSpy ok(&job, &SignJob::succeeded);
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();
    ASSERT_TRUE(waitFor([&] { return asked.times > 0; }));

    job.chooseCertificate(QStringLiteral("cert-A"));
    client.reset(); // destroys the card, as its removal does, in the turn before beginSign()
    ASSERT_TRUE(waitFor([&] { return ok.count() + bad.count() > 0; }));
    EXPECT_EQ(ok.count(), 0);
    EXPECT_EQ(bad.count(), 1);
    EXPECT_EQ(h.signCallCount(), 0);
    EXPECT_FALSE(QFile::exists(dir.filePath(QStringLiteral("doc-signed.pdf"))));
}

// the cert-enumeration op finishes BEFORE SignJob's cert read returns the
// operation (raceResultBeforeReturn — recovered while the operation is being
// constructed, before SignJob connects to `finished`). The terminal emit is
// queued, so SignJob's onCertificatesFinished still runs and the job TERMINATES
// (emits exactly one finished signal) instead of hanging forever on a Finished
// that fired before it subscribed. The raced cert Result is RECOVERED via the
// late-subscriber pull; the sign op likewise recovers its raced artifact, so the
// whole flow SUCCEEDS and writes the signed document. The load-bearing assertion
// is that SignJob is reached AT ALL, exactly once — now with a recovered success.
TEST(SignJob, FinishedBeforeSubscribeRaceStillReachesJobNoHang)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    cfg.raceResultBeforeReturn = true; // ops fire Result+Finished before the path returns
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("report.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy ok(&job, &SignJob::succeeded);
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();

    ASSERT_TRUE(waitFor([&] { return ok.count() + bad.count() > 0; }))
        << "a Finished that fired before SignJob subscribed must still reach it (queued emit), not hang";
    EXPECT_EQ(ok.count() + bad.count(), 1) << "exactly one terminal signal";
    EXPECT_EQ(ok.count(), 1) << "the raced cert + sign Results are recovered by the late-subscriber pull, so the job "
                                "succeeds";
    EXPECT_TRUE(QFile::exists(dir.filePath(QStringLiteral("report-signed.pdf")))); // recovered -> signed doc written
}

// the card is pulled while a SignJob has an agent operation in flight (the
// agent stays on the bus, so it emits no operation terminal of its own — a
// card-only pull). The client must sweep + terminalize the in-flight op before
// deleting the card, so SignJob's `finished` slot fires (Cancelled /
// CardRemoved) and the job fails cleanly — instead of hanging forever with the
// op silently destroyed. Nothing is written.
TEST(SignJob, CardRemovedMidOperationFailsCleanlyNoHang)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    cfg.operationDelayMs = 60000; // the cert op stays in flight; we pull the card under it
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("report.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy ok(&job, &SignJob::succeeded);
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();

    // The cert op must actually exist agent-side before the pull, or the
    // removal would land on nothing and the case would prove nothing. The
    // agent's own op count is what says so — the card being seated does not.
    ASSERT_TRUE(waitFor([&] { return h.operationCount() > 0; }))
        << "no agent operation was ever minted — there is nothing for the removal to terminalize";
    h.setCardPresent(false);

    ASSERT_TRUE(waitFor([&] { return ok.count() + bad.count() > 0; }))
        << "card removal must terminalize the in-flight op, not hang the SignJob forever";
    EXPECT_EQ(ok.count(), 0);
    EXPECT_EQ(bad.count(), 1);                                                      // exactly once, clean failure
    EXPECT_FALSE(QFile::exists(dir.filePath(QStringLiteral("report-signed.pdf")))); // nothing written
}

// --- a taken name: the existing file stays, the signature goes beside it -------

TEST(SignJob, AnExistingOutputIsNeverReplaced)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("report.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();
    const QString taken = dir.filePath(QStringLiteral("report-signed.pdf"));
    QFile pre(taken);
    ASSERT_TRUE(pre.open(QIODevice::WriteOnly));
    pre.write("OLD");
    pre.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy ok(&job, &SignJob::succeeded);
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();
    ASSERT_TRUE(waitFor([&] { return ok.count() + bad.count() > 0; }));
    ASSERT_EQ(ok.count(), 1);
    EXPECT_EQ(job.outputPath(), dir.filePath(QStringLiteral("report-signed (2).pdf")));

    QFile of(taken);
    ASSERT_TRUE(of.open(QIODevice::ReadOnly));
    EXPECT_EQ(of.readAll(), QByteArray("OLD"));
}

// --- the shared naming rule: a detached XAdES is `<name>.xsig` ---------------

TEST(SignJob, XadesDetachedWritesXsigSidecar)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("invoice.xml"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("<invoice/>");
    f.close();

    SignJob job(card, input, QStringLiteral("application/xml"), QString());
    QSignalSpy ok(&job, &SignJob::succeeded);
    job.start();
    ASSERT_TRUE(waitFor([&] { return ok.count() > 0; }));
    EXPECT_EQ(job.outputPath(), dir.filePath(QStringLiteral("invoice.xml.xsig")));
}

// --- a signature that carries nothing is no signature -------------------------

// The agent answered Ok but the artifact it sealed is empty. Writing it would
// leave a zero-byte `report-signed.pdf` that reads as the signed copy; the job
// fails instead, and no file is left under any name.
TEST(SignJob, AnEmptySignatureIsAFailureAndLeavesNoFile)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.certScript = {{QStringLiteral("cert-A"), true, QStringLiteral("Ana")}};
    cfg.signArtifactBytes = QByteArray();
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    Client::AgentClient client;
    Client::AgentCard* card = client.card(h.cardPath());
    ASSERT_NE(card, nullptr);

    QTemporaryDir dir;
    const QString input = dir.filePath(QStringLiteral("report.pdf"));
    QFile f(input);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("%PDF-1.4\n");
    f.close();

    SignJob job(card, input, QStringLiteral("application/pdf"), QString());
    QSignalSpy ok(&job, &SignJob::succeeded);
    QSignalSpy bad(&job, &SignJob::failed);
    job.start();
    ASSERT_TRUE(waitFor([&] { return ok.count() + bad.count() > 0; }));
    EXPECT_EQ(ok.count(), 0) << "an empty artifact was reported as a signature at " << job.outputPath().toStdString();
    ASSERT_EQ(bad.count(), 1);
    // Said as what happened -- an empty signature -- not as a failed write.
    const QString message = bad.first().first().toString();
    EXPECT_EQ(message, QStringLiteral("The signature for report.pdf came back empty, so no signed file was saved."));
    EXPECT_TRUE(job.outputPath().isEmpty());
    EXPECT_EQ(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList{QStringLiteral("report.pdf")})
        << "nothing but the input may be left in the folder";
}
