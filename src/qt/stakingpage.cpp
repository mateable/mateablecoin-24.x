// Copyright (c) 2026 The Mateable Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <shutdown.h>
#include <qt/stakingpage.h>

#include <interfaces/wallet.h>
#include <pos/manager.h>
#include <qt/askpassphrasedialog.h>
#include <qt/bitcoinamountfield.h>
#include <qt/bitcoinunits.h>
#include <qt/guiutil.h>
#include <qt/optionsmodel.h>
#include <qt/stakinginfo.h>
#include <qt/walletmodel.h>
#include <wallet/receive.h>
#include <wallet/wallet.h>

#include <QColor>
#include <QDateTime>
#include <QGridLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

static QLabel* ValueLabel(QWidget* parent, const char* style = nullptr)
{
    QLabel* l = new QLabel(QStringLiteral("--"), parent);
    l->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    if (style) l->setObjectName(style);
    return l;
}

static void AddRow(QGridLayout* grid, int row, const QString& name, QLabel* value, QWidget* parent)
{
    grid->addWidget(new QLabel(name, parent), row, 0);
    grid->addWidget(value, row, 1);
}

/** A card like the Overview page's: styled panel with a white heading. */
static QFrame* Card(const QString& heading, QWidget* parent, QVBoxLayout*& body)
{
    QFrame* f = new QFrame(parent);
    f->setFrameShape(QFrame::StyledPanel);
    f->setFrameShadow(QFrame::Raised);
    body = new QVBoxLayout(f);
    body->setContentsMargins(14, 12, 14, 14);
    body->setSpacing(8);
    QLabel* h = new QLabel(heading, f);
    h->setObjectName("stakingHeading");
    body->addWidget(h);
    return f;
}

/** Two-column grid that keeps values next to their labels instead of at the far edge. */
static QGridLayout* RowGrid(QVBoxLayout* body)
{
    QGridLayout* g = new QGridLayout();
    g->setHorizontalSpacing(24);
    g->setVerticalSpacing(10);
    g->setColumnStretch(2, 1);
    g->setColumnMinimumWidth(1, 220);
    body->addLayout(g);
    return g;
}

StakingPage::StakingPage(const PlatformStyle* platformStyle, QWidget* parent)
    : QWidget(parent), m_platform_style(platformStyle)
{
    QHBoxLayout* page = new QHBoxLayout(this);
    page->setSpacing(12);
    QVBoxLayout* left = new QVBoxLayout();
    QVBoxLayout* right = new QVBoxLayout();
    left->setSpacing(12);
    right->setSpacing(12);
    page->addLayout(left, 1);
    page->addLayout(right, 1);

    QVBoxLayout* body;

    // ---- status + controls
    QFrame* status_card = Card(tr("Staking"), this, body);
    m_title = new QLabel(status_card);
    m_title->setObjectName("stakingMuted");
    m_status = new QLabel(status_card);
    QFont f = m_status->font();
    f.setPointSizeF(f.pointSizeF() * 1.25);
    f.setBold(true);
    m_status->setFont(f);
    m_status->setWordWrap(true);
    QHBoxLayout* buttons = new QHBoxLayout();
    m_main_button = new QPushButton(status_card);
    m_main_button->setDefault(true);
    m_lock_button = new QPushButton(tr("Lock Wallet"), status_card);
    m_lock_button->setToolTip(tr("Lock this wallet completely (it stops staking)"));
    buttons->addWidget(m_main_button);
    buttons->addWidget(m_lock_button);
    buttons->addStretch();
    body->addWidget(m_title);
    body->addWidget(m_status);
    body->addSpacing(4);
    body->addLayout(buttons);
    left->addWidget(status_card);

    // ---- this wallet
    QFrame* mine = Card(tr("Your Coins"), this, body);
    QGridLayout* mg = RowGrid(body);
    m_eligible = ValueLabel(mine, "stakingPrimary");
    m_waiting = ValueLabel(mine, "stakingMuted");
    m_rewards = ValueLabel(mine, "stakingReward");
    m_eta = ValueLabel(mine);
    m_waiting->setToolTip(tr("Coins that are still too new to stake (they need to age first)"));
    m_eta->setToolTip(tr("Rough estimate only, stake difficulty changes from block to block"));
    AddRow(mg, 0, tr("Staking Now:"), m_eligible, mine);
    AddRow(mg, 1, tr("Not Ready Yet (Coin Age):"), m_waiting, mine);
    AddRow(mg, 2, tr("Staking Rewards:"), m_rewards, mine);
    AddRow(mg, 3, tr("Est. Time to Next Stake:"), m_eta, mine);
    left->addWidget(mine);

    // ---- reserve
    QFrame* reserve = Card(tr("Staking Reserve"), this, body);
    QHBoxLayout* rh = new QHBoxLayout();
    rh->addWidget(new QLabel(tr("Keep at least"), reserve));
    m_reserve_field = new BitcoinAmountField(reserve);
    m_reserve_field->setMaximumWidth(330);
    rh->addWidget(m_reserve_field);
    rh->addWidget(new QLabel(tr("staking"), reserve));
    rh->addSpacing(8);
    m_reserve_save = new QPushButton(tr("Save"), reserve);
    rh->addWidget(m_reserve_save);
    rh->addStretch();
    m_reserve_note = new QLabel(tr("The Send screen won't send below this amount while this wallet stakes. 0 = no limit."), reserve);
    m_reserve_note->setObjectName("stakingMuted");
    m_reserve_note->setWordWrap(true);
    body->addLayout(rh);
    body->addWidget(m_reserve_note);
    left->addWidget(reserve);
    left->addStretch();

    // ---- network
    QFrame* net = Card(tr("Network"), this, body);
    QGridLayout* ng = RowGrid(body);
    m_net_weight = ValueLabel(net);
    m_reward = ValueLabel(net);
    m_pos_day = ValueLabel(net);
    m_share = ValueLabel(net, "stakingPrimary");
    m_net_weight->setToolTip(tr("Estimate of all coins staking on the network"));
    m_share->setToolTip(tr("Estimate from your staking coins, the coins staking network-wide and the stakes in the last 24 hours"));
    AddRow(ng, 0, tr("Coins Staking Network-wide:"), m_net_weight, net);
    AddRow(ng, 1, tr("Reward per Stake:"), m_reward, net);
    AddRow(ng, 2, tr("Stakes (Last 24h):"), m_pos_day, net);
    AddRow(ng, 3, tr("Your Est. Share:"), m_share, net);
    right->addWidget(net);

    // ---- recent stakes
    QFrame* recent = Card(tr("Recent Stakes"), this, body);
    m_stakes = new QTableWidget(0, 2, recent);
    m_stakes->setHorizontalHeaderLabels({tr("Date"), tr("Reward")});
    m_stakes->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_stakes->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_stakes->verticalHeader()->setVisible(false);
    m_stakes->setShowGrid(false);
    m_stakes->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_stakes->setSelectionMode(QAbstractItemView::NoSelection);
    m_stakes->setFocusPolicy(Qt::NoFocus);
    body->addWidget(m_stakes, 1);
    right->addWidget(recent, 1);

    connect(m_main_button, &QPushButton::clicked, this, &StakingPage::onMainButton);
    connect(m_lock_button, &QPushButton::clicked, this, &StakingPage::onLockButton);
    connect(m_reserve_save, &QPushButton::clicked, this, &StakingPage::onSaveReserve);

    m_status_timer = new QTimer(this);
    connect(m_status_timer, &QTimer::timeout, this, &StakingPage::updateStatus);
    m_numbers_timer = new QTimer(this);
    connect(m_numbers_timer, &QTimer::timeout, this, &StakingPage::updateNumbers);
}

void StakingPage::setWalletModel(WalletModel* model)
{
    m_model = model;
    if (!m_model) return;
    if (m_model->getOptionsModel()) {
        m_reserve_field->setDisplayUnit(m_model->getOptionsModel()->getDisplayUnit());
        connect(m_model->getOptionsModel(), &OptionsModel::displayUnitChanged, this, [this](BitcoinUnit unit) {
            m_reserve_field->setDisplayUnit(unit);
            updateNumbers();
        });
    }
    m_reserve_field->setValue(m_model->wallet().getStakeReserve());
    connect(m_model, &WalletModel::encryptionStatusChanged, this, &StakingPage::updateStatus);
    m_status_timer->start(1500);
    m_numbers_timer->start(20000);
    updateStatus();
}

void StakingPage::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    updateStatus();
    updateNumbers();
}

void StakingPage::updateStatus()
{
    if (ShutdownRequested()) return; // closing: wallet models are being freed, don't touch them
    if (!m_model) return;
    interfaces::Wallet& w = m_model->wallet();
    m_title->setText(tr("Wallet: <b>%1</b>").arg(GUIUtil::HtmlEscape(m_model->getDisplayName())));

    const bool crypted = w.isCrypted();
    const bool staking_only = w.isUnlockedForStakingOnly();
    const bool locked = crypted && w.isLocked() && !staking_only;
    QString text, color = "#ffaa44";
    if (!w.getStakingEnabled()) {
        text = tr("Not staking — staking is turned off for this wallet");
        m_main_action = Action::StartThisWallet;
        m_main_button->setText(tr("Start Staking With This Wallet"));
    } else if (!fStakerRunning) {
        text = tr("Not staking — staking is disabled (all wallets)");
        m_main_action = Action::StartAll;
        m_main_button->setText(tr("Enable Staking"));
    } else if (locked) {
        text = tr("Not staking — the wallet is locked");
        m_main_action = Action::UnlockStakingOnly;
        m_main_button->setText(tr("Unlock for Staking Only…"));
    } else {
        text = staking_only ? tr("Staking (sending is locked)") : tr("Staking");
        color = "#00d68f";
        m_main_action = Action::StopThisWallet;
        m_main_button->setText(tr("Stop Staking With This Wallet"));
    }
    m_status->setText(QString("<span style=\"color:%1\">● %2</span>").arg(color, text.toHtmlEscaped()));
    m_lock_button->setVisible(crypted);
    m_lock_button->setEnabled(crypted && (staking_only || !w.isLocked()));
}

void StakingPage::updateNumbers()
{
    if (ShutdownRequested()) return; // closing: wallet models are being freed, don't touch them
    if (!m_model || !m_model->getOptionsModel()) return;
    const BitcoinUnit unit = m_model->getOptionsModel()->getDisplayUnit();
    auto fmt = [unit](CAmount a) { return BitcoinUnits::formatWithUnit(unit, a, false, BitcoinUnits::SeparatorStyle::ALWAYS); };
    wallet::CWallet* pwallet = m_model->wallet().wallet();
    if (!pwallet) return;

    CAmount eligible = 0;
    int64_t eta = 0;
    const bool have = GetStakingEligibleBalanceAndETA(pwallet, eligible, eta);
    const CAmount spendable = wallet::GetSpendableBalance(*pwallet);
    m_eligible->setText(fmt(eligible));
    m_waiting->setText(fmt(std::max<CAmount>(0, spendable - eligible)));
    m_rewards->setText(fmt(m_model->getStakingRewards()));
    m_eta->setText(have ? FormatStakingETA(eta) : QStringLiteral("--"));

    NetStakingStats s;
    if (GetNetStakingStats(pwallet, s)) {
        const double net_coins = s.net_weight / COIN;
        m_net_weight->setText(QStringLiteral("%1 %2").arg(QLocale().toString(net_coins, 'f', 0), BitcoinUnits::shortName(unit)));
        m_reward->setText(fmt(s.reward));
        m_pos_day->setText(QString::number((int)s.pos_blocks_day));
        const double pool_day = s.pos_blocks_day * (double)s.reward; // satoshis paid to stakers per day
        if (eligible > 0 && s.net_weight + eligible > 0) {
            const double share = (double)eligible / (s.net_weight + (double)eligible);
            const double per_day = pool_day * share / COIN;
            m_share->setText(tr("~%1% (≈ %2 %3/day)").arg(QString::number(share * 100.0, 'f', share < 0.01 ? 3 : 1),
                QLocale().toString(per_day, 'f', per_day < 10 ? 2 : 0), BitcoinUnits::shortName(unit)));
        } else {
            m_share->setText(QStringLiteral("--"));
        }
    }

    const std::vector<WalletStake> stakes = GetRecentStakes(pwallet, 50);
    if (stakes.empty()) {
        m_stakes->setRowCount(1);
        auto* none = new QTableWidgetItem(tr("No stakes yet"));
        none->setForeground(QColor(0x88, 0x88, 0x88));
        m_stakes->setItem(0, 0, none);
        m_stakes->setItem(0, 1, new QTableWidgetItem(QString()));
        return;
    }
    m_stakes->setRowCount((int)stakes.size());
    for (int i = 0; i < (int)stakes.size(); ++i) {
        auto* d = new QTableWidgetItem(GUIUtil::dateTimeStr(stakes[i].time));
        auto* a = new QTableWidgetItem("+" + fmt(stakes[i].amount));
        a->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        a->setForeground(QColor(0x00, 0xd6, 0x8f));
        m_stakes->setItem(i, 0, d);
        m_stakes->setItem(i, 1, a);
    }
}

void StakingPage::onMainButton()
{
    if (!m_model) return;
    interfaces::Wallet& w = m_model->wallet();
    switch (m_main_action) {
    case Action::StartAll:
        stakeman_allow_from_gui();
        stakeman_request_start();
        break;
    case Action::StartThisWallet:
        w.setStakingEnabled(true);
        if (!fStakerRunning) { stakeman_allow_from_gui(); stakeman_request_start(); }
        break;
    case Action::UnlockStakingOnly: {
        AskPassphraseDialog dlg(AskPassphraseDialog::UnlockStakingOnly, this);
        dlg.setModel(m_model);
        dlg.exec();
        break;
    }
    case Action::StopThisWallet:
        w.setStakingEnabled(false);
        break;
    case Action::None:
        break;
    }
    QTimer::singleShot(400, this, &StakingPage::updateStatus);
    updateStatus();
}

void StakingPage::onLockButton()
{
    if (!m_model) return;
    m_model->wallet().lock();
    updateStatus();
}

void StakingPage::onSaveReserve()
{
    if (!m_model) return;
    bool valid = false;
    const CAmount amount = m_reserve_field->value(&valid);
    if (!valid || amount < 0) {
        m_reserve_field->setValid(false);
        QMessageBox::warning(this, tr("Staking reserve"), tr("Enter an amount to keep staking (0 for no limit)."));
        return;
    }
    if (!m_model->wallet().setStakeReserve(amount)) {
        QMessageBox::critical(this, tr("Staking reserve"), tr("Could not save the staking reserve."));
        return;
    }
    const BitcoinUnit unit = m_model->getOptionsModel()->getDisplayUnit();
    QMessageBox::information(this, tr("Staking reserve"),
        amount > 0 ? tr("Saved. The Send screen will keep at least %1 in this wallet while it stakes.").arg(BitcoinUnits::formatWithUnit(unit, amount))
                   : tr("Saved. No staking reserve: the Send screen can send everything (it still warns first)."));
}
