#include <linux/err.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/proc_fs.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/uaccess.h>

#define PROC_NAME "gozdok_proc"
#define PROC_FILE_MODE 0644
#define PROC_BUFFER_SIZE 1024
#define PROC_DEFAULT_MESSAGE "Hello from kernel proc!\n"

static char proc_msg[PROC_BUFFER_SIZE] = PROC_DEFAULT_MESSAGE;
static size_t proc_msg_len = sizeof(PROC_DEFAULT_MESSAGE) - 1;
static struct proc_dir_entry *proc_entry;
static DEFINE_MUTEX(proc_msg_lock);

static ssize_t gozdok_proc_read(struct file *file, char __user *user_buffer,
                                size_t count, loff_t *ppos)
{
    ssize_t read_result;
    int lock_result;

    lock_result = mutex_lock_interruptible(&proc_msg_lock);
    if (lock_result)
        return lock_result;

    read_result = simple_read_from_buffer(user_buffer, count, ppos,
                                          proc_msg, proc_msg_len);

    mutex_unlock(&proc_msg_lock);

    return read_result;
}

static ssize_t gozdok_proc_write(struct file *file,
                                 const char __user *user_buffer,
                                 size_t count, loff_t *ppos)
{
    char *new_msg;
    int lock_result;

    if (count == 0)
        return 0;

    if (count > PROC_BUFFER_SIZE - 1)
        return -E2BIG;

    new_msg = memdup_user_nul(user_buffer, count);
    if (IS_ERR(new_msg))
        return PTR_ERR(new_msg);

    lock_result = mutex_lock_interruptible(&proc_msg_lock);
    if (lock_result) {
        kfree(new_msg);
        return lock_result;
    }

    memcpy(proc_msg, new_msg, count + 1);
    proc_msg_len = count;

    mutex_unlock(&proc_msg_lock);
    kfree(new_msg);

    return count;
}

static const struct proc_ops proc_fops = {
    .proc_read = gozdok_proc_read,
    .proc_write = gozdok_proc_write,
    .proc_lseek = default_llseek,
};

static int __init gozdok_proc_init(void)
{
    proc_entry = proc_create(PROC_NAME, PROC_FILE_MODE, NULL, &proc_fops);
    if (!proc_entry) {
        pr_err("gozdok_proc: failed to create /proc/%s\n", PROC_NAME);
        return -ENOMEM;
    }

    pr_info("gozdok_proc: /proc/%s created\n", PROC_NAME);

    return 0;
}

static void __exit gozdok_proc_exit(void)
{
    proc_remove(proc_entry);

    pr_info("gozdok_proc: /proc/%s removed\n", PROC_NAME);
}

module_init(gozdok_proc_init);
module_exit(gozdok_proc_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("gozdok");
MODULE_DESCRIPTION("Educational procfs read/write module");
MODULE_VERSION("1.0");
