// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
//
// What the share action answers when no card can sign yet: the job of the real
// plugin, against the shared agent double.

#include "TestBus.h"

#include <LibreSCRS/AgentClient/AgentCapabilities.h>

#include <KPluginFactory>
#include <KPluginMetaData>
#include <Purpose/Job>
#include <Purpose/PluginBase>

#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QString>
#include <QUrl>

#include <gtest/gtest.h>

#include <memory>

using namespace LibreSCRS::AgentClient::Fakes;
namespace Client = LibreSCRS::AgentClient;

namespace {

QString errorOfASharedFile()
{
    // PluginBase is declared an interface that no plugin lists, so asking the
    // factory for that type finds none; Purpose too asks for a QObject and casts.
    const auto loaded =
        KPluginFactory::instantiatePlugin<QObject>(KPluginMetaData(QStringLiteral(LIBREKDE_PURPOSE_PLUGIN)));
    const std::unique_ptr<QObject> owner(loaded.plugin);
    const auto* plugin = dynamic_cast<Purpose::PluginBase*>(owner.get());
    if (plugin == nullptr) {
        ADD_FAILURE() << loaded.errorString.toStdString();
        return {};
    }
    const std::unique_ptr<Purpose::Job> job(plugin->createJob());
    job->setAutoDelete(false);
    job->setData(QJsonObject{{QStringLiteral("urls"), QJsonArray{QStringLiteral("file:///nonexistent/doc.pdf")}},
                             {QStringLiteral("mimeType"), QStringLiteral("application/pdf")}});
    const QSignalSpy done(job.get(), &KJob::result);
    job->start();
    EXPECT_TRUE(waitFor([&] { return done.count() == 1; }));
    return job->errorText();
}

} // namespace

TEST(SignPurposeJob, WithoutACardItAsksForOne)
{
    FakeAgent::Config cfg;
    cfg.hasCard = false;
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    EXPECT_EQ(errorOfASharedFile(), QStringLiteral("Insert a smart card that supports signing."));
}

// The card is in the reader: asking for one would send the user looking for a
// fault that is not there.
TEST(SignPurposeJob, ACardStillBeingRecognisedIsNotAskedFor)
{
    FakeAgent::Config cfg;
    cfg.capabilities = Client::Cap::Pki;
    cfg.resolution = QStringLiteral("resolving");
    Harness h(cfg, BusNames::UniqueAndWellKnown);
    EXPECT_EQ(errorOfASharedFile(), QStringLiteral("Detecting a card… Try again in a moment."));
}
