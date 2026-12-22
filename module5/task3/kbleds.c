#include <linux/atomic.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/jiffies.h>
#include <linux/tty.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <linux/console_struct.h>
#include <linux/vt_kern.h>
#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/printk.h>
#include <linux/sysfs.h>
#include <linux/timer.h>
#include <linux/workqueue.h>

#define BLINK_DELAY (HZ / 2)
#define DEFAULT_LED_MASK 0x07
#define MAX_LED_MASK 0x07
#define RESTORE_LEDS 0xFF

static struct timer_list blink_timer;
static struct work_struct blink_work;
static struct tty_driver *kbleds_driver;
static struct tty_struct *kbleds_tty;
static struct kobject *kbleds_kobject;

static atomic_t led_mask = ATOMIC_INIT(DEFAULT_LED_MASK);
static atomic_t led_state = ATOMIC_INIT(0);

static int kbleds_set_leds(unsigned long value)
{
    return kbleds_driver->ops->ioctl(kbleds_tty, KDSETLED, value);
}

static void kbleds_work_func(struct work_struct *work)
{
    int error;

    error = kbleds_set_leds(atomic_read(&led_state));
    if (error)
        pr_err_ratelimited("kbleds: ioctl failed with error %d\n", error);
}

static void kbleds_timer_func(struct timer_list *timer)
{
    int current_mask;

    current_mask = atomic_read(&led_mask);

    if (atomic_read(&led_state) == current_mask)
        atomic_set(&led_state, RESTORE_LEDS);
    else
        atomic_set(&led_state, current_mask);

    schedule_work(&blink_work);

    mod_timer(&blink_timer, jiffies + BLINK_DELAY);
}

static ssize_t led_mask_show(struct kobject *kobj,
                             struct kobj_attribute *attr, char *buf)
{
    return sysfs_emit(buf, "%d\n", atomic_read(&led_mask));
}

static ssize_t led_mask_store(struct kobject *kobj,
                              struct kobj_attribute *attr,
                              const char *buf, size_t count)
{
    unsigned int value;
    int error;

    error = kstrtouint(buf, 10, &value);
    if (error)
        return error;

    if (value > MAX_LED_MASK)
        return -EINVAL;

    atomic_set(&led_mask, value);

    pr_info("kbleds: LED mask changed to %u\n", value);

    return count;
}

static struct kobj_attribute led_mask_attribute =
    __ATTR(led_mask, 0644, led_mask_show, led_mask_store);

static int __init kbleds_init(void)
{
    int error;

    if (fg_console < 0 || fg_console >= MAX_NR_CONSOLES)
        return -ENODEV;

    if (!vc_cons[fg_console].d)
        return -ENODEV;

    kbleds_tty = vc_cons[fg_console].d->port.tty;
    if (!kbleds_tty)
        return -ENODEV;

    kbleds_driver = kbleds_tty->driver;
    if (!kbleds_driver || !kbleds_driver->ops ||
        !kbleds_driver->ops->ioctl)
        return -ENODEV;

    kbleds_kobject = kobject_create_and_add("kbleds", kernel_kobj);
    if (!kbleds_kobject)
        return -ENOMEM;

    error = sysfs_create_file(kbleds_kobject, &led_mask_attribute.attr);
    if (error) {
        pr_err("kbleds: failed to create sysfs file\n");
        kobject_put(kbleds_kobject);
        return error;
    }

    INIT_WORK(&blink_work, kbleds_work_func);

    timer_setup(&blink_timer, kbleds_timer_func, 0);
    mod_timer(&blink_timer, jiffies + BLINK_DELAY);

    pr_info("kbleds: module loaded, LED mask is %d\n",
            atomic_read(&led_mask));

    return 0;
}

static void __exit kbleds_exit(void)
{
    del_timer_sync(&blink_timer);
    cancel_work_sync(&blink_work);

    kobject_put(kbleds_kobject);

    kbleds_set_leds(RESTORE_LEDS);

    pr_info("kbleds: module unloaded\n");
}

module_init(kbleds_init);
module_exit(kbleds_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("gozdok");
MODULE_DESCRIPTION("Keyboard LED blinking controlled through sysfs");
MODULE_VERSION("1.0");
