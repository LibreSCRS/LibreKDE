// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0

#include "librescrs_sign_purpose.h"

#include "CardSelection.h" // LibreKDE::Signing::chooseSigningCard
#include "SignJob.h"
#include "SignSeams.h"

#include <LibreSCRS/AgentClient/AgentCard.h>
#include <LibreSCRS/AgentClient/AgentClient.h>
#include <LibreSCRS/AgentClient/SharedAgentClient.h>

#include <KLocalizedString>
#include <KPluginFactory>

#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>

// Short local spelling for the agent client library, matching the other
// LibreKDE surfaces that consume it.
namespace Client = LibreSCRS::AgentClient;

namespace LibreKDE::Purpose {

SignPurposeJob::SignPurposeJob(QObject* parent) : ::Purpose::Job(parent) {}

SignPurposeJob::~SignPurposeJob() = default;

void SignPurposeJob::finishWithError(int code, const QString& message)
{
    setError(code);
    setErrorText(message);
    emitResult();
}

void SignPurposeJob::start()
{
    const QJsonObject in = data();
    const QJsonArray urls = in.value(QStringLiteral("urls")).toArray();
    if (urls.isEmpty()) {
        finishWithError(KJob::UserDefinedError, i18nc("@info:status", "No file was selected to sign."));
        return;
    }
    // One signature, one artifact, one cert prompt: this action signs a single
    // file. A multi-file share must fail loudly here — silently signing only
    // the first selection would misreport what happened to the rest.
    if (urls.size() > 1) {
        finishWithError(KJob::UserDefinedError,
                        i18ncp("@info:status", "Select a single file to sign — %1 file was shared.",
                               "Select a single file to sign — %1 files were shared.", urls.size()));
        return;
    }

    const QUrl url(urls.first().toString());
    if (!url.isLocalFile()) {
        finishWithError(KJob::UserDefinedError, i18nc("@info:status", "Only local files can be signed."));
        return;
    }
    const QString inputPath = url.toLocalFile();
    const QString mimeType = in.value(QStringLiteral("mimeType")).toString();

    m_client = Client::sharedAgentClient();
    if (!m_client->isAvailable()) {
        finishWithError(KJob::UserDefinedError,
                        i18nc("@info:status", "The LibreSCRS smart-card service is not running."));
        return;
    }

    // Which card signs. On the ordinary desk — no signing-capable card, or
    // exactly one — this asks nothing. It prompts only when the desk holds more
    // than one card that could sign, one still being recognised included, where
    // picking silently would sign with a card the user never chose. Key
    // selection within the chosen card is the certificate question, one step
    // later; wider multi-card management stays a LibreCelik concern.
    const LibreKDE::Signing::SigningCardSelection selection =
        LibreKDE::Signing::chooseSigningCard(*m_client, LibreKDE::Signing::widgetCardChooser());
    if (selection.cancelled) {
        finishWithError(KJob::KilledJobError,
                        i18nc("@info:status user cancelled the card chooser", "Signing was cancelled."));
        return;
    }
    Client::AgentCard* card = selection.card;
    if (card == nullptr) {
        if (selection.recognising) {
            finishWithError(KJob::UserDefinedError, i18nc("@info:status a card is in the reader but not yet readable",
                                                          "Detecting a card… Try again in a moment."));
            return;
        }
        finishWithError(KJob::UserDefinedError, i18nc("@info:status", "Insert a smart card that supports signing."));
        return;
    }

    m_signJob = new LibreKDE::SignJob(card, inputPath, mimeType, QString(), this);
    LibreKDE::Signing::askForCertificateInDialog(*m_signJob);
    connect(m_signJob, &LibreKDE::SignJob::succeeded, this, [this](const QString& outputPath) {
        QJsonObject out;
        out.insert(QStringLiteral("url"), QUrl::fromLocalFile(outputPath).toString());
        setOutput(out);
        emitResult();
    });
    connect(m_signJob, &LibreKDE::SignJob::failed, this,
            [this](const QString& message) { finishWithError(KJob::UserDefinedError, message); });
    m_signJob->start();
}

::Purpose::Job* SignPurposePlugin::createJob() const
{
    return new SignPurposeJob();
}

} // namespace LibreKDE::Purpose

K_PLUGIN_CLASS_WITH_JSON(LibreKDE::Purpose::SignPurposePlugin, "librescrs_sign_purpose.json")

#include "librescrs_sign_purpose.moc"
