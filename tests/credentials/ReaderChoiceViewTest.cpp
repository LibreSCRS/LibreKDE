// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
//
// The credentials window as it is shown when it has no card of its own to
// manage: the real Main.qml against the shared agent double, with a card in each
// of two readers, answered with the mouse.
#include "CredentialController.h"
#include "TestBus.h"

#include <LibreSCRS/AgentClient/AgentCapabilities.h>

#include <KLocalizedContext>

#include <QApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#include <gtest/gtest.h>

#include <memory>
#include <utility>

using namespace LibreSCRS::AgentClient::Fakes;
namespace Client = LibreSCRS::AgentClient;
using LibreKDE::Credentials::CredentialController;
using State = CredentialController::State;

namespace {

class ReaderChoiceView : public ::testing::Test
{
protected:
    void SetUp() override
    {
        FakeAgent::Config cfg;
        cfg.resolution = resolution;
        cfg.capabilities = Client::Cap::PinManagement;
        cfg.credResult = QVariantMap{{QStringLiteral("outcome"), QStringLiteral("ok")}};
        harness = std::make_unique<Harness>(cfg, BusNames::UniqueAndWellKnown);
        if (secondCard) {
            harness->emitReaderArrivesEmpty();
            harness->emitArrivedReaderCardAdded(Client::Cap::PinManagement);
            harness->emitArrivedReaderHasCard();
        }

        engine = std::make_unique<QQmlApplicationEngine>();
        // The context object the program itself installs (main.cpp), deprecated
        // or not: its warning belongs there, once.
        QT_WARNING_PUSH
        QT_WARNING_DISABLE_DEPRECATED
        engine->rootContext()->setContextObject(new KLocalizedContext(engine.get()));
        QT_WARNING_POP
        engine->loadFromModule("org.librescrs.credentials", "Main");
        ASSERT_FALSE(engine->rootObjects().isEmpty());
        window = qobject_cast<QQuickWindow*>(engine->rootObjects().constFirst());
        ASSERT_NE(window, nullptr);
        controller = window->findChild<CredentialController*>();
        ASSERT_NE(controller, nullptr);
        window->show();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(window));
    }

    // A visible item in the window whose `text` is @p text.
    QQuickItem* itemWithText(const QString& text) const
    {
        QList<QQuickItem*> pending{window->contentItem()};
        while (!pending.isEmpty()) {
            QQuickItem* item = pending.takeFirst();
            if (!item->isVisible()) {
                continue;
            }
            if (item->property("text").toString() == text && item->width() > 0 && item->height() > 0) {
                return item;
            }
            pending << item->childItems();
        }
        return nullptr;
    }

    void click(QQuickItem* target) const
    {
        // Items show up before the layout has given them their place.
        const QRectF inside(QPointF(0, 0), QSizeF(window->width(), window->height()));
        QRectF last;
        ASSERT_TRUE(waitFor([&] {
            const QRectF now = target->mapRectToScene(QRectF(0, 0, target->width(), target->height()));
            return inside.contains(now) && std::exchange(last, now) == now;
        })) << "nothing to click inside the window";
        const QPointF centre = target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre.toPoint());
    }

    QString resolution;
    bool secondCard = true;
    std::unique_ptr<Harness> harness;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow* window = nullptr;
    CredentialController* controller = nullptr;
};

class RecognisedCardView : public ReaderChoiceView
{
protected:
    RecognisedCardView()
    {
        resolution = QStringLiteral("resolving");
        secondCard = false;
    }
};

} // namespace

// A card is in the reader and the agent is still recognising it: the window does
// not ask for one.
TEST_F(RecognisedCardView, SaysTheCardIsBeingDetected)
{
    EXPECT_TRUE(waitFor([&] { return itemWithText(QStringLiteral("Detecting a card…")) != nullptr; }));
    EXPECT_EQ(itemWithText(QStringLiteral("Insert the card in the reader.")), nullptr);
    harness->setCardPresent(false);
    EXPECT_TRUE(waitFor([&] { return itemWithText(QStringLiteral("Insert the card in the reader.")) != nullptr; }));
}

TEST_F(ReaderChoiceView, SeveralCardsAreOfferedByReaderAndTheClickDecides)
{
    ASSERT_TRUE(waitFor(
        [&] { return controller->state() == int(State::ChooseReader) && controller->readerChoices().size() == 2; }));
    EXPECT_TRUE(waitFor([&] { return itemWithText(QStringLiteral("Which card do you want to manage?")) != nullptr; }));
    EXPECT_NE(itemWithText(QStringLiteral("Fake")), nullptr);
    QQuickItem* second = nullptr;
    ASSERT_TRUE(waitFor([&] { return (second = itemWithText(QStringLiteral("Fake2"))) != nullptr; }));
    EXPECT_EQ(harness->operationCount(), 0);

    click(second);
    ASSERT_TRUE(waitFor([&] { return controller->readerLabel() == QStringLiteral("Fake2"); }));
    EXPECT_TRUE(waitFor([&] { return controller->state() == int(State::Empty); }));
    EXPECT_TRUE(waitFor([&] { return itemWithText(QStringLiteral("Fake")) == nullptr; }));
}

TEST_F(ReaderChoiceView, AMissingReaderIsNamedAsSuchAboveTheOthers)
{
    controller->bindReader(QStringLiteral("/org/librescrs/Agent/reader/99"));
    ASSERT_TRUE(waitFor([&] { return controller->readerChoices().size() == 2; }));
    EXPECT_EQ(controller->state(), int(State::ReaderMissing));
    EXPECT_TRUE(waitFor([&] { return itemWithText(QStringLiteral("The reader isn't connected.")) != nullptr; }));
    EXPECT_NE(itemWithText(QStringLiteral("Or manage the card in another reader:")), nullptr);
    EXPECT_NE(itemWithText(QStringLiteral("Fake")), nullptr);
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
