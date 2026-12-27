// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0
//
// The certificate question as the widget shows it: the real CardDetail.qml over
// the real `org.librescrs.smartcard` plugin of this build, against the shared
// agent double, answered with the mouse. A click on a row empties the list the
// row lives in, so each case also checks that the clicked item was not
// destroyed while its own click was still being handled.

#include "TestBus.h"

#include <LibreSCRS/AgentClient/AgentCapabilities.h>

#include <QAccessible>
#include <QFile>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QVariantList>

#include <gtest/gtest.h>

#include <memory>
#include <utility>

using namespace LibreSCRS::AgentClient::Fakes;
namespace Client = LibreSCRS::AgentClient;

namespace {

// CardStateModel::State, as `smartCard.state` carries it.
constexpr int kPkiOnly = 3;

// Whether an item was destroyed between its released() and the end of its
// clicked(): QML handlers run before a C++ connection made later, so
// onClicked() here runs after the item's own.
class ClickProbe : public QObject
{
    Q_OBJECT
public:
    explicit ClickProbe(QObject* item)
    {
        connect(item, SIGNAL(released()), this, SLOT(onReleased()));
        connect(item, SIGNAL(clicked()), this, SLOT(onClicked()));
        connect(item, &QObject::destroyed, this, [this] { destroyedUnderClick = destroyedUnderClick || inClick; });
    }
    bool clicked = false;
    bool inClick = false;
    bool destroyedUnderClick = false;

private Q_SLOTS:
    void onReleased()
    {
        inClick = true;
    }
    void onClicked()
    {
        clicked = true;
        inClick = false;
    }
};

class SignQuestionView : public ::testing::Test
{
protected:
    void SetUp() override
    {
        FakeAgent::Config cfg;
        cfg.capabilities = Client::Cap::Pki;
        cfg.certScript = {
            {QStringLiteral("cert-a"), true, QStringLiteral("Ana <b>A</b>"), QStringLiteral("Test CA"), {}, {}, 0b11},
            {QStringLiteral("cert-b"), true, QStringLiteral("Ana"), QStringLiteral("Test CA"), {}, {}, 0b01}};
        harness = std::make_unique<Harness>(cfg, BusNames::UniqueAndWellKnown);

        engine = std::make_unique<QQmlEngine>();
        engine->addImportPath(QStringLiteral(LIBREKDE_QML_IMPORT_DIR));
        QQmlComponent card(engine.get());
        card.setData("import org.librescrs.smartcard\nSmartCard {}\n", QUrl());
        smartCard.reset(card.create());
        ASSERT_NE(smartCard, nullptr) << card.errorString().toStdString();

        window = std::make_unique<QQuickWindow>();
        window->resize(480, 640);
        ASSERT_NO_FATAL_FAILURE(show(QStringLiteral("CardDetail.qml")));
        window->show();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(window.get()));

        ASSERT_TRUE(waitFor([&] { return smartCard->property("state").toInt() == kPkiOnly; }));
        ASSERT_NE(visibleButton(QStringLiteral("document-sign")), nullptr);
        ASSERT_EQ(rows().size(), 0);

        const QString input = dir.filePath(QStringLiteral("doc.pdf"));
        QFile f(input);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("%PDF-1.4\n");
        f.close();
        ASSERT_TRUE(QMetaObject::invokeMethod(smartCard.get(), "signFile", Q_ARG(QString, input)));
        ASSERT_TRUE(waitFor([&] { return rows().size() == 2; })) << "the question never appeared";
    }

    void TearDown() override
    {
        view.reset();
        window.reset();
        smartCard.reset();
        engine.reset();
    }

    QQuickItem* list() const
    {
        return view->findChild<QQuickItem*>(QStringLiteral("signQuestionRows"));
    }

    // The question's rows as they stand on the screen, top to bottom.
    QList<QQuickItem*> rows() const
    {
        QList<QQuickItem*> out;
        QQuickItem* l = list();
        const int count = l != nullptr ? l->property("count").toInt() : 0;
        for (int i = 0; i < count; ++i) {
            QQuickItem* item = nullptr;
            QMetaObject::invokeMethod(l, "itemAt", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, i));
            if (item != nullptr && item->isVisible() && item->width() > 0 && item->height() > 0) {
                out << item;
            }
        }
        return out;
    }

    QQuickItem* visibleButton(const QString& iconName) const
    {
        return findItem([&](QQuickItem* item) {
            return QQmlProperty(item, QStringLiteral("icon.name")).read().toString() == iconName && item->isVisible() &&
                   item->width() > 0 && item->height() > 0;
        });
    }

    // By item, not by QObject: an item a Repeater made is no QObject child of
    // the view.
    template <typename Match>
    QQuickItem* findItem(Match match) const
    {
        QList<QQuickItem*> todo{view.get()};
        while (!todo.isEmpty()) {
            QQuickItem* item = todo.takeFirst();
            if (match(item)) {
                return item;
            }
            todo += item->childItems();
        }
        return nullptr;
    }

    static QStringList texts(QQuickItem* row)
    {
        QStringList out;
        for (auto* item : row->findChildren<QQuickItem*>()) {
            if (item->inherits("QQuickText") && item->isVisible()) {
                EXPECT_EQ(item->property("textFormat").toInt(), int(Qt::PlainText));
                out << item->property("text").toString();
            }
        }
        return out;
    }

    // Items show up before the layout has given them their place.
    bool inPlace(QQuickItem* item) const
    {
        const QRectF inside(QPointF(0, 0), QSizeF(window->width(), window->height()));
        QRectF last;
        return waitFor([&] {
            const QRectF now = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
            return inside.contains(now) && std::exchange(last, now) == now;
        });
    }

    void click(QQuickItem* target)
    {
        ASSERT_TRUE(inPlace(target)) << "nothing to click inside the window";
        const QPointF centre = target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
        QTest::mouseClick(window.get(), Qt::LeftButton, Qt::NoModifier, centre.toPoint());
    }

    QQuickItem* chip(const QString& reader) const
    {
        return findItem([&](QQuickItem* item) {
            return item->objectName() == QLatin1String("readerChip") &&
                   item->property("modelData").toString() == reader;
        });
    }

    void show(const QString& file)
    {
        QQmlComponent component(engine.get(), QUrl::fromLocalFile(QStringLiteral(LIBREKDE_PLASMOID_UI_DIR "/") + file));
        view.reset(qobject_cast<QQuickItem*>(component.createWithInitialProperties(
            {{QStringLiteral("smartCard"), QVariant::fromValue(smartCard.get())}})));
        ASSERT_NE(view, nullptr) << component.errorString().toStdString();
        view->setParentItem(window->contentItem());
        view->setSize(QSizeF(window->width(), window->height()));
    }

    void insertSecondCard()
    {
        harness->emitReaderArrivesEmpty();
        harness->emitArrivedReaderCardAdded(Client::Cap::Pki);
        harness->emitArrivedReaderHasCard();
        ASSERT_TRUE(waitFor([&] { return smartCard->property("readersWithCards").toStringList().size() == 2; }));
    }

    // The popup's whole content, the question of SetUp() put away, and the
    // button that asks for a file pressed.
    void askForAFile()
    {
        ASSERT_TRUE(QMetaObject::invokeMethod(smartCard.get(), "cancelSignQuestion"));
        ASSERT_NO_FATAL_FAILURE(show(QStringLiteral("CardView.qml")));
        ASSERT_TRUE(waitFor([&] { return visibleButton(QStringLiteral("document-sign")) != nullptr; }));
        click(visibleButton(QStringLiteral("document-sign")));
        ASSERT_TRUE(waitFor([&] { return openFileDialog() != nullptr; })) << "the button opened no file dialog";
    }

    QObject* openFileDialog() const
    {
        for (auto* candidate : view->findChildren<QObject*>()) {
            if (candidate->inherits("QQuickFileDialog") && candidate->property("visible").toBool()) {
                return candidate;
            }
        }
        return nullptr;
    }

    // What the user does in the dialog, which has to be there still.
    void chooseTheFile()
    {
        // A page the Loader let go of is deleted from the event loop.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QObject* dialog = openFileDialog();
        ASSERT_NE(dialog, nullptr) << "the file dialog went away";
        const QUrl file = QUrl::fromLocalFile(dir.filePath(QStringLiteral("doc.pdf")));
        ASSERT_TRUE(dialog->setProperty("selectedFile", file));
        ASSERT_TRUE(QMetaObject::invokeMethod(dialog, "accept"));
        EXPECT_FALSE(dialog->property("visible").toBool());
    }

    void expectNotice() const
    {
        const auto notice = [&] {
            return findItem([](QQuickItem* item) { return item->objectName() == QLatin1String("signNotice"); });
        };
        ASSERT_TRUE(waitFor([&] { return notice() != nullptr && notice()->isVisible() && notice()->height() > 0; }));
        EXPECT_FALSE(notice()->property("text").toString().isEmpty());
    }

    QTemporaryDir dir;
    std::unique_ptr<Harness> harness;
    std::unique_ptr<QQmlEngine> engine;
    std::unique_ptr<QObject> smartCard;
    std::unique_ptr<QQuickItem> view;
    std::unique_ptr<QQuickWindow> window;
};

} // namespace

TEST_F(SignQuestionView, ShowsEveryCertificateChoosesNoneAndSignsWithTheClickedOne)
{
    EXPECT_EQ(texts(rows().at(0)),
              (QStringList{QStringLiteral("Ana <b>A</b>"), QStringLiteral("Signature — issuer: Test CA")}));
    EXPECT_EQ(texts(rows().at(1)),
              (QStringList{QStringLiteral("Ana"), QStringLiteral("Authentication — issuer: Test CA")}));
    for (QQuickItem* row : rows()) {
        EXPECT_FALSE(row->property("highlighted").toBool());
        EXPECT_FALSE(row->property("checked").toBool());
        EXPECT_FALSE(row->hasActiveFocus());
        EXPECT_TRUE(inPlace(row)) << "a row lies outside the window";
    }
    EXPECT_EQ(visibleButton(QStringLiteral("document-sign")), nullptr) << "a second sign is not on offer meanwhile";
    EXPECT_EQ(harness->signCallCount(), 0);

    ClickProbe probe(rows().at(1));
    click(rows().at(1));
    ASSERT_TRUE(probe.clicked) << "the click never reached the row";
    EXPECT_FALSE(probe.destroyedUnderClick);
    ASSERT_TRUE(waitFor([&] { return harness->signCallCount() == 1; }));
    EXPECT_EQ(harness->lastSignCertId(), QStringLiteral("cert-b"));
    EXPECT_TRUE(waitFor([&] { return rows().isEmpty(); }));
    EXPECT_TRUE(waitFor([&] { return visibleButton(QStringLiteral("document-sign")) != nullptr; }));
}

TEST_F(SignQuestionView, CancelTakesTheQuestionAwayAndSignsNothing)
{
    QQuickItem* cancel = visibleButton(QStringLiteral("dialog-cancel"));
    ASSERT_NE(cancel, nullptr);
    ClickProbe probe(cancel);
    click(cancel);
    ASSERT_TRUE(probe.clicked);
    EXPECT_TRUE(waitFor([&] { return rows().isEmpty(); }));
    QQuickItem* sign = visibleButton(QStringLiteral("document-sign"));
    ASSERT_NE(sign, nullptr);
    EXPECT_TRUE(sign->isEnabled());
    EXPECT_EQ(visibleButton(QStringLiteral("dialog-close")), nullptr) << "no message to dismiss after one's own Cancel";
    EXPECT_EQ(harness->signCallCount(), 0);
}

// The card is the one shown when the button was pressed. Replaced while the file
// was being chosen, nothing is signed and the widget says so.
TEST_F(SignQuestionView, AFileChosenAfterTheCardWasReplacedSaysSo)
{
    ASSERT_NO_FATAL_FAILURE(askForAFile());
    harness->setCardPresent(false);
    ASSERT_TRUE(waitFor([&] { return smartCard->property("state").toInt() == 0; }));
    harness->setCardPresent(true);
    ASSERT_TRUE(waitFor([&] { return smartCard->property("state").toInt() == kPkiOnly; }));

    ASSERT_NO_FATAL_FAILURE(chooseTheFile());
    ASSERT_NO_FATAL_FAILURE(expectNotice());
    EXPECT_TRUE(rows().isEmpty());
    EXPECT_EQ(harness->signCallCount(), 0);

    ASSERT_TRUE(waitFor([&] { return visibleButton(QStringLiteral("dialog-close")) != nullptr; }));
    click(visibleButton(QStringLiteral("dialog-close")));
    EXPECT_TRUE(waitFor([&] { return smartCard->property("signNotice").toString().isEmpty(); }));
}

// A second card turns the popup from one card's page into the readers' one. The
// file dialog is not part of either, so it stays, and the file goes to the card
// it was asked for.
TEST_F(SignQuestionView, ASecondCardDoesNotCloseTheFileDialog)
{
    ASSERT_NO_FATAL_FAILURE(askForAFile());
    ASSERT_NO_FATAL_FAILURE(insertSecondCard());
    ASSERT_TRUE(waitFor([&] { return chip(QStringLiteral("Fake2")) != nullptr; }));

    ASSERT_NO_FATAL_FAILURE(chooseTheFile());
    ASSERT_TRUE(waitFor([&] { return rows().size() == 2; }));
    EXPECT_EQ(smartCard->property("readerName").toString(), QStringLiteral("Fake"));
    EXPECT_TRUE(smartCard->property("signNotice").toString().isEmpty());
}

// The other way: the card the file is for is pulled and one page is left. The
// file is chosen all the same, and the answer to it is that its card is gone.
TEST_F(SignQuestionView, PullingOneOfTwoCardsDoesNotCloseTheFileDialog)
{
    ASSERT_NO_FATAL_FAILURE(insertSecondCard());
    ASSERT_NO_FATAL_FAILURE(askForAFile());
    ASSERT_NE(chip(QStringLiteral("Fake2")), nullptr);
    harness->setCardPresent(false);
    ASSERT_TRUE(waitFor([&] { return smartCard->property("readerName").toString() == QStringLiteral("Fake2"); }));
    ASSERT_TRUE(waitFor([&] { return chip(QStringLiteral("Fake2")) == nullptr; }));

    ASSERT_NO_FATAL_FAILURE(chooseTheFile());
    ASSERT_NO_FATAL_FAILURE(expectNotice());
    EXPECT_FALSE(smartCard->property("signingBusy").toBool());
    EXPECT_EQ(harness->signCallCount(), 0);
}

// The reader the user turned away from while it was asking says so on its own
// button, to a screen reader as well.
TEST_F(SignQuestionView, AReaderWaitingForAnAnswerIsMarkedOnItsButton)
{
    ASSERT_NO_FATAL_FAILURE(insertSecondCard());
    ASSERT_NO_FATAL_FAILURE(show(QStringLiteral("CardView.qml")));

    const auto icon = [&](const QString& reader) {
        return QQmlProperty(chip(reader), QStringLiteral("icon.name")).read().toString();
    };
    const auto description = [&](const QString& reader) {
        QAccessibleInterface* iface = QAccessible::queryAccessibleInterface(chip(reader));
        return iface != nullptr ? iface->text(QAccessible::Description) : QStringLiteral("no interface");
    };
    const QString first = QStringLiteral("Fake");
    const QString second = QStringLiteral("Fake2");
    ASSERT_TRUE(waitFor([&] { return chip(first) != nullptr && chip(second) != nullptr; }));
    ASSERT_EQ(rows().size(), 2) << "the question is on display, so nothing needs marking";
    const QString plainIcon = icon(second);
    EXPECT_EQ(icon(first), plainIcon);
    EXPECT_TRUE(description(first).isEmpty());

    click(chip(second));
    ASSERT_TRUE(waitFor([&] { return rows().isEmpty(); }));
    EXPECT_NE(icon(first), plainIcon);
    EXPECT_EQ(icon(second), plainIcon);
    EXPECT_FALSE(description(first).isEmpty());
    EXPECT_TRUE(description(second).isEmpty());

    click(chip(first));
    EXPECT_TRUE(waitFor([&] { return rows().size() == 2; }));
    EXPECT_EQ(icon(first), plainIcon);
}

#include "SignQuestionViewTest.moc"
