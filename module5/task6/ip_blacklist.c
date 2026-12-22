#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/gfp.h>
#include <linux/inet.h>
#include <linux/init.h>
#include <linux/ip.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/netfilter.h>
#include <linux/netfilter_ipv4.h>
#include <linux/proc_fs.h>
#include <linux/rculist.h>
#include <linux/rcupdate.h>
#include <linux/seq_file.h>
#include <linux/skbuff.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/uaccess.h>
#include <net/net_namespace.h>

#define PROC_NAME "gozdok_blacklist"
#define PROC_FILE_MODE 0644
#define COMMAND_BUFFER_SIZE 64

struct blacklist_entry {
    __be32 address;
    struct list_head list;
    struct rcu_head rcu;
};

static LIST_HEAD(blacklist_addresses);
static DEFINE_MUTEX(blacklist_lock);

static struct proc_dir_entry *blacklist_proc;

/*
 * Поиск используется только при удержании blacklist_lock.
 * Об этом напоминает суффикс _locked в имени функции.
 */
static struct blacklist_entry *blacklist_find_locked(__be32 address)
{
    struct blacklist_entry *entry;

    list_for_each_entry(entry, &blacklist_addresses, list) {
        if (entry->address == address)
            return entry;
    }

    return NULL;
}

static int blacklist_add(const char *address_text)
{
    struct blacklist_entry *new_entry;
    __be32 address;
    int result;

    if (!in4_pton(address_text, -1, (u8 *)&address, '\0', NULL))
        return -EINVAL;

    new_entry = kmalloc(sizeof(*new_entry), GFP_KERNEL);
    if (!new_entry)
        return -ENOMEM;

    new_entry->address = address;

    result = mutex_lock_interruptible(&blacklist_lock);
    if (result) {
        kfree(new_entry);
        return result;
    }

    if (blacklist_find_locked(address)) {
        result = -EEXIST;
    } else {
        list_add_tail_rcu(&new_entry->list, &blacklist_addresses);
        result = 0;
    }

    mutex_unlock(&blacklist_lock);

    if (result) {
        kfree(new_entry);
        return result;
    }

    pr_info("gozdok_blacklist: added %pI4\n", &address);
    return 0;
}

static int blacklist_remove(const char *address_text)
{
    struct blacklist_entry *entry;
    __be32 address;
    int result;

    if (!in4_pton(address_text, -1, (u8 *)&address, '\0', NULL))
        return -EINVAL;

    result = mutex_lock_interruptible(&blacklist_lock);
    if (result)
        return result;

    entry = blacklist_find_locked(address);
    if (!entry) {
        result = -ENOENT;
    } else {
        list_del_rcu(&entry->list);
        kfree_rcu(entry, rcu);
        result = 0;
    }

    mutex_unlock(&blacklist_lock);

    if (!result)
        pr_info("gozdok_blacklist: removed %pI4\n", &address);

    return result;
}

static void blacklist_clear(void)
{
    struct blacklist_entry *entry;
    struct blacklist_entry *tmp;

    mutex_lock(&blacklist_lock);

    list_for_each_entry_safe(entry, tmp, &blacklist_addresses, list) {
        list_del_rcu(&entry->list);
        kfree_rcu(entry, rcu);
    }

    mutex_unlock(&blacklist_lock);

    pr_info("gozdok_blacklist: blacklist cleared\n");
}

static int blacklist_show(struct seq_file *m, void *v)
{
    struct blacklist_entry *entry;
    int result;

    result = mutex_lock_interruptible(&blacklist_lock);
    if (result)
        return result;

    if (list_empty(&blacklist_addresses)) {
        seq_puts(m, "Blacklist is empty\n");
    } else {
        list_for_each_entry(entry, &blacklist_addresses, list)
            seq_printf(m, "%pI4\n", &entry->address);
    }

    mutex_unlock(&blacklist_lock);
    return 0;
}

static int blacklist_open(struct inode *inode, struct file *file)
{
    return single_open(file, blacklist_show, NULL);
}

static ssize_t blacklist_write(struct file *file,
                               const char __user *user_buffer,
                               size_t count, loff_t *ppos)
{
    char *command_buffer;
    char *command_line;
    char operation[8];
    char address_text[48];
    char extra[2];
    int fields;
    int result;

    if (count == 0)
        return 0;

    if (count >= COMMAND_BUFFER_SIZE)
        return -E2BIG;

    command_buffer = memdup_user_nul(user_buffer, count);
    if (IS_ERR(command_buffer))
        return PTR_ERR(command_buffer);

    command_line = strim(command_buffer);

    fields = sscanf(command_line, "%7s %47s %1s",
                    operation, address_text, extra);

    if (fields < 1) {
        result = -EINVAL;
    } else if (strcmp(operation, "add") == 0 && fields == 2) {
        result = blacklist_add(address_text);
    } else if (strcmp(operation, "del") == 0 && fields == 2) {
        result = blacklist_remove(address_text);
    } else if (strcmp(operation, "clear") == 0 && fields == 1) {
        blacklist_clear();
        result = 0;
    } else {
        result = -EINVAL;
    }

    kfree(command_buffer);

    if (result)
        return result;

    return count;
}

static const struct proc_ops blacklist_proc_ops = {
    .proc_open = blacklist_open,
    .proc_read = seq_read,
    .proc_write = blacklist_write,
    .proc_lseek = seq_lseek,
    .proc_release = single_release,
};

static unsigned int blacklist_hook(void *priv, struct sk_buff *skb,
                                   const struct nf_hook_state *state)
{
    struct blacklist_entry *entry;
    struct iphdr *ip_header;

    if (!skb)
        return NF_ACCEPT;

    ip_header = ip_hdr(skb);
    if (ip_header->version != 4)
        return NF_ACCEPT;

    rcu_read_lock();

    list_for_each_entry_rcu(entry, &blacklist_addresses, list) {
        if (entry->address == ip_header->daddr) {
            rcu_read_unlock();

            pr_info_ratelimited(
                "gozdok_blacklist: dropped outgoing packet to %pI4\n",
                &ip_header->daddr);

            return NF_DROP;
        }
    }

    rcu_read_unlock();
    return NF_ACCEPT;
}

static struct nf_hook_ops blacklist_hook_ops = {
    .hook = blacklist_hook,
    .pf = NFPROTO_IPV4,
    .hooknum = NF_INET_LOCAL_OUT,
    .priority = NF_IP_PRI_FILTER,
};

static int __init blacklist_init(void)
{
    int result;

    result = nf_register_net_hook(&init_net, &blacklist_hook_ops);
    if (result) {
        pr_err("gozdok_blacklist: failed to register hook: %d\n",
               result);
        return result;
    }

    blacklist_proc = proc_create(PROC_NAME, PROC_FILE_MODE,
                                 NULL, &blacklist_proc_ops);
    if (!blacklist_proc) {
        pr_err("gozdok_blacklist: failed to create proc entry\n");
        nf_unregister_net_hook(&init_net, &blacklist_hook_ops);
        return -ENOMEM;
    }

    pr_info("gozdok_blacklist: module loaded\n");
    return 0;
}

static void __exit blacklist_exit(void)
{
    proc_remove(blacklist_proc);
    nf_unregister_net_hook(&init_net, &blacklist_hook_ops);
    blacklist_clear();

    pr_info("gozdok_blacklist: module unloaded\n");
}

module_init(blacklist_init);
module_exit(blacklist_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("gozdok");
MODULE_DESCRIPTION("Outgoing IPv4 blacklist filter with procfs control");
MODULE_VERSION("1.0");
