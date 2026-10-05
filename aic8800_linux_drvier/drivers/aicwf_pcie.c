
#include <linux/jiffies.h>
//#include <linux/timekeeping.h>
#include <linux/pci.h>
#include <linux/module.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include "aicwf_pcie.h"
#include "pcie_host.h"
#include "aicwf_txrxif.h"
#include "rwnx_defs.h"
#include "rwnx_platform.h"
#include "aic_bsp_export.h"
#include "lmac_msg.h"
#include "rwnx_msg_tx.h"

extern uint8_t scanning;
extern u8 dhcped;
extern int testmode;

#ifdef AICWF_PCIE_SUPPORT

static const struct pci_device_id aic8820_pci_ids[] = {
    {PCI_DEVICE(AIC8800D80_PCI_VENDOR_ID,AIC8800D80_PCI_DEVICE_ID)},
    {PCI_DEVICE(AIC8800D80X2_PCI_VENDOR_ID,AIC8800D80X2_PCI_DEVICE_ID)},
    { }
};

MODULE_DEVICE_TABLE(pci, aic8820_pci_ids);

#ifdef CONFIG_WS
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0)
static struct wakeup_source *pci_ws;
#endif

void rwnx_pm_stay_awake_pc(struct rwnx_hw *rwnx_hw)
{
	printk("%s\n", __func__);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0)
	spin_lock_bh(&rwnx_hw->pcidev->ws_lock);
	if(pci_ws != NULL)
		__pm_stay_awake(pci_ws);
	spin_unlock_bh(&rwnx_hw->pcidev->ws_lock);
#endif
}

void rwnx_pm_relax_pc(struct rwnx_hw *rwnx_hw)
{
	printk("%s\n", __func__);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0)
	spin_lock_bh(&rwnx_hw->pcidev->ws_lock);
	if(pci_ws != NULL)
		__pm_relax(pci_ws);
	spin_unlock_bh(&rwnx_hw->pcidev->ws_lock);
#endif
}

static void register_ws(void)
{
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0)
	pci_ws = wakeup_source_register("wifisleep");
#endif
}

static void unregister_ws(void)
{
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0)
	wakeup_source_unregister(pci_ws);
#endif
}
#endif

#ifdef CONFIG_TEMP_CONTROL
static int update_state(s8_l value, u8_l current_state)
{
	s8_l thd_1 = g_rwnx_plat->pcidev->tp_thd_1;
	s8_l thd_2 = g_rwnx_plat->pcidev->tp_thd_2;

	if (value > thd_2)
		return 2;
	else if (value > (thd_2 - BUFFERING_V2) && (current_state == 2))
		return 2;
	else if (value > thd_1 && current_state != 2)
		return 1;
	else if (value > (thd_1 - BUFFERING_V1) && current_state == 1)
		return 1;
	else if (current_state == 0)
		return 0;
	else
		return 1;
}

void aicwf_netif_ctrl(struct aic_pci_dev *pcidev, int val)
{
	unsigned long flags;
	struct rwnx_vif *rwnx_vif;

	if (pcidev->net_stop)
		return;

	spin_lock_irqsave(&pcidev->tx_flow_lock, flags);
	list_for_each_entry(rwnx_vif, &pcidev->rwnx_hw->vifs, list) {
		if (!rwnx_vif || !rwnx_vif->ndev || !rwnx_vif->up)
			continue;
		netif_tx_stop_all_queues(rwnx_vif->ndev);
	}
	spin_unlock_irqrestore(&pcidev->tx_flow_lock, flags);
	pcidev->net_stop = true;
	mod_timer(&pcidev->netif_timer, jiffies + msecs_to_jiffies(val));
}

void aicwf_temp_ctrl(struct aic_pci_dev *pcidev)
{
	if (pcidev->set_level) {
		if (pcidev->set_level == 1) {
			pcidev->get_level = 1;
			aicwf_netif_ctrl(pcidev, pcidev->interval_t1);
		} else if (pcidev->set_level == 2) {
			pcidev->get_level = 2;
			aicwf_netif_ctrl(pcidev, pcidev->interval_t2);
		}
		return;
	}

	if (pcidev->cur_temp > (pcidev->tp_thd_1 - 8)) {
		if (update_state(pcidev->cur_temp, pcidev->cur_stat) == 1) {
			pcidev->get_level = 1;
			pcidev->cur_stat = 1;
			aicwf_netif_ctrl(pcidev, pcidev->interval_t1);
		} else if (update_state(pcidev->cur_temp, pcidev->cur_stat) == 2) {
			pcidev->get_level = 2;
			pcidev->cur_stat = 2;
			aicwf_netif_ctrl(pcidev, pcidev->interval_t2);
		}
		return;
	}

	if (pcidev->cur_stat) {
		AICWFDBG(LOGINFO, "reset cur_stat");
		pcidev->cur_stat = 0;
		pcidev->get_level = 0;
	}
}

void aicwf_netif_worker(struct work_struct *work)
{
	struct aic_pci_dev *pcidev = container_of(work, struct aic_pci_dev, netif_work);
	unsigned long flags;
	struct rwnx_vif *rwnx_vif;

	spin_lock_irqsave(&pcidev->tx_flow_lock, flags);
	list_for_each_entry(rwnx_vif, &pcidev->rwnx_hw->vifs, list) {
		if (!rwnx_vif || !rwnx_vif->ndev || !rwnx_vif->up)
			continue;
		netif_tx_wake_all_queues(rwnx_vif->ndev);
	}
	spin_unlock_irqrestore(&pcidev->tx_flow_lock, flags);
	pcidev->net_stop = false;
}

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 14, 0)
static void aicwf_netif_timer(ulong data)
#else
static void aicwf_netif_timer(struct timer_list *t)
#endif
{
#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 14, 0)
	struct aic_pci_dev *pcidev = (struct aic_pci_dev *)data;
#else
	struct aic_pci_dev *pcidev = from_timer(pcidev, t, netif_timer);
#endif
	if (!work_pending(&pcidev->netif_work))
		schedule_work(&pcidev->netif_work);
}

void aicwf_temp_ctrl_worker(struct work_struct *work)
{
	struct rwnx_hw *rwnx_hw;
	struct mm_set_vendor_swconfig_cfm cfm;
	struct aic_pci_dev *pcidev = container_of(work, struct aic_pci_dev, tp_ctrl_work);
	rwnx_hw = pcidev->rwnx_hw;

	if (pcidev->bus_if->state == BUS_DOWN_ST)
		return;

	spin_lock_bh(&pcidev->tm_lock);
	if (!pcidev->tm_start) {
		spin_unlock_bh(&pcidev->tm_lock);
		return;
	}
	spin_unlock_bh(&pcidev->tm_lock);

	rwnx_hw->started_jiffies = jiffies;
	rwnx_send_get_temp_req(rwnx_hw, &cfm);
	pcidev->cur_temp = cfm.temp_comp_get_cfm.degree;

	spin_lock_bh(&pcidev->tm_lock);
	if (pcidev->tm_start)
		mod_timer(&pcidev->tp_ctrl_timer, jiffies + msecs_to_jiffies(TEMP_GET_INTERVAL));
	spin_unlock_bh(&pcidev->tm_lock);
}

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 14, 0)
static void aicwf_temp_ctrl_timer(ulong data)
#else
static void aicwf_temp_ctrl_timer(struct timer_list *t)
#endif
{
#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 14, 0)
	struct aic_pci_dev *pcidev = (struct aic_pci_dev *)data;
#else
	struct aic_pci_dev *pcidev = from_timer(pcidev, t, tp_ctrl_timer);
#endif
	if (!work_pending(&pcidev->tp_ctrl_work))
		schedule_work(&pcidev->tp_ctrl_work);
}
#endif

irqreturn_t aicwf_pcie_irq_hdlr(int irq, void *dev_id)
{
    struct aic_pci_dev *pciedev = (struct aic_pci_dev *)dev_id;

    if (pciedev->rwnx_hw) {
        disable_irq_nosync(irq);
        pciedev->rwnx_hw->is_irq_disable = 1;
        tasklet_schedule(&pciedev->rwnx_hw->task);
    }

    return IRQ_HANDLED;
}

extern u8 data_cnt;
extern int rwnx_plat_bin_fw_upload_2(struct rwnx_hw *rwnx_hw, u32 fw_addr, char *filename);

static int aicwf_sw_resume(void)
{
	struct rwnx_hw *rwnx_hw = g_rwnx_plat->pcidev->rwnx_hw;
	struct rwnx_ipc_buf *buf;
	struct rwnx_ipc_buf *ipc_buf;
	int i;
	struct ipc_e2a_msg *msg;

	rwnx_hw->ipc_env->msgbuf_idx = 0;
	for (i = 0; i < IPC_MSGE2A_BUF_CNT; i++) {
		buf = rwnx_hw->ipc_env->msgbuf[i];
		if (!buf)
			break;
		msg = buf->addr;
		msg->pattern = 0;
		ipc_host_msgbuf_push(rwnx_hw->ipc_env, buf);
	}

	rwnx_hw->ipc_env->txdmadesc_idx = 0;
	rwnx_hw->ipc_env->txcfm_idx = 0;

	for (i = 0; i < IPC_RXBUF_CNT; i++) {
		ipc_buf = &rwnx_hw->rxbufs[i];
		rwnx_hw->ipc_env->shared->host_rxbuf[i].hostid = RWNX_RXBUFF_HOSTID_GET(ipc_buf);
		rwnx_hw->ipc_env->shared->host_rxbuf[i].dma_addr = ipc_buf->dma_addr;
		rwnx_hw->ipc_env->shared->host_rxbuf[i].pattern = 0x0;
	}

	data_cnt = 0;
	rwnx_hw->rxbuf_idx = 0;
	rwnx_hw->ipc_env->rxbuf_idx = 0;

	return 0;
}

static int aicwf_resume_fw_only(void)
{
    int ret;
    struct rwnx_hw *rwnx_hw = g_rwnx_plat->pcidev->rwnx_hw;

#ifdef CONFIG_USB_BT
    struct aicbt_patch_table *head = NULL;
    struct aicbt_patch_info_t patch_info = {
        .info_len = 0, .adid_addrinf = 0, .addr_adid = 0,
        .patch_addrinf = 0, .addr_patch = 0, .reset_addr = 0,
        .reset_val = 0, .adid_flag_addr = 0, .adid_flag = 0,
    };

    head = aicbt_patch_table_alloc(rwnx_hw, FW_PATCH_TABLE_NAME_8800D80_U02);
    if (!head)
        return -1;

    patch_info.addr_adid = FW_RAM_ADID_BASE_ADDR_8800D80_U02;
    patch_info.addr_patch = FW_RAM_PATCH_BASE_ADDR_8800D80_U02;
    aicbt_patch_info_unpack(&patch_info, head);
    if (!patch_info.info_len)
        return -1;

    pr_emerg("AICPM DEBUG52: uploading ADID\n");
    ret = rwnx_plat_bin_fw_upload_2(rwnx_hw, patch_info.addr_adid, FW_ADID_BASE_NAME_8800D80_U02);
    if (ret)
        return ret;

    pr_emerg("AICPM DEBUG52: uploading patch\n");
    ret = rwnx_plat_bin_fw_upload_2(rwnx_hw, patch_info.addr_patch, FW_PATCH_BASE_NAME_8800D80_U02);
    if (ret)
        return ret;

    pr_emerg("AICPM DEBUG52: loading BT patch table\n");
    ret = aicbt_patch_table_load(rwnx_hw, head);
    if (ret)
        return ret;
    mdelay(15);
#endif

    pr_emerg("AICPM DEBUG52: uploading FMAC\n");
    ret = rwnx_plat_bin_fw_upload_2(rwnx_hw, RAM_FMAC_FW_ADDR, RWNX_PCIE_FW_NAME);
    if (ret)
        return ret;

    pr_emerg("AICPM DEBUG52: patch_config\n");
    patch_config(rwnx_hw);

    pr_emerg("AICPM DEBUG79: skipping pcie_reset_firmware\n");
    pr_emerg("AICPM DEBUG79: FMAC upload + patch_config complete; firmware NOT started\n");

    return 0;
}

static int aicwf_disconnect_inform(struct rwnx_hw *rwnx_hw, struct rwnx_vif *rwnx_vif)
{
	struct net_device *dev;
#ifdef AICWF_RX_REORDER
	struct reord_ctrl_info *reord_info, *tmp;
	u8 *macaddr;
	struct aicwf_rx_priv *rx_priv;
#endif

	dhcped = 0;
	if (!rwnx_vif)
		return 0;
	dev = rwnx_vif->ndev;

	if (rwnx_vif->wdev.iftype == NL80211_IFTYPE_P2P_CLIENT)
		rwnx_hw->is_p2p_connected = 0;
	if (rwnx_vif->up) {
		cfg80211_disconnected(dev, 1, NULL, 0, true, GFP_ATOMIC);
		netif_tx_stop_all_queues(dev);
		netif_carrier_off(dev);
	}
#ifdef AICWF_RX_REORDER
	rx_priv = rwnx_hw->pcidev->rx_priv;
	if ((rwnx_vif->wdev.iftype == NL80211_IFTYPE_STATION) ||
	    (rwnx_vif->wdev.iftype == NL80211_IFTYPE_P2P_CLIENT)) {
		macaddr = rwnx_vif->ndev->dev_addr;
		spin_lock_bh(&rx_priv->stas_reord_lock);
		list_for_each_entry_safe(reord_info, tmp, &rx_priv->stas_reord_list, list) {
			if (!memcmp(reord_info->mac_addr, macaddr, 6)) {
				reord_deinit_sta(rx_priv, reord_info);
				break;
			}
		}
		spin_unlock_bh(&rx_priv->stas_reord_lock);
	}
#endif
	rwnx_txq_sta_deinit(rwnx_hw, rwnx_vif->sta.ap);
	rwnx_txq_tdls_vif_deinit(rwnx_vif);
	rwnx_vif->sta.ap->valid = false;
	rwnx_vif->sta.ap = NULL;
	rwnx_external_auth_disable(rwnx_vif);
	rwnx_chanctx_unlink(rwnx_vif);
	atomic_set(&rwnx_vif->drv_conn_state, (int)RWNX_DRV_STATUS_DISCONNECTED);
	return 0;
}

static int aicwf_pcie_suspend(struct pci_dev *pdev, pm_message_t state)
{
	int ret = 0, i = 0;
	struct rwnx_hw *rwnx_hw = g_rwnx_plat->pcidev->rwnx_hw;
	struct rwnx_vif *rwnx_vif;

	pr_emerg("AICPM S01 ENTER\n");
	list_for_each_entry(rwnx_vif, &rwnx_hw->vifs, list) {
		if (rwnx_vif->up) {
			while ((int)atomic_read(&rwnx_vif->drv_conn_state) == (int)RWNX_DRV_STATUS_DISCONNECTING) {
				msleep(100);
				if (++i >= 20) {
					aicwf_disconnect_inform(rwnx_hw, rwnx_vif);
					break;
				}
			}
		}
	}
	pr_emerg("AICPM S04 vif loop done\n");
	rwnx_hw->pci_suspending = 1;
	pr_emerg("AICPM S13 set pci_suspending\n");

	spin_lock_bh(&rwnx_hw->cb_lock);
	pr_emerg("AICPM S15 cb_lock acquired\n");
	if (rwnx_hw->scan_request) {
		struct cfg80211_scan_info info = { .aborted = true };
		cfg80211_scan_done(rwnx_hw->scan_request, &info);
		rwnx_hw->scan_request = NULL;
		scanning = 0;
	}
	spin_unlock_bh(&rwnx_hw->cb_lock);
	pr_emerg("AICPM S18 cb_lock released\n");

	pr_emerg("AICPM S19 before pci_save_state\n");
	ret = pci_save_state(pdev);
	pr_emerg("AICPM S20 pci_save_state ret=%d\n", ret);
	if (ret)
		return ret;

	pr_emerg("AICPM S21 before pci_disable_device\n");
	pci_disable_device(pdev);
	pr_emerg("AICPM S22 after pci_disable_device\n");
	pr_emerg("AICPM S23 before pci_set_power_state\n");
	ret = pci_set_power_state(pdev, pci_choose_state(pdev, state));
	pr_emerg("AICPM S24 EXIT ret=%d\n", ret);
	return ret;
}

static int aicwf_pcie_pm_suspend(struct device *dev)
{
    struct pci_dev *pdev = to_pci_dev(dev);
    pr_emerg("AICPM DEBUG52: dev_pm suspend wrapper\n");
    return aicwf_pcie_suspend(pdev, PMSG_SUSPEND);
}

static int aicwf_pcie_resume_early(struct device *dev)
{
    struct pci_dev *pdev = to_pci_dev(dev);
    int ret;

    pr_emerg("AICPM DEBUG55: resume_early ENTER\n");
    ret = pci_set_power_state(pdev, PCI_D0);
    pr_emerg("AICPM DEBUG55: after pci_set_power_state D0 ret=%d\n", ret);
    if (ret)
        return ret;

    ret = pci_enable_device(pdev);
    pr_emerg("AICPM DEBUG55: after pci_enable_device ret=%d\n", ret);
    if (ret)
        return ret;

    pr_emerg("AICPM DEBUG56: before pci_restore_state\n");
    pci_restore_state(pdev);
    pr_emerg("AICPM DEBUG56: after pci_restore_state\n");
    pr_emerg("AICPM DEBUG57: before pci_set_master\n");
    pci_set_master(pdev);
    pr_emerg("AICPM DEBUG57: after pci_set_master\n");
    pr_emerg("AICPM DEBUG60: resume_early EXIT\n");
    return 0;
}

static int aicwf_pcie_pm_resume(struct device *dev)
{
    struct aicwf_bus *bus_if = dev_get_drvdata(dev);
    struct aic_pci_dev *pcidev = bus_if->bus_priv.pci;
    int ret;

    pr_emerg("AICPM DEBUG77: resume ENTER\n");
    pr_emerg("AICPM DEBUG77: before aicwf_pcie_cfg\n");
    aicwf_pcie_cfg(pcidev);
    pr_emerg("AICPM DEBUG77: after aicwf_pcie_cfg\n");

    pr_emerg("AICPM DEBUG77: before firmware bootstrap\n");
    ret = aicwf_resume_fw_only();
    pr_emerg("AICPM DEBUG77: after firmware bootstrap ret=%d\n", ret);
    if (ret)
        return ret;

    pr_emerg("AICPM DEBUG79: ending PCI resume before WiFi firmware-dependent recovery\n");
    return 0;
}

static int aicwf_pcie_suspend_late(struct device *dev)
{
    pr_emerg("AICPM DEBUG52: suspend_late\n");
    return 0;
}

static const struct dev_pm_ops aicwf_pcie_pm_ops = {
    .suspend = aicwf_pcie_pm_suspend,
    .suspend_late = aicwf_pcie_suspend_late,
    .resume_early = aicwf_pcie_resume_early,
    .resume = aicwf_pcie_pm_resume,
};

/* Remaining PCIe probe/bus implementation is intentionally unchanged in Debug79. */

#endif
