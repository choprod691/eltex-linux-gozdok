#include <linux/atomic.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/uaccess.h>

#define DEVICE_NAME "gozdok_chardev"
#define DEVICE_MINOR 0
#define BUFFER_SIZE 256
#define DEFAULT_MESSAGE "Hello from kernel chardev!\n"

enum {
    CDEV_NOT_USED = 0,
    CDEV_EXCLUSIVE_OPEN = 1,
};

static int major_number;
static struct class *chardev_class;
static struct device *chardev_device;

static char device_msg[BUFFER_SIZE] = DEFAULT_MESSAGE;
static size_t device_msg_len = sizeof(DEFAULT_MESSAGE) - 1;
static DEFINE_MUTEX(device_msg_lock);

static atomic_t already_open = ATOMIC_INIT(CDEV_NOT_USED);

static int device_open(struct inode *inode, struct file *file)
{
    if (atomic_cmpxchg(&already_open, CDEV_NOT_USED,
                       CDEV_EXCLUSIVE_OPEN))
        return -EBUSY;

    return 0;
}

static int device_release(struct inode *inode, struct file *file)
{
    atomic_set(&already_open, CDEV_NOT_USED);

    return 0;
}

static ssize_t device_read(struct file *file, char __user *user_buffer,
                           size_t count, loff_t *ppos)
{
    ssize_t read_result;
    int lock_result;

    lock_result = mutex_lock_interruptible(&device_msg_lock);
    if (lock_result)
        return lock_result;

    read_result = simple_read_from_buffer(user_buffer, count, ppos,
                                          device_msg, device_msg_len);

    mutex_unlock(&device_msg_lock);

    return read_result;
}

static ssize_t device_write(struct file *file,
                            const char __user *user_buffer,
                            size_t count, loff_t *ppos)
{
    char *new_msg;
    int lock_result;

    if (count == 0)
        return 0;

    if (count > BUFFER_SIZE - 1)
        return -E2BIG;

    new_msg = memdup_user_nul(user_buffer, count);
    if (IS_ERR(new_msg))
        return PTR_ERR(new_msg);

    lock_result = mutex_lock_interruptible(&device_msg_lock);
    if (lock_result) {
        kfree(new_msg);
        return lock_result;
    }

    memcpy(device_msg, new_msg, count + 1);
    device_msg_len = count;

    mutex_unlock(&device_msg_lock);
    kfree(new_msg);

    pr_info("gozdok_chardev: stored %zu bytes\n", count);

    return count;
}

static struct file_operations chardev_fops = {
    .owner = THIS_MODULE,
    .read = device_read,
    .write = device_write,
    .open = device_open,
    .release = device_release,
    .llseek = default_llseek,
};

static int __init chardev_init(void)
{
    int error;

    major_number = register_chrdev(0, DEVICE_NAME, &chardev_fops);
    if (major_number < 0) {
        pr_err("gozdok_chardev: failed to register device: %d\n",
               major_number);
        return major_number;
    }

    chardev_class = class_create(THIS_MODULE, DEVICE_NAME);
    if (IS_ERR(chardev_class)) {
        error = PTR_ERR(chardev_class);
        pr_err("gozdok_chardev: failed to create class: %d\n", error);
        unregister_chrdev(major_number, DEVICE_NAME);
        return error;
    }

    chardev_device = device_create(chardev_class, NULL,
                                   MKDEV(major_number, DEVICE_MINOR),
                                   NULL, DEVICE_NAME);
    if (IS_ERR(chardev_device)) {
        error = PTR_ERR(chardev_device);
        pr_err("gozdok_chardev: failed to create device: %d\n", error);
        class_destroy(chardev_class);
        unregister_chrdev(major_number, DEVICE_NAME);
        return error;
    }

    pr_info("gozdok_chardev: registered with major number %d\n",
            major_number);
    pr_info("gozdok_chardev: device created at /dev/%s\n", DEVICE_NAME);

    return 0;
}

static void __exit chardev_exit(void)
{
    device_destroy(chardev_class, MKDEV(major_number, DEVICE_MINOR));
    class_destroy(chardev_class);
    unregister_chrdev(major_number, DEVICE_NAME);

    pr_info("gozdok_chardev: module unloaded\n");
}

module_init(chardev_init);
module_exit(chardev_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("gozdok");
MODULE_DESCRIPTION("Read/write character device for userspace exchange");
MODULE_VERSION("1.0");
