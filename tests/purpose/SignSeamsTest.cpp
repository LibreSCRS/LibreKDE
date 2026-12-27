// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
//
// The QtWidgets questions of a sign flow, driven as a user drives them: the
// certificate dialog over a SignJob against the FakeAgent, and the card dialog
// over plain values.
#include "SignJob.h"
#include "SignSeams.h"
#include "TestBus.h"

#include <LibreSCRS/AgentClient/AgentCapabilities.h>
#include <LibreSCRS/AgentClient/AgentCard.h>
#include <LibreSCRS/AgentClient/AgentClient.h>

#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <gtest/gtest.h>

#include <memory>

using namespace LibreKDE;
using namespace LibreSCRS::AgentClient::Fakes;
namespace Client = LibreSCRS::AgentClient;

namespace {

QDialog* openDialog()
{
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        auto* dialog = qobject_cast<QDialog*>(widget);
        if (dialog != nullptr && dialog->isVisible()) {
            return dialog;
        }
    }
    return nullptr;
}

QStringList rows(const QDialog& dialog)
{
    QStringList out;
    const auto* list = dialog.findChild<QListWidget*>();
    for (int i = 0; list != nullptr && i < list->count(); ++i) {
        out << list->item(i)->text();
    }
    return out;
}

QPushButton* button(const QDialog& dialog, QDialogButtonBox::StandardButton which)
{
    return dialog.findChild<QDialogButtonBox*>()->button(which);
}

// A signing job on a card with three signing certificates, two of which read
// the same, asking through the dialog.
class CertificateDialog : public ::testing::Test
{
protected:
    void SetUp() override
    {
        FakeAgent::Config cfg;
        cfg.capabilities = Client::Cap::Pki;
        cfg.certScript = {
            {QStringLiteral("cert-A"), true, QStringLiteral("Ana"), QStringLiteral("Test CA"), {}, {}, 0b11},
            {QStringLiteral("cert-B"), true, QStringLiteral("Ana"), QStringLiteral("Test CA"), {}, {}, 0b11},
            {QStringLiteral("cert-C"), true, QStringLiteral("Ana"), QStringLiteral("Test CA"), {}, {}, 0b01}};
        harness = std::make_unique<Harness>(cfg, BusNames::UniqueAndWellKnown);
        client = std::make_unique<Client::AgentClient>();
        Client::AgentCard* card = client->card(harness->cardPath());
        ASSERT_NE(card, nullptr);
        const QString input = dir.filePath(QStringLiteral("doc.pdf"));
        QFile f(input);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("%PDF-1.4\n");
        f.close();
        job = std::make_unique<SignJob>(card, input, QStringLiteral("application/pdf"), QString());
        Signing::askForCertificateInDialog(*job);
        ok = std::make_unique<QSignalSpy>(job.get(), &SignJob::succeeded);
        bad = std::make_unique<QSignalSpy>(job.get(), &SignJob::failed);
        job->start();
        ASSERT_TRUE(waitFor([&] { return (dialog = openDialog()) != nullptr; }));
    }

    void TearDown() override
    {
        job.reset();
        // No event loop is running here for the dialog's deleteLater() to wait for.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        EXPECT_TRUE(waitFor([&] { return dialog.isNull(); })) << "the dialog must not outlive its question";
    }

    QTemporaryDir dir;
    std::unique_ptr<Harness> harness;
    std::unique_ptr<Client::AgentClient> client;
    std::unique_ptr<SignJob> job;
    std::unique_ptr<QSignalSpy> ok;
    std::unique_ptr<QSignalSpy> bad;
    QPointer<QDialog> dialog;
};

} // namespace

TEST_F(CertificateDialog, NothingIsChosenBeforehandAndTheRowsPositionAnswers)
{
    EXPECT_EQ(rows(*dialog), (QStringList{QStringLiteral("Ana — Signature — issuer: Test CA"),
                                          QStringLiteral("Ana — Signature — issuer: Test CA"),
                                          QStringLiteral("Ana — Authentication — issuer: Test CA")}));
    auto* list = dialog->findChild<QListWidget*>();
    QPushButton* accept = button(*dialog, QDialogButtonBox::Ok);
    // The keyboard focus alone makes a row current; it must not choose it.
    dialog->activateWindow();
    list->setFocus();
    QApplication::processEvents();
    EXPECT_TRUE(list->selectedItems().isEmpty());
    EXPECT_FALSE(accept->isEnabled());

    // The second of two rows that read the same is the second certificate.
    list->item(1)->setSelected(true);
    ASSERT_TRUE(accept->isEnabled());
    accept->click();
    ASSERT_TRUE(waitFor([&] { return ok->count() + bad->count() > 0; }));
    EXPECT_EQ(ok->count(), 1);
    EXPECT_EQ(harness->lastSignCertId(), QStringLiteral("cert-B"));
}

TEST_F(CertificateDialog, ClearingTheChoiceDisablesOkAgain)
{
    auto* list = dialog->findChild<QListWidget*>();
    list->item(0)->setSelected(true);
    list->clearSelection();
    EXPECT_FALSE(button(*dialog, QDialogButtonBox::Ok)->isEnabled());
}

TEST_F(CertificateDialog, CancelSignsNothing)
{
    button(*dialog, QDialogButtonBox::Cancel)->click();
    ASSERT_TRUE(waitFor([&] { return bad->count() > 0; }));
    EXPECT_EQ(harness->signCallCount(), 0);
}

TEST_F(CertificateDialog, APulledCardTakesTheDialogAway)
{
    harness->setCardPresent(false);
    ASSERT_TRUE(waitFor([&] { return bad->count() > 0; }));
    EXPECT_TRUE(waitFor([&] { return dialog.isNull(); }));
    EXPECT_EQ(bad->count(), 1);
}

// The card dialog: the same rules, over two readers that read the same.
TEST(CardDialog, NothingIsChosenBeforehandAndTheRowsPositionAnswers)
{
    const QList<CardChoice> cards{{QStringLiteral("card-1"), QStringLiteral("Reader"), QString()},
                                  {QStringLiteral("card-2"), QStringLiteral("Reader"), QString()}};
    bool okEnabledAtFirst = true;
    bool seen = false;
    QTimer::singleShot(0, [&] {
        QDialog* dialog = openDialog();
        ASSERT_NE(dialog, nullptr);
        seen = true;
        QPushButton* accept = button(*dialog, QDialogButtonBox::Ok);
        okEnabledAtFirst = accept->isEnabled();
        dialog->findChild<QListWidget*>()->item(1)->setSelected(true);
        accept->click();
    });
    const std::optional<QString> answer = Signing::widgetCardChooser()(cards);
    ASSERT_TRUE(seen);
    EXPECT_FALSE(okEnabledAtFirst);
    EXPECT_EQ(answer, QStringLiteral("card-2"));

    QTimer::singleShot(0, [] { button(*openDialog(), QDialogButtonBox::Cancel)->click(); });
    EXPECT_EQ(Signing::widgetCardChooser()(cards), std::nullopt);
}

// A card still being recognised is shown, so the user knows why they are asked,
// and cannot be chosen.
TEST(CardDialog, ACardStillBeingRecognisedIsShownButCannotBeChosen)
{
    const QList<CardChoice> cards{{QStringLiteral("card-1"), QStringLiteral("Reader A"), QString()},
                                  {QString(), QStringLiteral("Reader B"), QString(), true}};
    QStringList shown;
    bool selectable = true;
    bool okEnabled = true;
    QTimer::singleShot(0, [&] {
        QDialog* dialog = openDialog();
        ASSERT_NE(dialog, nullptr);
        shown = rows(*dialog);
        auto* list = dialog->findChild<QListWidget*>();
        const QRect row = list->visualItemRect(list->item(1));
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, row.center());
        selectable = !list->selectedItems().isEmpty();
        okEnabled = button(*dialog, QDialogButtonBox::Ok)->isEnabled();
        button(*dialog, QDialogButtonBox::Cancel)->click();
    });
    EXPECT_EQ(Signing::widgetCardChooser()(cards), std::nullopt);
    EXPECT_EQ(shown, (QStringList{QStringLiteral("Reader A"), QStringLiteral("Reader B — still being recognised")}));
    EXPECT_FALSE(selectable);
    EXPECT_FALSE(okEnabled);
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv); // the dialogs need more than a QCoreApplication
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
