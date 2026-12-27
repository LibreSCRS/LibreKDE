// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: 2026 hirashix0

#include "SignSeams.h"

#include "CertificateText.h" // LibreKDE::certificateRowText
#include "SignJob.h"

#include <LibreSCRS/AgentClient/Types.h> // LibreSCRS::AgentClient::CertificateInfo

#include <KLocalizedString>

#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QList>
#include <QListWidget>
#include <QPushButton>
#include <QString>
#include <QStringList>
#include <QStyle>
#include <QVBoxLayout>

#include <utility>

namespace LibreKDE::Signing {

namespace {

/// @brief Modal single-choice dialog over @p labels; the answer is the chosen
///        ROW (see the file comment of SignSeams.h for why not the text).
class ChoiceDialog : public QDialog
{
public:
    ChoiceDialog(const QString& windowTitle, const QString& promptText, const QStringList& labels)
    {
        setWindowTitle(windowTitle);
        setModal(true);
        auto* layout = new QVBoxLayout(this);
        auto* prompt = new QLabel(promptText, this);
        // The prompt is a translated literal, not card data: the agent-supplied
        // names go into the list, whose items never interpret rich text. Pinned
        // plain anyway so the label cannot start rendering markup if the prompt
        // ever becomes data.
        prompt->setTextFormat(Qt::PlainText);
        m_list = new QListWidget(this);
        m_list->addItems(labels);
        m_list->setSelectionMode(QAbstractItemView::SingleSelection);
        // Wide enough to show a row whole, so what tells two rows apart is not
        // scrolled out of sight.
        m_list->setMinimumWidth(m_list->sizeHintForColumn(0) + 2 * m_list->frameWidth() +
                                m_list->style()->pixelMetric(QStyle::PM_ScrollBarExtent));
        // A hand-built dialog has to name its list itself, or it reaches a
        // screen reader unnamed.
        prompt->setBuddy(m_list);
        m_list->setAccessibleName(promptText);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        QPushButton* ok = buttons->button(QDialogButtonBox::Ok);
        ok->setEnabled(false);
        connect(m_list, &QListWidget::itemSelectionChanged, ok,
                [this, ok]() { ok->setEnabled(chosenRow().has_value()); });
        connect(m_list, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(prompt);
        layout->addWidget(m_list);
        layout->addWidget(buttons);
    }

    void disableRow(qsizetype row)
    {
        m_list->item(static_cast<int>(row))->setFlags(Qt::NoItemFlags);
    }

    /// The SELECTED row, not the current one: a list makes its first row current
    /// just by taking the keyboard focus, which is not a choice.
    [[nodiscard]] std::optional<qsizetype> chosenRow() const
    {
        const QModelIndexList selected = m_list->selectionModel()->selectedRows();
        return selected.isEmpty() ? std::nullopt : std::optional<qsizetype>(selected.first().row());
    }

private:
    QListWidget* m_list = nullptr;
};

} // namespace

void askForCertificateInDialog(LibreKDE::SignJob& job)
{
    using LibreSCRS::AgentClient::CertificateInfo;
    QObject::connect(&job, &SignJob::certificateChoiceRequested, &job, [&job](const QList<CertificateInfo>& cands) {
        QStringList labels;
        labels.reserve(cands.size());
        for (const CertificateInfo& c : cands) {
            labels << certificateRowText(c);
        }
        auto* dialog = new ChoiceDialog(
            i18nc("@title:window", "Choose a Signing Certificate"),
            i18nc("@label:listbox", "This card has several signing certificates. Choose one:"), labels);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        QObject::connect(dialog, &QDialog::accepted, &job, [&job, dialog, cands]() {
            if (const std::optional<qsizetype> row = dialog->chosenRow()) {
                job.chooseCertificate(cands.at(*row).id);
            } else {
                job.declineCertificateChoice();
            }
        });
        QObject::connect(dialog, &QDialog::rejected, &job, &SignJob::declineCertificateChoice);
        QObject::connect(&job, &SignJob::failed, dialog, &QObject::deleteLater);
        QObject::connect(&job, &QObject::destroyed, dialog, &QObject::deleteLater);
        dialog->show();
        dialog->activateWindow();
    });
}

LibreKDE::CardChooser widgetCardChooser()
{
    return [](const QList<LibreKDE::CardChoice>& cands) -> std::optional<QString> {
        QStringList labels;
        labels.reserve(cands.size());
        QList<qsizetype> recognising;
        for (const LibreKDE::CardChoice& c : cands) {
            // The reader name is what a person can act on; the card id is an
            // opaque token and only worth showing when there is nothing better.
            // The card type is appended when the agent has resolved it — it is
            // empty until a read does, so it can never be the whole label.
            QString label = c.readerName.isEmpty() ? c.cardId : c.readerName;
            if (!c.cardType.isEmpty()) {
                label += QStringLiteral(" — %1").arg(c.cardType);
            }
            if (c.recognising) {
                label = i18nc("@item:inlistbox %1 is the card reader; its card cannot be chosen yet",
                              "%1 — still being recognised", label);
                recognising << labels.size();
            }
            labels << label;
        }

        ChoiceDialog dialog(i18nc("@title:window", "Choose a Card to Sign With"),
                            i18nc("@label:listbox", "There is more than one card. Choose the one to sign with:"),
                            labels);
        for (const qsizetype row : std::as_const(recognising)) {
            dialog.disableRow(row);
        }
        if (dialog.exec() != QDialog::Accepted) {
            return std::nullopt;
        }
        const std::optional<qsizetype> row = dialog.chosenRow();
        return row ? std::optional<QString>(cands.at(*row).cardId) : std::nullopt;
    };
}

} // namespace LibreKDE::Signing
