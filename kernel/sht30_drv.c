// sht30_drv.c —— D33：稳定性版，remove 里持锁注销并清指针
// D31 的 probe 里读一次打进 dmesg，这一版改成 read() 时现场测一次
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/i2c.h>
#include <linux/version.h>
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/mutex.h>

#define DRV_NAME "sht30"

#define SHT30_CMD_MSB  0x24	/* 单次测量，高重复性，不拉时钟 */
#define SHT30_CMD_LSB  0x00
#define SHT30_MEAS_MS  20	/* 手册最长 15ms */

/* probe 里存下来的设备指针，read() 拿它去发 I2C */
static struct i2c_client *sht30_client;

/* 保护"写命令 → 等待 → 读回"这一整段，两个进程同时读会互相打乱 */
static DEFINE_MUTEX(sht30_lock);

static const struct i2c_device_id sht30_id[] = {
	{ "sht30", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, sht30_id);

static const struct of_device_id sht30_of_match[] = {
	{ .compatible = "sensirion,sht30" },
	{ }
};
MODULE_DEVICE_TABLE(of, sht30_of_match);

/* 每两个数据字节跟一个 CRC8：多项式 0x31，初值 0xFF，不做最终异或 */
static u8 sht30_crc8(const u8 *data, int len)
{
	u8 crc = 0xFF;
	int i, b;

	for (i = 0; i < len; i++) {
		crc ^= data[i];
		for (b = 0; b < 8; b++)
			crc = (crc & 0x80) ? (u8)((crc << 1) ^ 0x31)
					   : (u8)(crc << 1);
	}
	return crc;
}

static int sht30_xfer(struct i2c_client *client, u8 *buf)
{
	struct i2c_msg msg;
	u8 cmd[2] = { SHT30_CMD_MSB, SHT30_CMD_LSB };
	int ret;

	/* 第一条消息：把 0x24 0x00 写下去 */
	msg.addr  = client->addr;
	msg.flags = 0;
	msg.len   = sizeof(cmd);
	msg.buf   = cmd;
	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret != 1)
		return ret < 0 ? ret : -EIO;

	/* SHT30 从收命令到数据就绪最长 15ms */
	msleep(SHT30_MEAS_MS);

	/* 第二条消息：读回 6 字节 */
	msg.addr  = client->addr;
	msg.flags = I2C_M_RD;
	msg.len   = 6;
	msg.buf   = buf;
	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret != 1)
		return ret < 0 ? ret : -EIO;

	return 0;
}

static int sht30_xfer_smbus(struct i2c_client *client, u8 *buf)
{
	int ret, i;

	/* 线上顺序 [addr+W][0x24][0x00]，跟 SHT30 命令字一致 */
	ret = i2c_smbus_write_byte_data(client, SHT30_CMD_MSB, SHT30_CMD_LSB);
	if (ret < 0)
		return ret;
	msleep(SHT30_MEAS_MS);

	ret = i2c_smbus_read_i2c_block_data(client, 0x00, 6, buf);
	if (ret == 6)
		return 0;

	/* 块读也不通，最后一次机会：逐字节 */
	for (i = 0; i < 6; i++) {
		ret = i2c_smbus_read_byte(client);
		if (ret < 0)
			return ret;
		buf[i] = (u8)ret;
	}
	return 0;
}

/* 测一次，温度/湿度以"千分之一"为单位写进出参，失败返回负值 */
static int sht30_measure(int *t_milli, int *rh_milli)
{
	struct i2c_client *client = sht30_client;
	u8 buf[6] = {0};
	int ret;

	if (!client)
		return -ENODEV;

	if (i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		ret = sht30_xfer(client, buf);
	else
		ret = sht30_xfer_smbus(client, buf);

	if (ret < 0) {
		pr_err(DRV_NAME ": read failed ret=%d\n", ret);
		return ret;
	}

	pr_info(DRV_NAME ": raw bytes %02x %02x %02x %02x %02x %02x\n",
		buf[0], buf[1], buf[2], buf[3], buf[4], buf[5]);

	if (sht30_crc8(buf, 2) != buf[2] || sht30_crc8(buf + 3, 2) != buf[5]) {
		pr_err(DRV_NAME ": crc mismatch, expect %02x got %02x\n",
		       sht30_crc8(buf, 2), buf[2]);
		return -EIO;
	}

	/* 手册公式：T = -45 + 175*S/65535，RH = 100*S/65535 */
	*t_milli  = -45000 + 175000LL * ((buf[0] << 8) | buf[1]) / 65535;
	*rh_milli = 100000LL * ((buf[3] << 8) | buf[4]) / 65535;
	return 0;
}

static ssize_t sht30_dev_read(struct file *filp, char __user *ubuf,
			      size_t count, loff_t *ppos)
{
	char kbuf[64];
	int t_milli, rh_milli, at;
	int ret, len;

	/* 一行读完就 EOF，cat 不会再读第二次；也避免 ppos 为 0 时重复测 */
	if (*ppos != 0)
		return 0;

	if (mutex_lock_interruptible(&sht30_lock))
		return -ERESTARTSYS;

	ret = sht30_measure(&t_milli, &rh_milli);

	mutex_unlock(&sht30_lock);
	if (ret < 0)
		return ret;

	at = t_milli < 0 ? -t_milli : t_milli;
	len = snprintf(kbuf, sizeof(kbuf), "temp=%s%d.%03dC rh=%d.%03d%%\n",
		       t_milli < 0 ? "-" : "", at / 1000, at % 1000,
		       rh_milli / 1000, rh_milli % 1000);

	return simple_read_from_buffer(ubuf, count, ppos, kbuf, len);
}

static const struct file_operations sht30_fops = {
	.owner = THIS_MODULE,
	.read  = sht30_dev_read,
};

static struct miscdevice sht30_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name  = "sht30",
	.fops  = &sht30_fops,
	.mode  = 0444,		/* 只读，普通用户也能 cat */
};

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0)
static int sht30_probe(struct i2c_client *client)
#else
static int sht30_probe(struct i2c_client *client, const struct i2c_device_id *id)
#endif
{
	int ret;

	pr_info(DRV_NAME ": probe addr=0x%02x adapter=%s\n",
		client->addr, client->adapter->name);
	pr_info(DRV_NAME ": functionality 0x%08x\n",
		i2c_get_functionality(client->adapter));

	sht30_client = client;

	ret = misc_register(&sht30_misc);
	if (ret) {
		pr_err(DRV_NAME ": misc_register failed %d\n", ret);
		sht30_client = NULL;
		return ret;
	}

	pr_info(DRV_NAME ": /dev/sht30 registered, read on demand\n");
	return 0;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 1, 0)
static void sht30_remove(struct i2c_client *client)
#else
static int sht30_remove(struct i2c_client *client)
#endif
{
	mutex_lock(&sht30_lock);
	misc_deregister(&sht30_misc);
	sht30_client = NULL;
	mutex_unlock(&sht30_lock);
	pr_info(DRV_NAME ": remove called\n");
#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 1, 0)
	return 0;
#endif
}

static struct i2c_driver sht30_driver = {
	.driver = {
		.name		= DRV_NAME,
		.of_match_table	= sht30_of_match,
	},
	.probe		= sht30_probe,
	.remove		= sht30_remove,
	.id_table	= sht30_id,
};

module_i2c_driver(sht30_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("lihua");
MODULE_DESCRIPTION("SHT30 over CP2112, D32 misc device");
