// Copyright (c) 2026 The Mateable Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_STAKINGPAGE_H
#define BITCOIN_QT_STAKINGPAGE_H

#include <QWidget>

class BitcoinAmountField;
class PlatformStyle;
class WalletModel;

QT_BEGIN_NAMESPACE
class QLabel;
class QPushButton;
class QTableWidget;
class QTimer;
QT_END_NAMESPACE

/** Staking tab: status and controls for the wallet shown, its numbers, the network, the reserve and recent stakes. */
class StakingPage : public QWidget
{
    Q_OBJECT

public:
    explicit StakingPage(const PlatformStyle* platformStyle, QWidget* parent = nullptr);
    void setWalletModel(WalletModel* model);

public Q_SLOTS:
    void updateStatus();
    void updateNumbers();

protected:
    void showEvent(QShowEvent* event) override;

private Q_SLOTS:
    void onMainButton();
    void onLockButton();
    void onSaveReserve();

private:
    enum class Action { None, StartAll, StartThisWallet, UnlockStakingOnly, StopThisWallet };

    WalletModel* m_model{nullptr};
    const PlatformStyle* m_platform_style;
    Action m_main_action{Action::None};

    QLabel* m_title;
    QLabel* m_status;
    QPushButton* m_main_button;
    QPushButton* m_lock_button;

    QLabel* m_eligible;
    QLabel* m_waiting;
    QLabel* m_rewards;
    QLabel* m_eta;

    QLabel* m_net_weight;
    QLabel* m_reward;
    QLabel* m_pos_day;
    QLabel* m_share;

    BitcoinAmountField* m_reserve_field;
    QPushButton* m_reserve_save;
    QLabel* m_reserve_note;

    QTableWidget* m_stakes;
    QTimer* m_status_timer;
    QTimer* m_numbers_timer;
};

#endif // BITCOIN_QT_STAKINGPAGE_H
