
#include <linux/jiffies.h>
//#include <linux/timekeeping.h>
#include <linux/pci.h>
#include <linux/module.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/mutex.h>
#include <linux/rtnetlink.h>
#include <linux/netdevice.h>
#ifdef CONFIG_USB_BT
#include <linux/usb.h>
#endif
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

/* Serialize the manual reset with entry into another suspend cycle. */
static DEFINE_MUTEX(aicwf_debug85_lock);

#ifdef CONFIG_USB_BT
struct aicwf_debug88_usb_state {
    unsigned int matches;
    unsigned int rom_ready;
    unsigned int identity;
};

static int aicwf_debug88_find_usb(struct usb_device *udev, void *data)
{
    struct aicwf_debug88_usb_state *state = data;
    u16 product;

    /* Avoid waiting on unrelated USB devices during suspend cancellation. */
    if (le16_to_cpu(udev->descriptor.idVendor) != 0xa69c)
        return 0;

    usb_lock_device(udev);
    product = le16_to_cpu(udev->descriptor.idProduct);
    if (udev->state != USB_STATE_NOTATTACHED &&
        le16_to_cpu(udev->descriptor.idVendor) == 0xa69c &&
        (product == 0x8d84 || product == 0x8d85)) {
        state->matches++;
        if (product == 0x8d84 && udev->state == USB_STATE_CONFIGURED) {
            state->rom_ready++;
            state->identity = (udev->bus->busnum << 16) | udev->devnum;
        }
    }
    usb_unlock_device(udev);
    return 0;
}

static int aicwf_debug90_wifi_restore(struct aic_pci_dev *pci);

/* Saved device ownership is serialized by aicwf_debug85_lock. */
static void aicwf_debug91_forget(struct aic_pci_dev *pci)
{
    if (pci->debug91_reopen_dev) {
        dev_put(pci->debug91_reopen_dev);
        pci->debug91_reopen_dev = NULL;
    }
}

/* Caller also holds rtnl; normal ndo_open recreates the firmware interface. */
static int aicwf_debug91_reopen(struct aic_pci_dev *pci)
{
    struct net_device *ndev = pci->debug91_reopen_dev;
    int ret = 0;

    if (!ndev)
        return 0;
    if (ndev->reg_state != NETREG_REGISTERED) {
        ret = -ENODEV;
    } else if (!netif_running(ndev)) {
        pr_emerg("AICPM DEBUG91: reopening station interface\n");
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 0, 0)
        ret = dev_open(ndev, NULL);
#else
        ret = dev_open(ndev);
#endif
    }
    pr_emerg("AICPM DEBUG91: station reopen ret=%d; NetworkManager must reassociate\n", ret);
    aicwf_debug91_forget(pci);
    return ret;
}

/* Close at most one station while firmware is still reachable. */
static int aicwf_debug91_prepare_station(struct aic_pci_dev *pci)
{
    struct rwnx_hw *hw = pci->rwnx_hw;
    struct rwnx_vif *vif, *station = NULL;
    int i, ret = 0;

    if (pci->chip_id != PRODUCT_ID_AIC8800D80 ||
        pci->bar_count != 1 || testmode != 0)
        return -EOPNOTSUPP;
    rtnl_lock();
    list_for_each_entry(vif, &hw->vifs, list) {
        if (!vif->up)
            continue;
        if (vif->wdev.iftype != NL80211_IFTYPE_STATION ||
            !vif->ndev || !netif_running(vif->ndev) || station) {
            pr_emerg("AICPM DEBUG91: unsupported active VIF; suspend refused\n");
            ret = -EBUSY;
            goto out;
        }
        station = vif;
    }
    if (!station) {
        pr_emerg("AICPM DEBUG91: prepare has no up station; using Debug90 path\n");
        goto out;
    }
    if (hw->pci_suspending || hw->scan_request || hw->roc_elem ||
        pci->bus_if->state == BUS_DOWN_ST) {
        pr_emerg("AICPM DEBUG91: station busy or firmware unavailable; suspend refused\n");
        ret = -EBUSY;
        goto out;
    }
    spin_lock_bh(&hw->cmd_mgr->lock);
    if (hw->cmd_mgr->state == RWNX_CMD_MGR_STATE_CRASHED ||
        !list_empty(&hw->cmd_mgr->cmds) || hw->cmd_mgr->queue_sz)
        ret = -EBUSY;
    spin_unlock_bh(&hw->cmd_mgr->lock);
    if (ret) {
        pr_emerg("AICPM DEBUG91: command manager busy; suspend refused\n");
        goto out;
    }

    /* Stop new TX, but keep IRQ confirmations running while draining. */
    netif_tx_disable(station->ndev);
    for (i = 0; atomic_read(&hw->txdata_cnt) && i < 20; i++)
        msleep(25);
    if (atomic_read(&hw->txdata_cnt)) {
        netif_tx_wake_all_queues(station->ndev);
        pr_emerg("AICPM DEBUG91: TX drain timed out; suspend refused\n");
        ret = -EBUSY;
        goto out;
    }
    dev_hold(station->ndev);
    pci->debug91_reopen_dev = station->ndev;
    pr_emerg("AICPM DEBUG91: closing up station before PCI suspend\n");
    dev_close(station->ndev);
    spin_lock_bh(&hw->cmd_mgr->lock);
    if (hw->cmd_mgr->state == RWNX_CMD_MGR_STATE_CRASHED ||
        !list_empty(&hw->cmd_mgr->cmds) || hw->cmd_mgr->queue_sz)
        ret = -EIO;
    spin_unlock_bh(&hw->cmd_mgr->lock);
    if (station->up || hw->vif_started || atomic_read(&hw->txdata_cnt))
        ret = -EBUSY;
    pr_emerg("AICPM DEBUG91: station quiesce ret=%d\n", ret);
    if (ret) {
        /* A refused prepare must not strand an administratively down device. */
        aicwf_debug91_reopen(pci);
    }
out:
    rtnl_unlock();
    return ret;
}

static void aicwf_debug88_reset_worker(struct work_struct *work)
{
    struct aic_pci_dev *pci = container_of(to_delayed_work(work),
                                          struct aic_pci_dev,
                                          debug88_reset_work);
    struct aicwf_debug88_usb_state state = {0};
    int ret;

    /* No USB pointer is retained beyond the referenced enumeration callback. */
    usb_for_each_dev(&state, aicwf_debug88_find_usb);
    mutex_lock(&aicwf_debug85_lock);
    if (!pci->debug85_reset_ready)
        goto out;

    pci->debug88_poll_count++;
    if (state.matches > 1) {
        pr_emerg("AICPM DEBUG88: ambiguous AIC USB devices; automatic reset skipped\n");
        goto out;
    }

    if (state.matches == 1 && state.rom_ready == 1) {
        if (pci->debug88_usb_identity == state.identity)
            pci->debug88_stable_count++;
        else {
            pci->debug88_usb_identity = state.identity;
            pci->debug88_stable_count = 1;
        }
    } else {
        pci->debug88_usb_identity = 0;
        pci->debug88_stable_count = 0;
    }

    /* Two configured 8d84 observations, 250 ms apart, before one reset. */
    if (pci->debug88_stable_count >= 2) {
        pci->debug85_reset_ready = false;
        pr_emerg("AICPM DEBUG88: stable USB 8d84; automatic firmware reset ENTER\n");
        ret = pcie_reset_firmware(pci->rwnx_hw, RAM_FMAC_FW_ADDR);
        pr_emerg("AICPM DEBUG88: automatic firmware reset EXIT ret=%d\n", ret);
        if (!ret) {
            ret = aicwf_debug90_wifi_restore(pci);
            pr_emerg("AICPM DEBUG90: deferred WiFi restore EXIT ret=%d\n", ret);
        }
        goto out;
    }

    if (pci->debug88_poll_count >= 40) {
        pr_emerg("AICPM DEBUG88: USB 8d84 wait timed out; automatic reset skipped\n");
        goto out;
    }

    schedule_delayed_work(&pci->debug88_reset_work, msecs_to_jiffies(250));
    goto unlock;
out:
    if (pci->debug91_reopen_dev)
        pr_emerg("AICPM DEBUG91: recovery incomplete; station remains down\n");
    aicwf_debug91_forget(pci);
unlock:
    mutex_unlock(&aicwf_debug85_lock);
}
#endif

static ssize_t debug85_reset_store(struct device *dev,
                                  struct device_attribute *attr,
                                  const char *buf, size_t count)
{
    struct aicwf_bus *bus_if;
    struct aic_pci_dev *pci;
    int ret;

    if (!sysfs_streq(buf, "1"))
        return -EINVAL;

    mutex_lock(&aicwf_debug85_lock);
    bus_if = dev_get_drvdata(dev);
    if (!bus_if) {
        ret = -ENODEV;
        goto out;
    }
    pci = bus_if->bus_priv.pci;
    if (!pci || !pci->rwnx_hw || !pci->debug85_reset_ready) {
        ret = -EAGAIN;
        goto out;
    }
    if (pci->chip_id != PRODUCT_ID_AIC8800D80 ||
        pci->bar_count != 1 || testmode != 0) {
        ret = -EOPNOTSUPP;
        goto out;
    }

    /* One attempt per successful firmware-only resume. No uploads/recovery. */
    pci->debug85_reset_ready = false;
    pr_emerg("AICPM DEBUG85: manual post-resume firmware reset ENTER\n");
    ret = pcie_reset_firmware(pci->rwnx_hw, RAM_FMAC_FW_ADDR);
    pr_emerg("AICPM DEBUG85: manual post-resume firmware reset EXIT ret=%d\n", ret);
out:
    mutex_unlock(&aicwf_debug85_lock);
    if (ret)
        return ret;
    return count;
}
static DEVICE_ATTR_WO(debug85_reset);

void aicwf_debug85_remove_attr(struct rwnx_hw *rwnx_hw)
{
    /* Cancel outside the mutex: the worker takes aicwf_debug85_lock. */
#ifdef CONFIG_USB_BT
    cancel_delayed_work_sync(&rwnx_hw->pcidev->debug88_reset_work);
    mutex_lock(&aicwf_debug85_lock);
    aicwf_debug91_forget(rwnx_hw->pcidev);
    mutex_unlock(&aicwf_debug85_lock);
#endif
    /* Drain active sysfs stores before freeing rwnx_hw or BAR mappings. */
    device_remove_file(&rwnx_hw->pcidev->pci_dev->dev,
                       &dev_attr_debug85_reset);
}

void aicwf_debug90_quiesce(struct rwnx_hw *hw)
{
    struct aic_pci_dev *pci = hw->pcidev;

    /* Stop producers while hw, tasklets, IPC and IRQ resources are alive. */
    WRITE_ONCE(pci->debug90_stopping, true);
    WRITE_ONCE(pci->bus_if->state, BUS_DOWN_ST);
    if (pci->debug90_irq_registered)
        disable_irq(pci->pci_dev->irq);
    tasklet_kill(&hw->task);
    tasklet_kill(&hw->task_txrestart);
    if (pci->debug90_irq_registered) {
        free_irq(pci->pci_dev->irq, pci);
        pci->debug90_irq_registered = false;
    }
    if (pci->bus_if->busrx_thread) {
        complete_all(&pci->bus_if->busrx_trgg);
        kthread_stop(pci->bus_if->busrx_thread);
        pci->bus_if->busrx_thread = NULL;
    }
    rwnx_cmd_mgr_deinit(&pci->cmd_mgr);
    pci->debug90_cmd_quiesced = true;
    WRITE_ONCE(pci->rwnx_hw, NULL);
    pr_emerg("AICPM DEBUG90: teardown IRQ freed, tasklets drained, RX and command workers stopped\n");
}

#ifdef CONFIG_WS
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0)
static struct wakeup_source *pci_ws;
#endif

void rwnx_pm_stay_awake_pc(struct rwnx_hw *rwnx_hw)
{
	printk("%s\n", __func__);

	//pm_stay_awake(&(rwnx_hw->pcidev->pci_dev->dev));
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0)
	spin_lock_bh(&rwnx_hw->pcidev->ws_lock);
	if(pci_ws != NULL){
		__pm_stay_awake(pci_ws);
	}
	spin_unlock_bh(&rwnx_hw->pcidev->ws_lock);
#endif
}

void rwnx_pm_relax_pc(struct rwnx_hw *rwnx_hw)
{
	printk("%s\n", __func__);

	//pm_relax(&(rwnx_hw->pcidev->pci_dev->dev));
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0)
	spin_lock_bh(&rwnx_hw->pcidev->ws_lock);
	if(pci_ws != NULL){
		__pm_relax(pci_ws);
	}
	spin_unlock_bh(&rwnx_hw->pcidev->ws_lock);
#endif
}

static void register_ws(void)
{
	printk("%s\n", __func__);

#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0)
	pci_ws = wakeup_source_register("wifisleep");
#endif
}

static void unregister_ws(void)
{
	printk("%s\n", __func__);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0)
	wakeup_source_unregister(pci_ws);
#endif
}
#endif

#ifdef CONFIG_TEMP_CONTROL
//int interval = 30;
//module_param(interval, int, 0660);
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
		netif_tx_stop_all_queues(rwnx_vif->ndev);//netif_stop_queue(rwnx_vif->ndev);
	}
	spin_unlock_irqrestore(&pcidev->tx_flow_lock, flags);
	pcidev->net_stop = true;
	mod_timer(&pcidev->netif_timer, jiffies + msecs_to_jiffies(val));

	return;
}

void aicwf_temp_ctrl(struct aic_pci_dev *pcidev)
{
	if (pcidev->set_level) {
		if (pcidev->set_level == 1) {
			pcidev->get_level = 1;
			aicwf_netif_ctrl(pcidev, pcidev->interval_t1/*TMR_INTERVAL_1*/);
			//mdelay(1);
		} else if (pcidev->set_level == 2) {
			pcidev->get_level = 2;
			aicwf_netif_ctrl(pcidev, pcidev->interval_t2/*TMR_INTERVAL_2*/);
			//mdelay(2);
		}
		return;
	} else {
		if (pcidev->cur_temp > (pcidev->tp_thd_1 - 8)) {
			//if ((sdiodev->cur_temp > TEMP_THD_1 && sdiodev->cur_temp <= TEMP_THD_2) || (sdiodev->cur_stat == 1)) {
			if (update_state(pcidev->cur_temp, pcidev->cur_stat) == 1) {
				pcidev->get_level = 1;
				pcidev->cur_stat = 1;
				aicwf_netif_ctrl(pcidev, pcidev->interval_t1/*TMR_INTERVAL_1*/);
				//mdelay(1);
				//break;
			//} else if ((sdiodev->cur_temp > TEMP_THD_2) || (sdiodev->cur_stat == 2)) {
			} else if (update_state(pcidev->cur_temp, pcidev->cur_stat) == 2) {
				pcidev->get_level = 2;
				pcidev->cur_stat = 2;
				aicwf_netif_ctrl(pcidev, pcidev->interval_t2/*TMR_INTERVAL_2*/);
				//mdelay(2);
				//break;
			}
			return;
		}

		if (pcidev->cur_stat) {
			AICWFDBG(LOGINFO, "reset cur_stat");
			pcidev->cur_stat = 0;
			pcidev->get_level = 0;
		}

		return;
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
		netif_tx_wake_all_queues(rwnx_vif->ndev);//netif_wake_queue(rwnx_vif->ndev);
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
		struct aic_pci_dev *pcidev = (struct aic_pci_dev *) data;
#else
		struct aic_pci_dev *pcidev = from_timer(pcidev, t, netif_timer);
#endif

	if (!work_pending(&pcidev->netif_work))
		schedule_work(&pcidev->netif_work);

	return;
}

void aicwf_temp_ctrl_worker(struct work_struct *work)
{
	struct rwnx_hw *rwnx_hw;
	struct mm_set_vendor_swconfig_cfm cfm;
	struct aic_pci_dev *pcidev = container_of(work, struct aic_pci_dev, tp_ctrl_work);
	rwnx_hw = pcidev->rwnx_hw;
	//AICWFDBG(LOGINFO, "%s\n", __func__);

	if (pcidev->bus_if->state == BUS_DOWN_ST) {
		AICWFDBG(LOGERROR, "%s bus down\n", __func__);
		return;
	}

	spin_lock_bh(&pcidev->tm_lock);
	if (!pcidev->tm_start) {
		spin_unlock_bh(&pcidev->tm_lock);
		AICWFDBG(LOGERROR, "tp_timer should stop_1\n");
		return;
	}
	spin_unlock_bh(&pcidev->tm_lock);


	rwnx_hw->started_jiffies = jiffies;

	rwnx_send_get_temp_req(rwnx_hw, &cfm);
	pcidev->cur_temp = cfm.temp_comp_get_cfm.degree;

	spin_lock_bh(&pcidev->tm_lock);
	if (pcidev->tm_start) {
		mod_timer(&pcidev->tp_ctrl_timer, jiffies + msecs_to_jiffies(TEMP_GET_INTERVAL));
	} else
		AICWFDBG(LOGERROR, "tp_timer should stop_2\n");
	spin_unlock_bh(&pcidev->tm_lock);


	return;
}

#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 14, 0)
static void aicwf_temp_ctrl_timer(ulong data)
#else
static void aicwf_temp_ctrl_timer(struct timer_list *t)
#endif
{
#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 14, 0)
	struct aic_pci_dev *pcidev = (struct aic_pci_dev *) data;
#else
	struct aic_pci_dev *pcidev = from_timer(pcidev, t, tp_ctrl_timer);
#endif

	if (!work_pending(&pcidev->tp_ctrl_work))
		schedule_work(&pcidev->tp_ctrl_work);

	return;
}
#endif

irqreturn_t aicwf_pcie_irq_hdlr(int irq, void *dev_id)
{
    struct aic_pci_dev *pciedev = (struct aic_pci_dev *)dev_id;

    // pr_info_ratelimited("AICIRQ: irq=%d suspending=%d disabled=%d\n",
    //     irq,
    //     pciedev->rwnx_hw ? pciedev->rwnx_hw->pci_suspending : -1,
    //     pciedev->rwnx_hw ? pciedev->rwnx_hw->is_irq_disable : -1);

    if (!READ_ONCE(pciedev->debug90_stopping) && pciedev->rwnx_hw) {
        disable_irq_nosync(irq);
        pciedev->rwnx_hw->is_irq_disable = 1;
        tasklet_schedule(&pciedev->rwnx_hw->task);
    }

    return IRQ_HANDLED;
}

// irqreturn_t aicwf_pcie_irq_hdlr(int irq, void *dev_id)
// {
//     struct aic_pci_dev *pciedev = (struct aic_pci_dev *) dev_id;
// 
//     //printk("%s:%lx\n", __func__);
//     if(pciedev->rwnx_hw) {
//         disable_irq_nosync(irq);
//         pciedev->rwnx_hw->is_irq_disable = 1;
//         tasklet_schedule(&pciedev->rwnx_hw->task);
//     }
// 
//     return IRQ_HANDLED;
// }

extern u8 data_cnt;
extern int rwnx_plat_bin_fw_upload_2(struct rwnx_hw *rwnx_hw, u32 fw_addr, char *filename);

static int aicwf_sw_resume(void)
{
	struct rwnx_hw *rwnx_hw = g_rwnx_plat->pcidev->rwnx_hw;
	//struct rwnx_vif *rwnx_vif;
	struct rwnx_ipc_buf *buf;
	struct rwnx_ipc_buf *ipc_buf;
	int i;
	struct ipc_e2a_msg *msg;

	rwnx_hw->ipc_env->msgbuf_idx = 0; // reset msgrx idx
	for (i = 0; i < IPC_MSGE2A_BUF_CNT; i++) {
		buf = rwnx_hw->ipc_env->msgbuf[i];
		if (!buf) {
			printk("msg error!!!\n");
			break;
		}
		msg = buf->addr;
		msg->pattern = 0;
		ipc_host_msgbuf_push(rwnx_hw->ipc_env, buf);
	}

#if 0
	for (i = 0; i < IPC_TXDMA_DESC_CNT; i++) {
		struct rwnx_sw_txhdr *sw_txhdr = (struct rwnx_sw_txhdr *)rwnx_hw->ipc_env->txcfm[i];
		struct rwnx_ipc_buf *txcfm_buf;
		if (sw_txhdr != NULL) {
			txcfm_buf = &sw_txhdr->ipc_desc;
			struct sk_buff *skb_tmp = sw_txhdr->skb;

			rwnx_ipc_buf_a2e_release(rwnx_hw, txcfm_buf);
			dma_unmap_single(rwnx_hw->dev, sw_txhdr->ipc_hostdesc.dma_addr, sw_txhdr->ipc_hostdesc.size, DMA_TO_DEVICE);
#ifdef CONFIG_CACHE_GUARD
			kmem_cache_free(rwnx_hw->sw_txhdr_cache, sw_txhdr);
#else
			kfree(sw_txhdr);
#endif
			skb_pull(skb_tmp, RWNX_TX_HEADROOM);
			consume_skb(skb_tmp);
			rwnx_hw->ipc_env->txcfm[i] = NULL;
			atomic_dec(&rwnx_hw->txdata_cnt);
		}
	}
#endif
	rwnx_hw->ipc_env->txdmadesc_idx = 0; //reset tx idx
	rwnx_hw->ipc_env->txcfm_idx = 0; //reset txcfm idx

	for (i = 0; i < IPC_RXBUF_CNT; i++) {
		ipc_buf = &rwnx_hw->rxbufs[i];
		rwnx_hw->ipc_env->shared->host_rxbuf[i].hostid = RWNX_RXBUFF_HOSTID_GET(ipc_buf);
		rwnx_hw->ipc_env->shared->host_rxbuf[i].dma_addr = ipc_buf->dma_addr;
		rwnx_hw->ipc_env->shared->host_rxbuf[i].pattern = 0x0;
	}

	data_cnt = 0; // reset rx idx
	rwnx_hw->rxbuf_idx = 0;
	rwnx_hw->ipc_env->rxbuf_idx = 0;

	return 0;
}

#ifdef CONFIG_USB_BT
/* Debug90 restores a DOWN interface only. rtnl blocks interface-up throughout. */
static int aicwf_debug90_wifi_restore(struct aic_pci_dev *pci)
{
    struct rwnx_hw *hw = pci->rwnx_hw;
    struct rwnx_vif *vif;
    struct mm_set_stack_start_req stack = hw->all_restore_param.stack_start_req;
    struct mm_set_stack_start_cfm cfm = {0};
    struct mm_set_rf_calib_cfm rf_cfm = {0};
    char ccode[3] = "00";
    int ret = 0;

    pr_emerg("AICPM DEBUG90: deferred WiFi restore ENTER\n");
    rtnl_lock();
    list_for_each_entry(vif, &hw->vifs, list) {
        if (vif->up) {
            pr_emerg("AICPM DEBUG90: active VIF; bring WiFi down before suspend\n");
            ret = -EBUSY;
            goto out_rtnl;
        }
    }
    if (pci->bus_if->state == BUS_DOWN_ST || atomic_read(&hw->txdata_cnt)) {
        pr_emerg("AICPM DEBUG90: bus down or TX still pending; restore skipped\n");
        ret = -EBUSY;
        goto out_rtnl;
    }

    spin_lock_bh(&hw->cmd_mgr->lock);
    if (!list_empty(&hw->cmd_mgr->cmds) || hw->cmd_mgr->queue_sz) {
        ret = -EBUSY;
    } else if (hw->cmd_mgr->state == RWNX_CMD_MGR_STATE_CRASHED) {
        hw->cmd_mgr->state = RWNX_CMD_MGR_STATE_INITED;
    }
    spin_unlock_bh(&hw->cmd_mgr->lock);
    if (ret) {
        pr_emerg("AICPM DEBUG90: commands still pending; restore skipped\n");
        goto out_rtnl;
    }

    /* Drain bottom halves before republishing the host IPC buffers. */
    disable_irq(pci->pci_dev->irq);
    tasklet_kill(&hw->task);
    tasklet_kill(&hw->task_txrestart);
    pr_emerg("AICPM DEBUG90: before aicwf_sw_resume\n");
    ret = aicwf_sw_resume();
    pr_emerg("AICPM DEBUG90: after aicwf_sw_resume ret=%d\n", ret);
    if (ret)
        goto out_irq;
    wmb();

    /* Confirmed requests need normal IRQ/message processing. No VIF is up. */
    WRITE_ONCE(hw->pci_suspending, 0);
    enable_irq(pci->pci_dev->irq);
    if (hw->wiphy->regd)
        memcpy(ccode, hw->wiphy->regd->alpha2, 2);

    pr_emerg("AICPM DEBUG90: before stack start\n");
    ret = rwnx_send_set_stack_start_req(hw, 1, stack.efuse_valid,
                                       stack.set_vendor_info,
                                       stack.fwtrace_redir, &cfm);
    pr_emerg("AICPM DEBUG90: stack start confirmation ret=%d\n", ret);
    if (ret)
        goto out_config;
    pr_emerg("AICPM DEBUG90: before TX power level\n");
    ret = rwnx_send_txpwr_lvl_v3_req(hw);
    pr_emerg("AICPM DEBUG90: TX power level setup ret=%d\n", ret);
    if (ret)
        goto out_config;
    pr_emerg("AICPM DEBUG90: before TX power adjustment\n");
    ret = rwnx_send_txpwr_lvl_adj_req(hw);
    pr_emerg("AICPM DEBUG90: TX power adjustment setup ret=%d\n", ret);
    if (ret)
        goto out_config;
    pr_emerg("AICPM DEBUG90: before TX power offset\n");
    ret = rwnx_send_txpwr_ofst2x_req(hw);
    pr_emerg("AICPM DEBUG90: TX power offset setup ret=%d\n", ret);
    if (ret)
        goto out_config;
    pr_emerg("AICPM DEBUG90: before RF calibration\n");
    ret = rwnx_send_rf_calib_req(hw, &rf_cfm);
    pr_emerg("AICPM DEBUG90: RF calibration confirmation ret=%d\n", ret);
    if (ret)
        goto out_config;
    pr_emerg("AICPM DEBUG90: before MM_RESET\n");
    ret = rwnx_send_reset(hw);
    pr_emerg("AICPM DEBUG90: MM_RESET confirmation ret=%d\n", ret);
    if (ret)
        goto out_config;
    pr_emerg("AICPM DEBUG90: before ME_CONFIG\n");
    ret = rwnx_send_me_config_req(hw);
    pr_emerg("AICPM DEBUG90: ME_CONFIG confirmation ret=%d\n", ret);
    if (ret)
        goto out_config;
    pr_emerg("AICPM DEBUG90: before ME_CHAN_CONFIG country=%c%c\n",
             ccode[0], ccode[1]);
    ret = rwnx_send_me_chan_config_req(hw, ccode);
    pr_emerg("AICPM DEBUG90: ME_CHAN_CONFIG confirmation ret=%d\n", ret);
out_config:
    if (ret)
        WRITE_ONCE(hw->pci_suspending, 1);
    else {
        pr_emerg("AICPM DEBUG90: confirmed configuration restored; verify scan/connect\n");
        ret = aicwf_debug91_reopen(pci);
    }
    goto out_rtnl;
out_irq:
    enable_irq(pci->pci_dev->irq);
out_rtnl:
    rtnl_unlock();
    return ret;
}
#endif

// For DEBUG52
static int aicwf_resume_fw_only(void)
{
    int ret;
    struct rwnx_hw *rwnx_hw = g_rwnx_plat->pcidev->rwnx_hw;

#ifdef CONFIG_USB_BT
    struct aicbt_patch_table *head = NULL;
    struct aicbt_patch_info_t patch_info = {
        .info_len       = 0,
        .adid_addrinf   = 0,
        .addr_adid      = 0,
        .patch_addrinf  = 0,
        .addr_patch     = 0,
        .reset_addr     = 0,
        .reset_val      = 0,
        .adid_flag_addr = 0,
        .adid_flag      = 0,
    };

    head = aicbt_patch_table_alloc(
        rwnx_hw,
        FW_PATCH_TABLE_NAME_8800D80_U02);

    if (!head) {
        pr_emerg("AICPM DEBUG52: patch table alloc failed\n");
        return -1;
    }

    patch_info.addr_adid  = FW_RAM_ADID_BASE_ADDR_8800D80_U02;
    patch_info.addr_patch = FW_RAM_PATCH_BASE_ADDR_8800D80_U02;

    aicbt_patch_info_unpack(&patch_info, head);

    if (!patch_info.info_len) {
        pr_emerg("AICPM DEBUG52: patch info unpack failed\n");
        return -1;
    }

    pr_emerg("AICPM DEBUG52: uploading ADID\n");

    ret = rwnx_plat_bin_fw_upload_2(
        rwnx_hw,
        patch_info.addr_adid,
        FW_ADID_BASE_NAME_8800D80_U02);
    if (ret)
        return ret;

    pr_emerg("AICPM DEBUG52: uploading patch\n");

    ret = rwnx_plat_bin_fw_upload_2(
        rwnx_hw,
        patch_info.addr_patch,
        FW_PATCH_BASE_NAME_8800D80_U02);
    if (ret)
        return ret;

    pr_emerg("AICPM DEBUG87: loading BT extension patch count=%u\n",
             patch_info.ext_patch_nb);
    ret = aicbt_ext_patch_data_load(rwnx_hw, &patch_info);
    pr_emerg("AICPM DEBUG87: BT extension patch load ret=%d\n", ret);
    if (ret)
        return ret;

    pr_emerg("AICPM DEBUG52: loading BT patch table\n");

    ret = aicbt_patch_table_load(rwnx_hw, head);
    if (ret)
        return ret;

    mdelay(15);
#endif

    /* DEBUG86: match fresh probe's FMAC image selection. */
#ifdef CONFIG_USB_BT
    pr_emerg("AICPM DEBUG86: uploading FMAC %s\n", RWNX_PCIE_FW_BT_NAME);
    ret = rwnx_plat_bin_fw_upload_2(
        rwnx_hw,
        RAM_FMAC_FW_ADDR,
        RWNX_PCIE_FW_BT_NAME);
#else
    pr_emerg("AICPM DEBUG86: uploading FMAC %s\n", RWNX_PCIE_FW_NAME);
    ret = rwnx_plat_bin_fw_upload_2(
        rwnx_hw,
        RAM_FMAC_FW_ADDR,
        RWNX_PCIE_FW_NAME);
#endif
    if (ret)
        return ret;

    pr_emerg("AICPM DEBUG52: patch_config\n");

    patch_config(rwnx_hw);

    /*
     * DEBUG84:
     * Do not reset the shared firmware during PCI resume.
     *
     * Goal: allow the Bluetooth USB function to complete its
     * post-resume transition to the pre-operational 8d84 state.
     * We will test recovery from 8d84 manually after resume.
     */
    pr_emerg("AICPM DEBUG84: SKIPPING firmware reset during PCI resume\n");

    pr_emerg("AICPM DEBUG52: firmware bootstrap complete\n");

    return 0;
}


static int aicwf_resume_access(void)
{
	int ret = 0;
	//struct mm_add_if_cfm add_if_cfm;
	//struct mm_set_stack_start_cfm set_start_cfm;
	//struct aicbsp_feature_t feature;
	struct rwnx_hw *rwnx_hw = g_rwnx_plat->pcidev->rwnx_hw;
	struct rwnx_vif *rwnx_vif;
	struct rwnx_vif *rwnx_vif_param = NULL;
	struct rwnx_cmd *cur = NULL;
	struct rwnx_cmd *nxt = NULL;
#ifdef CONFIG_USB_BT
    struct aicbt_patch_table *head = NULL;
    struct aicbt_patch_info_t patch_info = {
        .info_len          = 0,
        .adid_addrinf      = 0,
        .addr_adid         = 0,
        .patch_addrinf     = 0,
        .addr_patch        = 0,
        .reset_addr        = 0,
        .reset_val         = 0,
        .adid_flag_addr    = 0,
        .adid_flag         = 0,
    };

    head = aicbt_patch_table_alloc(rwnx_hw, FW_PATCH_TABLE_NAME_8800D80_U02);
    if (head == NULL){
        printk("aicbt_patch_table_alloc fail\n");
        return -1;
    }

    patch_info.addr_adid = FW_RAM_ADID_BASE_ADDR_8800D80_U02;
    patch_info.addr_patch = FW_RAM_PATCH_BASE_ADDR_8800D80_U02;

    aicbt_patch_info_unpack(&patch_info, head);
    if(patch_info.info_len == 0) {
        printk("%s, aicbt_patch_info_unpack fail\n", __func__);
        return -1;
    }

    printk("addr_adid 0x%x, addr_patch 0x%x\n", patch_info.addr_adid, patch_info.addr_patch);

	if(rwnx_plat_bin_fw_upload_2(rwnx_hw, patch_info.addr_adid, FW_ADID_BASE_NAME_8800D80_U02)) {
		printk("%s load patch fail 1\n", __func__);
		return -1;
	}
	if(rwnx_plat_bin_fw_upload_2(rwnx_hw, patch_info.addr_patch, FW_PATCH_BASE_NAME_8800D80_U02)) {
		printk("%s load patch fail 2\n", __func__);
		return -1;
	}
	if (aicbt_patch_table_load(rwnx_hw, head)) {
        return -1;
    }
	mdelay(15);
#endif

	ret = rwnx_plat_bin_fw_upload_2(rwnx_hw, RAM_FMAC_FW_ADDR, RWNX_PCIE_FW_NAME);
	if (ret) {
		printk("resume fw load fail\n");
		return ret;
	}

	patch_config(rwnx_hw);
	pcie_reset_firmware(rwnx_hw, RAM_FMAC_FW_ADDR);

	aicwf_sw_resume();

//	struct rwnx_cmd *cur, *nxt;
	spin_lock_bh(&rwnx_hw->cmd_mgr->lock);
	list_for_each_entry_safe(cur, nxt, &rwnx_hw->cmd_mgr->cmds, list) {
		printk("resume_cmd_id: %d\n", cur->id);
		list_del(&cur->list);
		rwnx_hw->cmd_mgr->queue_sz--;
		if (!(cur->flags & RWNX_CMD_FLAG_NONBLOCK))
			complete(&cur->complete);
	}
	if(rwnx_hw->pcidev->cmd_mgr.state == RWNX_CMD_MGR_STATE_CRASHED) {
		rwnx_hw->pcidev->cmd_mgr.state = RWNX_CMD_MGR_STATE_INITED;
		printk("cmd state recovery\n");
	}
	spin_unlock_bh(&rwnx_hw->cmd_mgr->lock);

	list_for_each_entry(rwnx_vif, &rwnx_hw->vifs, list) {
		if (rwnx_vif->up) {
			printk("find vif_up\n");
			rwnx_vif_param = rwnx_vif;
			spin_lock_bh(&rwnx_hw->cb_lock);
			rwnx_vif->vif_index = 0;
			rwnx_hw->vif_table[0] = rwnx_vif;
			spin_unlock_bh(&rwnx_hw->cb_lock);
		}
	}

#ifdef USE_5G
	ret  = rwnx_send_resume_restore(rwnx_hw, 1, 0, CO_BIT(5), 0, rwnx_vif_param);
#else
	ret  = rwnx_send_resume_restore(rwnx_hw, 1, feature.hwinfo < 0,feature.hwinfo, 0, rwnx_vif_param);
#endif
	if (ret) {
		printk("%s restore fail\n", __func__);
		return ret;
	}

	mdelay(200);
	rwnx_hw->pci_suspending = 0;

	return ret;
}

static int aicwf_disconnect_inform(struct rwnx_hw *rwnx_hw, struct rwnx_vif *rwnx_vif) {
	struct net_device *dev;
#ifdef AICWF_RX_REORDER
	struct reord_ctrl_info *reord_info, *tmp;
	u8 *macaddr;
	struct aicwf_rx_priv *rx_priv;
#endif

	RWNX_DBG(RWNX_FN_ENTRY_STR);
	dhcped = 0;

	if(!rwnx_vif)
		return 0;
	dev = rwnx_vif->ndev;

	#ifdef CONFIG_BR_SUPPORT
		struct rwnx_vif *vif = netdev_priv(dev);
			 /* clear bridge database */
			 nat25_db_cleanup(rwnx_vif);
	#endif /* CONFIG_BR_SUPPORT */

	if (rwnx_vif->wdev.iftype == NL80211_IFTYPE_P2P_CLIENT)
		rwnx_hw->is_p2p_connected = 0;
	/* if vif is not up, rwnx_close has already been called */
	if (rwnx_vif->up) {
		cfg80211_disconnected(dev, 1, NULL, 0, true, GFP_ATOMIC);
		netif_tx_stop_all_queues(dev);
		netif_carrier_off(dev);
	}

#ifdef CONFIG_RWNX_BFMER
	/* Disable Beamformer if supported */
	rwnx_bfmer_report_del(rwnx_hw, rwnx_vif->sta.ap);
#endif //(CONFIG_RWNX_BFMER)

#ifdef AICWF_RX_REORDER
	rx_priv = rwnx_hw->pcidev->rx_priv;

	if ((rwnx_vif->wdev.iftype == NL80211_IFTYPE_STATION) || (rwnx_vif->wdev.iftype == NL80211_IFTYPE_P2P_CLIENT)) {
		macaddr = rwnx_vif->ndev->dev_addr;
		printk("deinit:macaddr:%x,%x,%x,%x,%x,%x\r\n", macaddr[0], macaddr[1], macaddr[2], \
							   macaddr[3], macaddr[4], macaddr[5]);

		spin_lock_bh(&rx_priv->stas_reord_lock);
		list_for_each_entry_safe(reord_info, tmp, &rx_priv->stas_reord_list, list) {
			macaddr = rwnx_vif->ndev->dev_addr;
			printk("reord_mac:%x,%x,%x,%x,%x,%x\r\n", reord_info->mac_addr[0], reord_info->mac_addr[1], reord_info->mac_addr[2], \
								   reord_info->mac_addr[3], reord_info->mac_addr[4], reord_info->mac_addr[5]);
			if (!memcmp(reord_info->mac_addr, macaddr, 6)) {
				reord_deinit_sta(rx_priv, reord_info);
				break;
			}
		}
		spin_unlock_bh(&rx_priv->stas_reord_lock);
	} else if ((rwnx_vif->wdev.iftype == NL80211_IFTYPE_AP) || (rwnx_vif->wdev.iftype == NL80211_IFTYPE_P2P_GO)) {
		BUG();//should be not here: del_sta function
	}
#endif

	rwnx_txq_sta_deinit(rwnx_hw, rwnx_vif->sta.ap);
	rwnx_txq_tdls_vif_deinit(rwnx_vif);
	#if 0
	rwnx_dbgfs_unregister_rc_stat(rwnx_hw, rwnx_vif->sta.ap);
	#endif
	rwnx_vif->sta.ap->valid = false;
	rwnx_vif->sta.ap = NULL;
	rwnx_external_auth_disable(rwnx_vif);
	rwnx_chanctx_unlink(rwnx_vif);

	//msleep(200);
	atomic_set(&rwnx_vif->drv_conn_state, (int)RWNX_DRV_STATUS_DISCONNECTED);
	return 0;
}

static int aicwf_pcie_init(struct aic_pci_dev *pciedev)
{
	struct pci_dev *pci_dev = pciedev->pci_dev;
	struct aic_pci_dev *adev = pciedev;
	u16 pci_cmd;
	int ret = -ENODEV;
	u8 linkctrl;
	int i = 0;

	printk("%s\n", __func__);
	/* Hotplug fixups */
	pci_read_config_word(pci_dev, PCI_COMMAND, &pci_cmd);
	pci_cmd |= PCI_COMMAND_PARITY | PCI_COMMAND_SERR;
	pci_write_config_word(pci_dev, PCI_COMMAND, pci_cmd);
	pci_write_config_byte(pci_dev, PCI_CACHE_LINE_SIZE, L1_CACHE_BYTES>>2);

	if((ret = pci_enable_device(pci_dev))) {
		dev_err(&(pci_dev->dev), "pci_enable_device failed\n");
		goto out;
	}

	pci_set_master(pci_dev);

	if((ret = pci_request_regions(pci_dev, KBUILD_MODNAME))) {
		dev_err(&(pci_dev->dev), "pci_request_regions failed\n");
		goto out_request;
	}
	
	if(pci_enable_msi(pci_dev)) {
		dev_err(&(pci_dev->dev), "pci_enable_msi failed\n");
		goto out_msi;
	}

	pciedev->bar_count = 0;
	for (i = 0; i < 6; i++) {
		if (pci_resource_start(pci_dev, i)) {
			pciedev->bar_count++;
		}
	}
	printk("bar_count:%d\n", adev->bar_count);

	switch (pciedev->chip_id) {
		case PRODUCT_ID_AIC8800D80:
			if (pciedev->bar_count == 1) {
				adev->pdev = pci_dev;
				#if 0
				adev->bar0 = pci_resource_start(adev->pdev, 0);
				adev->len0 = pci_resource_len  (adev->pdev, 0);
				adev->map0 = ioremap(adev->bar0, adev->len0);
				#else
        adev->bar0 = (u32)pci_resource_start(adev->pdev, 0);
        adev->len0 = pci_resource_len(adev->pdev, 0);
				// pci_read_config_dword (adev->pdev, 0x10, &(adev->bar0));
				// adev->len0 = pci_resource_len(adev->pdev, 0);
				if(!(adev->map0 = (u8 *)pci_ioremap_bar(adev->pdev, 0))) {
					dev_err(&(pci_dev->dev), "pci_ioremap_bar0 failed\n");
					ret = -ENODEV;
					goto out_bar0;
				}
				#endif

				pciedev->pci_bar0_vaddr = adev->map0;
				if(adev->map0 == NULL)
				{
					dev_err(&(pci_dev->dev), "pci_ioremap_bar0 failed\n");
					ret = -ENODEV;
					goto out_bar0;
				}
				LOG_INFO("bar0: %x, len = %x, map = %lx", adev->bar0, adev->len0, (unsigned long)adev->map0);
				printk("start %llx end %llx flags %lx len %llx \n", pci_resource_start(adev->pdev, 0),
																	pci_resource_end(adev->pdev, 0),
																	pci_resource_flags(adev->pdev, 0),
																	pci_resource_len(adev->pdev, 0));
			} else {
				if(!(pciedev->pci_bar0_vaddr = (u8 *)pci_ioremap_bar(pci_dev, 0))) {
					dev_err(&(pci_dev->dev), "pci_ioremap_bar0 failed\n");
					ret = -ENODEV;
					goto out_bar0;
				}

				if( !(pciedev->pci_bar1_vaddr = (u8 *)pci_ioremap_bar(pci_dev, 1))) {
					dev_err(&(pci_dev->dev), "pci_ioremap_bar1 failed\n");
					ret = -ENODEV;
					goto out_bar1;
				}

				if( !(pciedev->pci_bar2_vaddr = (u8 *)pci_ioremap_bar(pci_dev, 2))) {
					dev_err(&(pci_dev->dev), "pci_ioremap_bar2 failed\n");
					ret = -ENODEV;
					goto out_bar2;
				}
			}
			break;
		case PRODUCT_ID_AIC8800D80X2:
			adev->pdev = pci_dev;
			#if 0
			adev->bar0 = pci_resource_start(adev->pdev, 0);
			adev->len0 = pci_resource_len  (adev->pdev, 0);
			adev->map0 = ioremap(adev->bar0, adev->len0);
			#else
      adev->bar0 = (u32)pci_resource_start(adev->pdev, 0);
      adev->len0 = pci_resource_len(adev->pdev, 0);
			// pci_read_config_dword (adev->pdev, 0x10, &(adev->bar0));
			// adev->len0 = pci_resource_len(adev->pdev, 0);
			if(!(adev->map0 = (u8 *)pci_ioremap_bar(adev->pdev, 0))) {
				dev_err(&(pci_dev->dev), "pci_ioremap_bar0 failed\n");
				ret = -ENODEV;
				goto out_bar0;
			}
			#endif

			pciedev->pci_bar0_vaddr = adev->map0;
			if(adev->map0 == NULL)
			{
				dev_err(&(pci_dev->dev), "pci_ioremap_bar0 failed\n");
				ret = -ENODEV;
				goto out_bar0;
			}
			LOG_INFO("bar0: %x, len = %x, map = %lx", adev->bar0, adev->len0, (unsigned long)adev->map0);
			printk("start %llx end %llx flags %lx len %llx \n", pci_resource_start(adev->pdev, 0),
																pci_resource_end(adev->pdev, 0),
																pci_resource_flags(adev->pdev, 0),
																pci_resource_len(adev->pdev, 0));
			break;
		default:
			printk("chip id not correct\n");
			break;
	}

	ret = request_irq(pci_dev->irq, aicwf_pcie_irq_hdlr,  IRQF_SHARED, "aicwf_pci", pciedev);
	if(ret) {
		printk("request irq fail:%d\n", ret);
		goto out_irq;
	}
    pciedev->debug90_irq_registered = true;

	if(pciedev->chip_id == PRODUCT_ID_AIC8800D80) {
		//# by G: msg waitlock at L1
		pci_read_config_byte(pci_dev, pci_dev->pcie_cap + PCI_EXP_LNKCTL, &linkctrl);
		if(linkctrl & 0x02){
			linkctrl = linkctrl & ~0x02;
			pci_write_config_byte(pci_dev, pci_dev->pcie_cap + PCI_EXP_LNKCTL, linkctrl);
		}
	}

	#if 0
	unsigned long base = pci_resource_start(pci_dev, 0);
	unsigned long len = pci_resource_len(pci_dev, 0);
	unsigned long flags = pci_resource_flags(pci_dev, 0);
	printk("bar0: base: 0x%lx, len=%ld, flags=0x%lx, vaddr=%p\n", base, len, flags, pciedev->pci_bar0_vaddr);
	base = pci_resource_start(pci_dev, 2);
	len = pci_resource_len(pci_dev, 2);
	flags = pci_resource_flags(pci_dev, 2);
	printk("bar2: base: 0x%lx, len=%ld, flags=0x%lx, vaddr=%p\n", base, len, flags, pciedev->pci_bar0_vaddr);
	#endif
	printk("%s success\n", __func__);

	goto out;
out_irq:
	if(pciedev->chip_id == PRODUCT_ID_AIC8800D80) {
		if (pciedev->pci_bar2_vaddr) {
			iounmap(pciedev->pci_bar2_vaddr);
		}
	}
out_bar2:
	if(pciedev->chip_id == PRODUCT_ID_AIC8800D80) {
		if (pciedev->pci_bar1_vaddr) {
			iounmap(pciedev->pci_bar1_vaddr);
		}
	}
out_bar1:
	if(pciedev->chip_id == PRODUCT_ID_AIC8800D80) {
		if (pciedev->pci_bar0_vaddr) {
			iounmap(pciedev->pci_bar0_vaddr);
		}
	}
out_bar0:
	pci_disable_msi(pci_dev);
out_msi:
	pci_release_regions(pci_dev);
out_request:
	pci_disable_device(pci_dev);

out:
	return ret;
}

static void aicwf_pcie_txmsg_db(struct aic_pci_dev *pciedev)
{
	if (pciedev->chip_id == PRODUCT_ID_AIC8800D80) {
		if (pciedev->bar_count == 1) {
			writel(1, pciedev->emb_tpci + 0x0ec);
		} else {
			volatile unsigned int *dst_mail = (volatile unsigned int *)(pciedev->pci_bar2_vaddr + 0x800ec);
			dst_mail[0] = 0x1;
		}
	} else {
		writel(1, pciedev->emb_tpci + 0x0ec);
	}
}

static void aicwf_pcie_txdata_db(struct aic_pci_dev *pciedev)
{
	if (pciedev->chip_id == PRODUCT_ID_AIC8800D80) {
		if (pciedev->bar_count == 1) {
			writel(2, pciedev->emb_tpci + 0x0ec);
		} else {
			volatile unsigned int *dst_mail = (volatile unsigned int *)(pciedev->pci_bar2_vaddr + 0x800ec);
			dst_mail[0] = 0x2;
		}
	} else {
		writel(2, pciedev->emb_tpci + 0x0ec);
	}
}

static int aicwf_pcie_probe(struct pci_dev *pci_dev, const struct pci_device_id *pci_id)
{
	int ret = -ENODEV;
	struct aicwf_bus *bus_if = NULL;
	struct aic_pci_dev *pciedev = NULL;

	printk("%s\n", __func__);

	bus_if = kzalloc(sizeof(struct aicwf_bus), GFP_KERNEL);
	if (!bus_if) {
	 printk("alloc bus fail\n");
	 return -ENOMEM;
	}

	pciedev = kzalloc(sizeof(struct aic_pci_dev), GFP_KERNEL);
	if (!pciedev) {
	 printk("alloc pciedev fail\n");
	 kfree(bus_if);
	 return -ENOMEM;
	}

#ifdef CONFIG_USB_BT
    INIT_DELAYED_WORK(&pciedev->debug88_reset_work, aicwf_debug88_reset_worker);
#endif

	printk("pci_dev vendor:%04x device:%04x subvendor:%04x subdevice:%04x\n", pci_dev->vendor, pci_dev->device, pci_dev->subsystem_vendor, pci_dev->subsystem_device);

	if(pci_id->device == AIC8800D80_PCI_DEVICE_ID)
		pciedev->chip_id = PRODUCT_ID_AIC8800D80;
	if(pci_id->device == AIC8800D80X2_PCI_DEVICE_ID)
		pciedev->chip_id = PRODUCT_ID_AIC8800D80X2;
	pciedev->bus_if = bus_if;
	bus_if->bus_priv.pci = pciedev;
	dev_set_drvdata(&pci_dev->dev, bus_if);
  pciedev->pci_dev = pci_dev;

	/*
	 * The AIC DMA descriptor stores source and destination addresses
	 * in 32-bit fields, so both streaming and coherent DMA mappings
	 * must remain within the 32-bit DMA address space.
	 */
  ret = dma_set_mask_and_coherent(&pci_dev->dev, DMA_BIT_MASK(32));
  // if (ret) {
  //   dev_err(&pci_dev->dev,
  //     "32-bit DMA addressing is not available\n");
  //   kfree(pciedev);
  //   kfree(bus_if);
  //   return ret;
  // }
  if (ret) {
    dev_err(&pci_dev->dev,
        "32-bit DMA addressing is not available\n");
    dev_set_drvdata(&pci_dev->dev, NULL);
    kfree(pciedev);
    kfree(bus_if);
    return ret;
  }

#ifdef CONFIG_WS
	register_ws();
#endif

	ret = aicwf_pcie_init(pciedev);

//   pciedev->pci_dev = pci_dev;
// 
// #ifdef CONFIG_WS
// 	register_ws();
// #endif
// 
//   ret = aicwf_pcie_init(pciedev);
	if(ret) {
		printk("%s: pci init fail\n", __func__);
		return ret;
	}

	// if(pciedev->chip_id == PRODUCT_ID_AIC8800D80X2 || pciedev->bar_count == 1) {
	// 	ret = aicwf_pcie_setst(pciedev);
	// 	if(ret) {
	// 		printk("%s: pci set&tst fail\n", __func__);
	// 		return ret;
	// 	}
	// }

  if(pciedev->chip_id == PRODUCT_ID_AIC8800D80X2 || pciedev->bar_count == 1) {
      ret = aicwf_pcie_setst(pciedev);
      if(ret) {
          printk("%s: pci set&tst fail\n", __func__);
  
          /*
           * aicwf_pcie_init() has already enabled the PCI device,
           * requested its regions, enabled MSI, mapped BARs and
           * requested the IRQ. Undo those resources before failing
           * probe.
           */
          free_irq(pci_dev->irq, pciedev);
          pciedev->debug90_irq_registered = false;
  
          if (pciedev->pci_bar0_vaddr) {
              iounmap(pciedev->pci_bar0_vaddr);
              pciedev->pci_bar0_vaddr = NULL;
              pciedev->map0 = NULL;
          }
  
          if (pciedev->chip_id == PRODUCT_ID_AIC8800D80) {
              if (pciedev->pci_bar1_vaddr) {
                  iounmap(pciedev->pci_bar1_vaddr);
                  pciedev->pci_bar1_vaddr = NULL;
              }
  
              if (pciedev->pci_bar2_vaddr) {
                  iounmap(pciedev->pci_bar2_vaddr);
                  pciedev->pci_bar2_vaddr = NULL;
              }
          }
  
          pci_clear_master(pci_dev);
          pci_disable_msi(pci_dev);
          pci_release_regions(pci_dev);
          pci_disable_device(pci_dev);
  
          dev_set_drvdata(&pci_dev->dev, NULL);
          kfree(pciedev);
          kfree(bus_if);
  
          return ret;
      }
  }

	aicwf_pcie_bus_init(pciedev);

	ret = aicwf_pcie_platform_init(pciedev);

	if(!ret)
		aicwf_hostif_ready();

    if (!ret) {
        int attr_ret = device_create_file(&pci_dev->dev,
                                          &dev_attr_debug85_reset);
        if (attr_ret)
            dev_warn(&pci_dev->dev, "DEBUG85: reset attribute unavailable: %d\n",
                     attr_ret);
    }

	return ret;
}

static void aicwf_pcie_remove(struct pci_dev *pci_dev)
{
  struct aicwf_bus *bus_if = dev_get_drvdata(&pci_dev->dev);
	struct aic_pci_dev *pci = bus_if->bus_priv.pci;

	printk("%s\n", __func__);

  bus_if->state = BUS_DOWN_ST;
#ifdef CONFIG_USB_BT
    cancel_delayed_work_sync(&pci->debug88_reset_work);
    mutex_lock(&aicwf_debug85_lock);
    aicwf_debug91_forget(pci);
    mutex_unlock(&aicwf_debug85_lock);
#endif
    device_remove_file(&pci_dev->dev, &dev_attr_debug85_reset);
  if (!pci->debug90_cmd_quiesced)
      rwnx_cmd_mgr_deinit(&pci->cmd_mgr);

#if (defined(CONFIG_NO_FIRMWARE_RELOAD) || defined(CONFIG_LOWPOWER))
  if(testmode == 1)
    writel(0, pci->pci_bar1_vaddr + 0x500010);
#endif
#ifdef CONFIG_LOWPOWER
    struct ipc_shared_env_tag *shared = (struct ipc_shared_env_tag *)(pci->pci_bar0_vaddr + 0x1DC000);
    *(volatile uint32_t *)&shared->fw_init_done = 0;
    //writel(4, pci->emb_tpci + 0x0ec); //generate an empty int
    volatile unsigned int *dst_mail = (volatile unsigned int *)(pci->pci_bar2_vaddr + 0x800ec);
    dst_mail[0] = 0x4;  //generate an empty int
#endif


#ifdef CONFIG_WS
	unregister_ws();
#endif
    if (pci->debug90_irq_registered) {
        free_irq(pci_dev->irq, pci);
        pci->debug90_irq_registered = false;
    }
	pci_disable_device(pci_dev);
	if (pci->pci_bar0_vaddr) {
		iounmap(pci->pci_bar0_vaddr);
	}
	if(pci->chip_id == PRODUCT_ID_AIC8800D80) {
		if (pci->pci_bar1_vaddr) {
			iounmap(pci->pci_bar1_vaddr);
		}
		if (pci->pci_bar2_vaddr) {
			iounmap(pci->pci_bar2_vaddr);
		}
	}
	pci_release_regions(pci_dev);
	pci_clear_master(pci_dev);
	pci_disable_msi(pci_dev);

#ifdef AICWF_PCIE_SUPPORT
	if (pci->bus_if->busrx_thread) {
		complete_all(&pci->bus_if->busrx_trgg);
		kthread_stop(pci->bus_if->busrx_thread);
		pci->bus_if->busrx_thread = NULL;
	}
#endif

	kfree(bus_if);
	if(g_rwnx_plat)
		kfree(g_rwnx_plat);
	kfree(pci);
}

// static int aicwf_pcie_suspend(struct pci_dev *pdev, pm_message_t state)
// {
// 	int ret = 0, i = 0;
// 	//g_rwnx_plat->pcidev->rwnx_hw->pci_suspending = 1;
// 	struct rwnx_hw *rwnx_hw = g_rwnx_plat->pcidev->rwnx_hw;
// 	struct rwnx_vif *rwnx_vif;
// 
// 	printk("%s\n", __func__);
// 	list_for_each_entry(rwnx_vif, &rwnx_hw->vifs, list) {
// 		if (rwnx_vif->up) {
// 			while ((int)atomic_read(&rwnx_vif->drv_conn_state) == (int)RWNX_DRV_STATUS_DISCONNECTING) {
// 				printk("suspend waiting disc\n");
// 				msleep(100);
// 				i += 1;
// 				if (i >= 20) {
// 					aicwf_disconnect_inform(rwnx_hw, rwnx_vif);
// 					break;
// 				}
// 			}
// 		}
// 	}
// 
// #ifdef CONFIG_TEMP_CONTROL
// 		del_timer_sync(&rwnx_hw->pcidev->tp_ctrl_timer);
// 		cancel_work_sync(&rwnx_hw->pcidev->tp_ctrl_work);
// 	
// 		mod_timer(&rwnx_hw->pcidev->tp_ctrl_timer, jiffies + msecs_to_jiffies(TEMP_GET_INTERVAL));
// 	
// 		del_timer_sync(&rwnx_hw->pcidev->netif_timer);
// 		cancel_work_sync(&rwnx_hw->pcidev->netif_work);
// #endif
// 
// 	g_rwnx_plat->pcidev->rwnx_hw->pci_suspending = 1;
// 
// 	spin_lock_bh(&rwnx_hw->cb_lock);
// 	if (rwnx_hw->scan_request) {// && rwnx_hw->scan_request->wdev == &rwnx_vif->wdev) {
// //		printk("suspend scan_done\n");
// #if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 8, 0)
// 		struct cfg80211_scan_info info =
// 		{
// 			.aborted = true,
// 		};
// 		cfg80211_scan_done (rwnx_hw->scan_request, &info);
// #else
// 		cfg80211_scan_done (rwnx_hw->scan_request, true);
// #endif
// 		printk("suspend scan_done\n");
// 		rwnx_hw->scan_request = NULL;
// 		scanning = 0;
// 	}
// 	spin_unlock_bh(&rwnx_hw->cb_lock);
// 
// 	ret = pci_save_state(pdev);
// 	if (ret) {
// 		printk("failed on pci_save_state %d\n", ret);
// 		return ret;
// 	}
// 
// 	pci_disable_device(pdev);
// 	ret = pci_set_power_state(pdev, pci_choose_state(pdev, state));
// 	if (ret)
// 		printk("failed on pci_set_power_state %d\n", ret);
// 
// 	return ret;
// }

// static int aicwf_pcie_suspend(struct pci_dev *pdev, pm_message_t state)
// {
// 	pr_emerg("AICPM TEST: suspend callback entered, doing nothing\n");
// 	return 0;
// }

static int aicwf_pcie_suspend(struct pci_dev *pdev, pm_message_t state)
{
	int ret = 0, i = 0;
	struct rwnx_hw *rwnx_hw = g_rwnx_plat->pcidev->rwnx_hw;
	struct rwnx_vif *rwnx_vif;

	pr_emerg("AICPM S01 ENTER\n");

	list_for_each_entry(rwnx_vif, &rwnx_hw->vifs, list) {
		if (rwnx_vif->up) {
			while ((int)atomic_read(&rwnx_vif->drv_conn_state) ==
			       (int)RWNX_DRV_STATUS_DISCONNECTING) {
				pr_emerg("AICPM S02 waiting disconnect\n");
				msleep(100);
				i++;
				if (i >= 20) {
					pr_emerg("AICPM S03 force disconnect inform\n");
					aicwf_disconnect_inform(rwnx_hw, rwnx_vif);
					break;
				}
			}
		}
	}

	pr_emerg("AICPM S04 vif loop done\n");

#ifdef CONFIG_TEMP_CONTROL
	pr_emerg("AICPM S05 before del tp timer\n");
	del_timer_sync(&rwnx_hw->pcidev->tp_ctrl_timer);
	pr_emerg("AICPM S06 after del tp timer\n");

	pr_emerg("AICPM S07 before cancel tp work\n");
	cancel_work_sync(&rwnx_hw->pcidev->tp_ctrl_work);
	pr_emerg("AICPM S08 after cancel tp work\n");

	/*
	 * DO NOT restart tp_ctrl_timer here.
	 * The original driver did this during suspend:
	 *
	 * mod_timer(&rwnx_hw->pcidev->tp_ctrl_timer, ...);
	 *
	 * Leave it stopped until resume.
	 */

	pr_emerg("AICPM S09 before del netif timer\n");
	del_timer_sync(&rwnx_hw->pcidev->netif_timer);
	pr_emerg("AICPM S10 after del netif timer\n");

	pr_emerg("AICPM S11 before cancel netif work\n");
	cancel_work_sync(&rwnx_hw->pcidev->netif_work);
	pr_emerg("AICPM S12 after cancel netif work\n");
#endif

	pr_emerg("AICPM S13 set pci_suspending\n");
	rwnx_hw->pci_suspending = 1;

	pr_emerg("AICPM S14 before cb_lock\n");
	spin_lock_bh(&rwnx_hw->cb_lock);
	pr_emerg("AICPM S15 cb_lock acquired\n");

	if (rwnx_hw->scan_request) {
		struct cfg80211_scan_info info = {
			.aborted = true,
		};

		pr_emerg("AICPM S16 before cfg80211_scan_done\n");
		cfg80211_scan_done(rwnx_hw->scan_request, &info);
		pr_emerg("AICPM S17 after cfg80211_scan_done\n");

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

static int aicwf_pcie_pm_prepare(struct device *dev)
{
    struct aicwf_bus *bus_if = dev_get_drvdata(dev);
    int ret = 0;

#ifdef CONFIG_USB_BT
    cancel_delayed_work_sync(&bus_if->bus_priv.pci->debug88_reset_work);
#endif
    mutex_lock(&aicwf_debug85_lock);
    bus_if->bus_priv.pci->debug85_reset_ready = false;
    bus_if->bus_priv.pci->debug85_fw_ready = false;
#ifdef CONFIG_USB_BT
    aicwf_debug91_forget(bus_if->bus_priv.pci);
    ret = aicwf_debug91_prepare_station(bus_if->bus_priv.pci);
#endif
    mutex_unlock(&aicwf_debug85_lock);
    return ret;
}

static void aicwf_pcie_pm_complete(struct device *dev)
{
    struct aicwf_bus *bus_if = dev_get_drvdata(dev);
#ifdef CONFIG_USB_BT
    struct aic_pci_dev *pci = bus_if->bus_priv.pci;
#endif

    mutex_lock(&aicwf_debug85_lock);
    bus_if->bus_priv.pci->debug85_reset_ready =
        bus_if->bus_priv.pci->debug85_fw_ready;
    if (bus_if->bus_priv.pci->debug85_reset_ready) {
        pr_emerg("AICPM DEBUG85: manual reset armed; wait for USB 8d84 before triggering\n");
#ifdef CONFIG_USB_BT
        if (pci->chip_id == PRODUCT_ID_AIC8800D80 &&
            pci->bar_count == 1 && testmode == 0) {
            pci->debug88_poll_count = 0;
            pci->debug88_stable_count = 0;
            pci->debug88_usb_identity = 0;
            pr_emerg("AICPM DEBUG88: automatic recovery queued; waiting for USB 8d84\n");
            schedule_delayed_work(&pci->debug88_reset_work,
                                  msecs_to_jiffies(250));
        }
#endif
    }
#ifdef CONFIG_USB_BT
    else if (pci->debug91_reopen_dev) {
        /* Abort before PCI suspend: the original firmware is still running. */
        if (!pci->rwnx_hw->pci_suspending) {
            rtnl_lock();
            aicwf_debug91_reopen(pci);
            rtnl_unlock();
        } else {
            pr_emerg("AICPM DEBUG91: firmware recovery failed; station left down\n");
            aicwf_debug91_forget(pci);
        }
    }
#endif
    mutex_unlock(&aicwf_debug85_lock);
}

static int aicwf_pcie_pm_suspend(struct device *dev)
{
    struct pci_dev *pdev = to_pci_dev(dev);

    pr_emerg("AICPM DEBUG52: dev_pm suspend wrapper\n");

    return aicwf_pcie_suspend(pdev, PMSG_SUSPEND);
}
 
// static int aicwf_pcie_resume(struct pci_dev *pdev)
// {
// 	struct rwnx_hw *rwnx_hw = g_rwnx_plat->pcidev->rwnx_hw;
// 	bool fw_started;
// 	int ret = 0;
// 
// 	printk("%s enter: %d\n", __func__, atomic_read(&rwnx_hw->txdata_cnt));
// 
// 	ret = pci_set_power_state(pdev, PCI_D0);
// 	if (ret) {
// 		printk("failed on pci_set_power_state %d\n", ret);
// 		return ret;
// 	}
// 
// 	ret = pci_enable_device(pdev);
// 	if (ret) {
// 		printk("failed on pci_enable_device %d\n", ret);
// 		return ret;
// 	}
// 
// #if (LINUX_VERSION_CODE > KERNEL_VERSION(2, 6, 37))
// 	pci_restore_state(pdev);
// #else
// 	ret = pci_restore_state(pdev);
// 	if (ret) {
// 		printk("failed on pci_restore_state %d\n", ret);
// 		return ret;
// 	}
// #endif
//   pci_set_master(pdev);
// 
// 	fw_started = *(volatile u32 *) (g_rwnx_plat->pcidev->pci_bar0_vaddr + 0x120000) == 0x1a2000;
// 
// 	if(!fw_started) {
// 		ret = aicwf_resume_access();
// 		if (ret) {
// 			printk("resume access fail %d\n", ret);
// 			return ret;
// 		}
// 	} else {
// 		printk("resume skip reload\n");
// 
// 		g_rwnx_plat->pcidev->rwnx_hw->pci_suspending = 0;
// 
// #ifdef CONFIG_TEMP_CONTROL
// 		mod_timer(&g_rwnx_plat->pcidev->tp_ctrl_timer, jiffies + msecs_to_jiffies(TEMP_GET_INTERVAL));
// #endif
// 
// 		return ret;
// 	}
// 	printk("%s end\n", __func__);
// 
// 	return ret;
// }

// No-op testing
// static int aicwf_pcie_resume(struct pci_dev *pdev)
// {
//     pr_emerg("AICPM DEBUG38: resume callback entered, doing nothing\n");
//     return 0;
// }

// Progressively step 1
// static int aicwf_pcie_resume(struct pci_dev *pdev)
// {
//     int ret;
// 
//     pr_emerg("AICPM DEBUG39: resume enter\n");
// 
//     ret = pci_set_power_state(pdev, PCI_D0);
//     if (ret) {
//         pr_emerg("AICPM DEBUG39: pci_set_power_state failed: %d\n", ret);
//         return ret;
//     }
// 
//     ret = pci_enable_device(pdev);
//     if (ret) {
//         pr_emerg("AICPM DEBUG39: pci_enable_device failed: %d\n", ret);
//         return ret;
//     }
// 
//     pci_restore_state(pdev);
// 
//     /* Patch #10 */
//     pci_set_master(pdev);
// 
//     pr_emerg("AICPM DEBUG39: PCI restore complete, skipping firmware resume\n");
// 
//     return 0;
// }

// Progressively step 2
// static int aicwf_pcie_resume(struct pci_dev *pdev)
// {
//     bool fw_started;
//     int ret;
// 
//     pr_emerg("AICPM DEBUG40: resume enter\n");
// 
//     ret = pci_set_power_state(pdev, PCI_D0);
//     if (ret) {
//         pr_emerg("AICPM DEBUG40: pci_set_power_state failed: %d\n", ret);
//         return ret;
//     }
// 
//     ret = pci_enable_device(pdev);
//     if (ret) {
//         pr_emerg("AICPM DEBUG40: pci_enable_device failed: %d\n", ret);
//         return ret;
//     }
// 
//     pci_restore_state(pdev);
//     pci_set_master(pdev);
// 
//     pr_emerg("AICPM DEBUG40: before BAR0 firmware-state read\n");
// 
//     fw_started =
//         *(volatile u32 *)
//         (g_rwnx_plat->pcidev->pci_bar0_vaddr + 0x120000)
//         == 0x1a2000;
// 
//     pr_emerg("AICPM DEBUG40: BAR0 read complete, fw_started=%d\n",
//              fw_started);
// 
//     pr_emerg("AICPM DEBUG40: skipping firmware resume\n");
// 
//     return 0;
// }

// Progressively step 3
// static int aicwf_pcie_resume(struct pci_dev *pdev)
// {
//     u32 r900 = 0, r904 = 0, r908 = 0;
//     u32 r90c = 0, r910 = 0, r914 = 0;
//     u32 r918 = 0, r91c = 0;
//     int ret;
// 
//     pr_emerg("AICPM DEBUG41: resume enter\n");
// 
//     ret = pci_set_power_state(pdev, PCI_D0);
//     if (ret) {
//         pr_emerg("AICPM DEBUG41: pci_set_power_state failed: %d\n", ret);
//         return ret;
//     }
// 
//     ret = pci_enable_device(pdev);
//     if (ret) {
//         pr_emerg("AICPM DEBUG41: pci_enable_device failed: %d\n", ret);
//         return ret;
//     }
// 
//     pci_restore_state(pdev);
//     pci_set_master(pdev);
// 
//     pr_emerg("AICPM DEBUG41: PCI restore complete\n");
// 
//     pci_read_config_dword(pdev, 0x900, &r900);
//     pci_read_config_dword(pdev, 0x904, &r904);
//     pci_read_config_dword(pdev, 0x908, &r908);
//     pci_read_config_dword(pdev, 0x90c, &r90c);
//     pci_read_config_dword(pdev, 0x910, &r910);
//     pci_read_config_dword(pdev, 0x914, &r914);
//     pci_read_config_dword(pdev, 0x918, &r918);
//     pci_read_config_dword(pdev, 0x91c, &r91c);
// 
//     pr_emerg("AICPM DEBUG41: cfg 900=%08x 904=%08x 908=%08x\n",
//              r900, r904, r908);
//     pr_emerg("AICPM DEBUG41: cfg 90c=%08x 910=%08x 914=%08x\n",
//              r90c, r910, r914);
//     pr_emerg("AICPM DEBUG41: cfg 918=%08x 91c=%08x\n",
//              r918, r91c);
// 
//     pr_emerg("AICPM DEBUG41: resume exit -- NO BAR MMIO\n");
// 
//     return 0;
// }

// Progressively step 4
// static int aicwf_pcie_resume(struct pci_dev *pdev)
// {
//     struct aic_pci_dev *pcidev = g_rwnx_plat->pcidev;
//     u32 val;
//     int ret;
// 
//     pr_emerg("AICPM DEBUG42: resume enter\n");
// 
//     ret = pci_set_power_state(pdev, PCI_D0);
//     if (ret) {
//         pr_emerg("AICPM DEBUG42: pci_set_power_state failed: %d\n", ret);
//         return ret;
//     }
// 
//     ret = pci_enable_device(pdev);
//     if (ret) {
//         pr_emerg("AICPM DEBUG42: pci_enable_device failed: %d\n", ret);
//         return ret;
//     }
// 
//     pci_restore_state(pdev);
//     pci_set_master(pdev);
// 
//     pr_emerg("AICPM DEBUG42: before valid SHRM MMIO read\n");
// 
//     val = readl(pcidev->emb_shrm);
// 
//     pr_emerg("AICPM DEBUG42: SHRM[0]=%08x\n", val);
//     pr_emerg("AICPM DEBUG42: resume exit\n");
// 
//     return 0;
// }

// Progressively step 5
// static int aicwf_pcie_resume(struct pci_dev *pdev)
// {
//     int ret;
// 
//     pr_emerg("AICPM DEBUG43: resume enter\n");
// 
//     ret = pci_set_power_state(pdev, PCI_D0);
//     if (ret) {
//         pr_emerg("AICPM DEBUG43: pci_set_power_state failed: %d\n", ret);
//         return ret;
//     }
// 
//     ret = pci_enable_device(pdev);
//     if (ret) {
//         pr_emerg("AICPM DEBUG43: pci_enable_device failed: %d\n", ret);
//         return ret;
//     }
// 
//     pci_restore_state(pdev);
//     pci_set_master(pdev);
// 
//     pr_emerg("AICPM DEBUG43: before aicwf_resume_access\n");
// 
//     ret = aicwf_resume_access();
// 
//     pr_emerg("AICPM DEBUG43: after aicwf_resume_access ret=%d\n", ret);
// 
//     if (ret)
//         return ret;
// 
//     pr_emerg("AICPM DEBUG43: resume exit\n");
//     return 0;
// }

// Progressively step 6
// static int aicwf_pcie_resume(struct pci_dev *pdev)
// {
//     struct rwnx_hw *rwnx_hw = g_rwnx_plat->pcidev->rwnx_hw;
//     int ret;
// 
//     pr_emerg("AICPM DEBUG44: resume enter\n");
// 
//     ret = pci_set_power_state(pdev, PCI_D0);
//     if (ret) {
//         pr_emerg("AICPM DEBUG44: pci_set_power_state failed: %d\n", ret);
//         return ret;
//     }
// 
//     ret = pci_enable_device(pdev);
//     if (ret) {
//         pr_emerg("AICPM DEBUG44: pci_enable_device failed: %d\n", ret);
//         return ret;
//     }
// 
//     pci_restore_state(pdev);
//     pci_set_master(pdev);
// 
//     pr_emerg("AICPM DEBUG44: PCI restore complete\n");
// 
//     /*
//      * Do NOT:
//      *   - read BAR0 + 0x120000
//      *   - call aicwf_resume_access()
//      *
//      * Assume firmware survived this pm_test=devices cycle.
//      */
//     rwnx_hw->pci_suspending = 0;
// 
//     pr_emerg("AICPM DEBUG44: pci_suspending cleared\n");
//     pr_emerg("AICPM DEBUG44: resume exit\n");
// 
//     return 0;
// }

// Progressively step 7
// static int aicwf_pcie_resume(struct pci_dev *pdev)
// {
//     struct aic_pci_dev *pcidev = g_rwnx_plat->pcidev;
//     struct rwnx_hw *rwnx_hw = pcidev->rwnx_hw;
//     u32 hdma_bc;
//     u32 mbox_20c;
//     u32 mbox_214;
//     u32 mbox_29c;
//     u32 sctl_040;
//     u32 shrm_000;
//     u32 shrm_7f0;
//     int ret;
// 
//     pr_emerg("AICPM DEBUG46: resume enter\n");
// 
//     ret = pci_set_power_state(pdev, PCI_D0);
//     if (ret) {
//         pr_emerg("AICPM DEBUG46: pci_set_power_state failed: %d\n", ret);
//         return ret;
//     }
// 
//     ret = pci_enable_device(pdev);
//     if (ret) {
//         pr_emerg("AICPM DEBUG46: pci_enable_device failed: %d\n", ret);
//         return ret;
//     }
// 
//     pci_restore_state(pdev);
//     pci_set_master(pdev);
// 
//     pr_emerg("AICPM DEBUG46: PCI restore complete\n");
// 
//     /*
//      * READ ONLY.
//      *
//      * All addresses below are inside the driver's existing translated
//      * BAR0 windows. Do not access BAR0 + 0x120000.
//      */
//     hdma_bc  = readl(pcidev->emb_hdma + 0x0bc);
//     mbox_20c = readl(pcidev->emb_mbox + 0x20c);
//     mbox_214 = readl(pcidev->emb_mbox + 0x214);
//     mbox_29c = readl(pcidev->emb_mbox + 0x29c);
//     sctl_040 = readl(pcidev->emb_sctl + 0x040);
//     shrm_000 = readl(pcidev->emb_shrm + 0x000);
//     shrm_7f0 = readl(pcidev->emb_shrm + 0x7f0);
// 
//     pr_emerg("AICPM DEBUG46: HDMA+0x0bc=%08x\n", hdma_bc);
//     pr_emerg("AICPM DEBUG46: MBOX+0x20c=%08x\n", mbox_20c);
//     pr_emerg("AICPM DEBUG46: MBOX+0x214=%08x\n", mbox_214);
//     pr_emerg("AICPM DEBUG46: MBOX+0x29c=%08x\n", mbox_29c);
//     pr_emerg("AICPM DEBUG46: SCTL+0x040=%08x\n", sctl_040);
//     pr_emerg("AICPM DEBUG46: SHRM+0x000=%08x\n", shrm_000);
//     pr_emerg("AICPM DEBUG46: SHRM+0x7f0=%08x\n", shrm_7f0);
// 
//     /*
//      * Still do NOT reload firmware.
//      * Preserve Debug44 behavior.
//      */
//     rwnx_hw->pci_suspending = 0;
// 
//     pr_emerg("AICPM DEBUG46: resume exit -- NO FW RELOAD\n");
// 
//     return 0;
// }

// Progressively step 8
// static int aicwf_pcie_resume(struct pci_dev *pdev)
// {
//     struct aic_pci_dev *pcidev = g_rwnx_plat->pcidev;
//     struct rwnx_hw *rwnx_hw = pcidev->rwnx_hw;
//     u32 probe;
//     int ret;
// 
//     pr_emerg("AICPM DEBUG47: resume enter\n");
// 
//     ret = pci_set_power_state(pdev, PCI_D0);
//     if (ret) {
//         pr_emerg("AICPM DEBUG47: pci_set_power_state failed: %d\n", ret);
//         return ret;
//     }
// 
//     ret = pci_enable_device(pdev);
//     if (ret) {
//         pr_emerg("AICPM DEBUG47: pci_enable_device failed: %d\n", ret);
//         return ret;
//     }
// 
//     pci_restore_state(pdev);
//     pci_set_master(pdev);
// 
//     /*
//      * D80 has only one 64 KiB BAR.
//      *
//      * Do NOT use:
//      *
//      *     pci_bar0_vaddr + RAM_FMAC_FW_ADDR
//      *
//      * RAM_FMAC_FW_ADDR (0x00120000) is an embedded address, not a
//      * BAR offset on the one-BAR D80.
//      *
//      * Probe a register through an existing translated BAR window.
//      * Debug46 showed:
//      *
//      *   firmware alive: MBOX+0x20c = 0000003f
//      *   firmware lost : MBOX+0x20c = ffffffff
//      */
//     probe = readl(pcidev->emb_mbox + 0x20c);
// 
//     pr_emerg("AICPM DEBUG47: firmware probe=%08x\n", probe);
// 
//     // Debug 47
//     // if (probe == 0xffffffff) {
//     //     pr_emerg("AICPM DEBUG47: firmware inaccessible, reloading\n");
// 
//     //     ret = aicwf_resume_access();
// 
//     //     pr_emerg("AICPM DEBUG47: firmware reload returned %d\n", ret);
// 
//     //     if (ret)
//     //         return ret;
// 
//     //     pr_emerg("AICPM DEBUG47: resume exit -- FW RELOADED\n");
//     //     return 0;
//     // }
// 
//     // Debug 48
//     if (probe == 0xffffffff) {
//         u32 probe_after_cfg;
//     
//         pr_emerg("AICPM DEBUG48: firmware inaccessible\n");
//         pr_emerg("AICPM DEBUG48: reprogramming PCIe translation windows\n");
//     
//         /*
//          * Deep S3 appears to lose the AIC device-side PCIe translation
//          * table. Restore the same five mappings programmed during cold
//          * initialization.
//          */
//         aicwf_pcie_cfg(pcidev);
//     
//         probe_after_cfg = readl(pcidev->emb_mbox + 0x20c);
//     
//         pr_emerg("AICPM DEBUG48: probe after pcie_cfg=%08x\n",
//                  probe_after_cfg);
//     
//         pr_emerg("AICPM DEBUG48: starting firmware reload\n");
//     
//         ret = aicwf_resume_access();
//     
//         pr_emerg("AICPM DEBUG48: firmware reload returned %d\n", ret);
//     
//         if (ret)
//             return ret;
//     
//         pr_emerg("AICPM DEBUG48: resume exit -- FW RELOADED\n");
//         return 0;
//     }
// 
//     /*
//      * Firmware survived the suspend cycle.
//      * Do not overwrite/reset a running firmware image.
//      */
//     rwnx_hw->pci_suspending = 0;
// 
//     pr_emerg("AICPM DEBUG47: resume exit -- FW STILL ALIVE\n");
// 
//     return 0;
// }

// Progressively step 12
static int aicwf_pcie_resume_early(struct device *dev)
{
    struct pci_dev *pdev = to_pci_dev(dev);
    int ret;

    pr_emerg("AICPM DEBUG55: resume_early ENTER\n");
    pr_emerg("AICPM DEBUG55: before pci_set_power_state D0\n");

    ret = pci_set_power_state(pdev, PCI_D0);

    pr_emerg("AICPM DEBUG55: after pci_set_power_state D0 ret=%d\n", ret);
    if (ret)
        return ret;

    pr_emerg("AICPM DEBUG55: before pci_enable_device\n");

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
    struct rwnx_hw *rwnx_hw = pcidev->rwnx_hw;
    struct rwnx_cmd *cur = NULL;
    struct rwnx_cmd *nxt = NULL;
    struct rwnx_vif *rwnx_vif;
    struct rwnx_vif *rwnx_vif_param = NULL;
    u32 val;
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
    mutex_lock(&aicwf_debug85_lock);
    pcidev->debug85_fw_ready = true;
    mutex_unlock(&aicwf_debug85_lock);
    return 0;
    /* Don't reach aicwf_sw_resume() in Debug79 */

    pr_emerg("AICPM DEBUG77: before aicwf_sw_resume\n");
    ret = aicwf_sw_resume();
    pr_emerg("AICPM DEBUG77: after aicwf_sw_resume ret=%d\n", ret);
    if (ret)
        return ret;

    pr_emerg("AICPM DEBUG77: before command-manager recovery\n");
    spin_lock_bh(&rwnx_hw->cmd_mgr->lock);
    list_for_each_entry_safe(cur, nxt, &rwnx_hw->cmd_mgr->cmds, list) {
        list_del(&cur->list);
        rwnx_hw->cmd_mgr->queue_sz--;
        if (!(cur->flags & RWNX_CMD_FLAG_NONBLOCK))
            complete(&cur->complete);
    }
    if (rwnx_hw->pcidev->cmd_mgr.state == RWNX_CMD_MGR_STATE_CRASHED)
        rwnx_hw->pcidev->cmd_mgr.state = RWNX_CMD_MGR_STATE_INITED;
    spin_unlock_bh(&rwnx_hw->cmd_mgr->lock);
    pr_emerg("AICPM DEBUG77: after command-manager recovery\n");


    pr_emerg("AICPM DEBUG77: before VIF reconstruction\n");
    list_for_each_entry(rwnx_vif, &rwnx_hw->vifs, list) {
        if (rwnx_vif->up) {
            rwnx_vif_param = rwnx_vif;
            spin_lock_bh(&rwnx_hw->cb_lock);
            rwnx_vif->vif_index = 0;
            rwnx_hw->vif_table[0] = rwnx_vif;
            spin_unlock_bh(&rwnx_hw->cb_lock);
        }
    }
    pr_emerg("AICPM DEBUG77: after VIF reconstruction vif=%px\n",
             rwnx_vif_param);

    pr_emerg("AICPM DEBUG77: before rwnx_send_resume_restore\n");
#ifdef USE_5G
    ret = rwnx_send_resume_restore(rwnx_hw, 1, 0, CO_BIT(5), 0,
                                   rwnx_vif_param);
#else
    ret = rwnx_send_resume_restore(rwnx_hw, 1, feature.hwinfo < 0,
                                   feature.hwinfo, 0, rwnx_vif_param);
#endif
    pr_emerg("AICPM DEBUG77: after rwnx_send_resume_restore ret=%d\n", ret);
    if (ret)
        return ret;

    pr_emerg("AICPM DEBUG77: before mdelay(200)\n");
    mdelay(200);
    pr_emerg("AICPM DEBUG77: after mdelay(200)\n");

    pr_emerg("AICPM DEBUG77: before clearing pci_suspending value=%d\n",
             rwnx_hw->pci_suspending);
    rwnx_hw->pci_suspending = 0;
    pr_emerg("AICPM DEBUG77: after clearing pci_suspending value=%d\n",
             rwnx_hw->pci_suspending);
    pr_emerg("AICPM DEBUG77: before MBOX+0x20c MMIO read\n");
    val = readl(pcidev->emb_mbox + 0x20c);
    pr_emerg("AICPM DEBUG77: after MBOX+0x20c MMIO read val=%08x\n", val);

    pr_emerg("AICPM DEBUG77: resume EXIT\n");

    return 0;
}

static int aicwf_pcie_suspend_late(struct device *dev)
{
    pr_emerg("AICPM DEBUG52: suspend_late\n");
    return 0;
}

static const struct dev_pm_ops aicwf_pcie_pm_ops = {
    .prepare      = aicwf_pcie_pm_prepare,
    .complete     = aicwf_pcie_pm_complete,
    .suspend      = aicwf_pcie_pm_suspend,
    .suspend_late = aicwf_pcie_suspend_late,
    .resume_early = aicwf_pcie_resume_early,
    .resume       = aicwf_pcie_pm_resume,
};

// static int aicwf_pcie_resume(struct pci_dev *pdev)
// {
// 	struct rwnx_hw *rwnx_hw = g_rwnx_plat->pcidev->rwnx_hw;
// 	bool fw_started;
// 	int ret = 0;
// 
// 	pr_emerg("AICPM R01 ENTER txdata_cnt=%d\n",
// 		 atomic_read(&rwnx_hw->txdata_cnt));
// 
// 	pr_emerg("AICPM R02 before pci_set_power_state D0\n");
// 	ret = pci_set_power_state(pdev, PCI_D0);
// 	pr_emerg("AICPM R03 after pci_set_power_state ret=%d\n", ret);
// 
// 	if (ret) {
// 		printk("failed on pci_set_power_state %d\n", ret);
// 		return ret;
// 	}
// 
// 	pr_emerg("AICPM R04 before pci_enable_device\n");
// 	ret = pci_enable_device(pdev);
// 	pr_emerg("AICPM R05 after pci_enable_device ret=%d\n", ret);
// 
// 	if (ret) {
// 		printk("failed on pci_enable_device %d\n", ret);
// 		return ret;
// 	}
// 
// 	pr_emerg("AICPM R06 before pci_restore_state\n");
// 
// #if (LINUX_VERSION_CODE > KERNEL_VERSION(2, 6, 37))
// 	pci_restore_state(pdev);
// #else
// 	ret = pci_restore_state(pdev);
// 	if (ret) {
// 		printk("failed on pci_restore_state %d\n", ret);
// 		return ret;
// 	}
// #endif
// 
// 	pr_emerg("AICPM R07 after pci_restore_state\n");
// 
// 	pr_emerg("AICPM R08 before pci_set_master\n");
// 	pci_set_master(pdev);
// 	pr_emerg("AICPM R09 after pci_set_master\n");
// 
// 	pr_emerg("AICPM R10 before fw_started BAR read\n");
// 
// 	fw_started =
// 		*(volatile u32 *)
// 		(g_rwnx_plat->pcidev->pci_bar0_vaddr + 0x120000)
// 		== 0x1a2000;
// 
// 	pr_emerg("AICPM R11 after fw_started BAR read fw_started=%d\n",
// 		 fw_started);
// 
// 	if (!fw_started) {
// 		pr_emerg("AICPM R12 before aicwf_resume_access\n");
// 
// 		ret = aicwf_resume_access();
// 
// 		pr_emerg("AICPM R13 after aicwf_resume_access ret=%d\n", ret);
// 
// 		if (ret) {
// 			printk("resume access fail %d\n", ret);
// 			return ret;
// 		}
// 
// 		pr_emerg("AICPM R14 reload path completed\n");
// 	} else {
// 		pr_emerg("AICPM R15 firmware already started, skip reload\n");
// 
// 		printk("resume skip reload\n");
// 
// 		pr_emerg("AICPM R16 before clear pci_suspending\n");
// 
// 		g_rwnx_plat->pcidev->rwnx_hw->pci_suspending = 0;
// 
// 		pr_emerg("AICPM R17 after clear pci_suspending\n");
// 
// #ifdef CONFIG_TEMP_CONTROL
// 		pr_emerg("AICPM R18 before mod_timer\n");
// 		mod_timer(&g_rwnx_plat->pcidev->tp_ctrl_timer,
// 			  jiffies + msecs_to_jiffies(TEMP_GET_INTERVAL));
// 		pr_emerg("AICPM R19 after mod_timer\n");
// #endif
// 
// 		pr_emerg("AICPM R20 EXIT skip-reload ret=%d\n", ret);
// 		return ret;
// 	}
// 
// 	pr_emerg("AICPM R21 EXIT reload ret=%d\n", ret);
// 
// 	printk("%s end\n", __func__);
// 
// 	return ret;
// }

static struct pci_driver aicwf_pci_driver = {
	.name 	   = KBUILD_MODNAME,
	.id_table  = aic8820_pci_ids,
	.probe 	   = aicwf_pcie_probe,
	.remove    = aicwf_pcie_remove,
  
  .driver = {
    .pm = &aicwf_pcie_pm_ops,
  },

	// .suspend   = aicwf_pcie_suspend,
	// .resume    = aicwf_pcie_resume,
};

int aicwf_pcie_register_drv(void)
{
	return pci_register_driver(&aicwf_pci_driver);
}

void aicwf_pcie_unregister_drv(void)
{
	if (g_rwnx_plat && g_rwnx_plat->enabled){
#ifdef CONFIG_TEMP_CONTROL
		spin_lock_bh(&g_rwnx_plat->pcidev->tm_lock);
		g_rwnx_plat->pcidev->tm_start = 0;
		if (timer_pending(&g_rwnx_plat->pcidev->tp_ctrl_timer)) {
			AICWFDBG(LOGINFO, "%s del tp_ctrl_timer\n", __func__);
			del_timer_sync(&g_rwnx_plat->pcidev->tp_ctrl_timer);
		}
		spin_unlock_bh(&g_rwnx_plat->pcidev->tm_lock);
		cancel_work_sync(&g_rwnx_plat->pcidev->tp_ctrl_work);

		if (timer_pending(&g_rwnx_plat->pcidev->netif_timer)) {
			AICWFDBG(LOGINFO, "%s del netif_timer\n", __func__);
			del_timer_sync(&g_rwnx_plat->pcidev->netif_timer);
		}
		cancel_work_sync(&g_rwnx_plat->pcidev->netif_work);
#endif
		rwnx_platform_deinit(g_rwnx_plat->pcidev->rwnx_hw);
	}

	pci_unregister_driver(&aicwf_pci_driver);
}

void rwnx_data_dump(char* tag, void* data, unsigned long len){
        unsigned long i = 0;
        uint8_t* data_ = (uint8_t* )data;

        printk("%s %s len:(%lu)\r\n", __func__, tag, len);

        for (i = 0; i < len; i += 16){
        printk("%02X %02X %02X %02X %02X %02X %02X %02X  %02X %02X %02X %02X %02X %02X %02X %02X\r\n",
                data_[0 + i],
                data_[1 + i],
                data_[2 + i],
                data_[3 + i],
                data_[4 + i],
                data_[5 + i],
                data_[6 + i],
                data_[7 + i],
                data_[8 + i],
                data_[9 + i],
                data_[10 + i],
                data_[11 + i],
                data_[12 + i],
                data_[13 + i],
                data_[14 + i],
                data_[15 + i]);
                }

}

int pcie_rxbuf_rep_thread(void *data)
{
	struct aicwf_rx_priv *rx_priv = (struct aicwf_rx_priv *)data;
	struct aicwf_bus *bus_if = rx_priv->pciedev->bus_if;
	struct rwnx_hw *rwnx_hw = rx_priv->pciedev->rwnx_hw;

	//printk("rwnx_hw = %px \n",rwnx_hw);
	while (1) {
		if (kthread_should_stop()) {
			AICWFDBG(LOGERROR, "pcie busrx thread stop\n");
			break;
		}
		if (!wait_for_completion_interruptible(&bus_if->busrx_trgg)) {

			//bus_if = g_rwnx_plat->pcidev->bus_if;
			//rwnx_hw = g_rwnx_plat->pcidev->rwnx_hw;

			if (READ_ONCE(bus_if->state) == BUS_DOWN_ST)
				continue;

			printk("%s trigger \n",__func__);
			printk("trigger rwnx_hw = %px \n",rwnx_hw);
			for(;atomic_read(&rwnx_hw->rxbuf_cnt) < rwnx_hw->ipc_env->rxbuf_nb;){
                if (kthread_should_stop() ||
                    READ_ONCE(rx_priv->pciedev->debug90_stopping))
                    break;
				if(rwnx_ipc_rxbuf_alloc(rwnx_hw)){
					printk("pcie_rxbuf_rep_thread rxbuf alloc fail,now rxbuf_cnt = %d \n",atomic_read(&rwnx_hw->rxbuf_cnt));
					msleep(10);
					//break;
				}
			}
			printk("%s out \n",__func__);
		}
	}

	return 0;
}

static int aicwf_pcie_bus_start(struct device *dev)
{

	return 0;
}

static void aicwf_pcie_bus_stop(struct device *dev)
{

}

static int aicwf_pcie_bus_txdata(struct device *dev, struct sk_buff *skb)
{
	//printk("%s\n", __func__);
    struct aicwf_bus *bus_if = dev_get_drvdata(dev);

	aicwf_pcie_txdata_db(bus_if->bus_priv.pci);

	return 0;
}

static int aicwf_pcie_bus_txmsg(struct device *dev, u8 *msg, uint msglen)
{
    struct aicwf_bus *bus_if = dev_get_drvdata(dev);
    struct rwnx_hw *rwnx_hw = bus_if->bus_priv.pci->rwnx_hw;
    int ret;

    if (!rwnx_hw || READ_ONCE(bus_if->bus_priv.pci->debug90_stopping))
        return -ENODEV;
    if (round_up((size_t)msglen, 4) >
        sizeof(rwnx_hw->ipc_env->shared->msg_a2e_buf.msg))
        return -EMSGSIZE;
    ret = pcie_host_msg_push(rwnx_hw->ipc_env, msg, msglen);
    if (ret)
        return ret;
	aicwf_pcie_txmsg_db(bus_if->bus_priv.pci);

	//rwnx_data_dump("msg", msg, msglen);

	return 0;
}

static struct aicwf_bus_ops aicwf_pcie_bus_ops = {
    .start = aicwf_pcie_bus_start,
    .stop = aicwf_pcie_bus_stop,
    .txdata = aicwf_pcie_bus_txdata,
    .txmsg = aicwf_pcie_bus_txmsg,
};

void aicwf_pcie_bus_init(struct aic_pci_dev *pciedev)
{
	struct aicwf_bus *bus_if = pciedev->bus_if;
	int ret;
	struct aicwf_rx_priv* rx_priv = NULL;
    bus_if->dev = &pciedev->pci_dev->dev;
    bus_if->ops = &aicwf_pcie_bus_ops;
    bus_if->state = BUS_UP_ST;

    //struct aicwf_rx_priv* rx_priv;
    rx_priv = aicwf_rx_init(pciedev);
    if(!rx_priv) {
        txrx_err("rx init failed\n");
        //ret = -1;
        //goto out_free_bus;
    }
    pciedev->rx_priv = rx_priv;

#ifdef CONFIG_TEMP_CONTROL
#if LINUX_VERSION_CODE < KERNEL_VERSION(4, 14, 0)
	init_timer(&pciedev->tp_ctrl_timer);
	pciedev->tp_ctrl_timer.data = (ulong) pciedev;
	pciedev->tp_ctrl_timer.function = aicwf_temp_ctrl_timer;
	init_timer(&pciedev->netif_timer);
	pciedev->netif_timer.data = (ulong) pciedev;
	pciedev->netif_timer.function = aicwf_netif_timer;
#else
	timer_setup(&pciedev->tp_ctrl_timer, aicwf_temp_ctrl_timer, 0);
	timer_setup(&pciedev->netif_timer, aicwf_netif_timer, 0);
#endif
	INIT_WORK(&pciedev->tp_ctrl_work, aicwf_temp_ctrl_worker);
	INIT_WORK(&pciedev->netif_work, aicwf_netif_worker);
	mod_timer(&pciedev->tp_ctrl_timer, jiffies + msecs_to_jiffies(TEMP_GET_INTERVAL));
	spin_lock_init(&pciedev->tm_lock);
	pciedev->net_stop = false;;
	pciedev->on_off = true;
	pciedev->cur_temp = 0;
	pciedev->get_level = 0;
	pciedev->set_level = 0;
	pciedev->interval_t1 = TMR_INTERVAL_1;
	pciedev->interval_t2 = TMR_INTERVAL_2;
	pciedev->cur_stat = 0;
	pciedev->tp_thd_1 = TEMP_THD_1;
	pciedev->tp_thd_2 = TEMP_THD_2;
	pciedev->tm_start = 1;
#endif

	ret = aicwf_bus_init(0, &pciedev->pci_dev->dev);
	if(ret)
		printk("%s fail\n", __func__);
}

#endif
