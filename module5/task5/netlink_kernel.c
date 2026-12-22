/*
 * Educational Netlink module adapted for Linux 5.15.
 * Based on: https://stackoverflow.com/a/27782733
 * Original source license: CC BY-SA 3.0.
 */

#include <linux/errno.h>
#include <linux/gfp.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/netlink.h>
#include <linux/skbuff.h>
#include <linux/string.h>
#include <linux/types.h>
#include <net/net_namespace.h>
#include <net/sock.h>

#define NETLINK_GOZDOK 31
#define GOZDOK_MSG_TYPE NLMSG_MIN_TYPE
#define REPLY_MESSAGE "Hello from kernel"

static struct sock *nl_sk;

static void gozdok_nl_recv_msg(struct sk_buff *skb)
{
    struct nlmsghdr *request_nlh;
    struct nlmsghdr *reply_nlh;
    struct sk_buff *reply_skb;
    const size_t reply_len = sizeof(REPLY_MESSAGE);
    u32 sender_port_id;
    int payload_len;
    int result;

    request_nlh = nlmsg_hdr(skb);

    if (!nlmsg_ok(request_nlh, skb->len)) {
        pr_warn("gozdok_netlink: malformed message received\n");
        return;
    }

    if (request_nlh->nlmsg_type != GOZDOK_MSG_TYPE) {
        pr_warn("gozdok_netlink: unexpected message type %u\n",
                (unsigned int)request_nlh->nlmsg_type);
        return;
    }

    payload_len = nlmsg_len(request_nlh);
    sender_port_id = NETLINK_CB(skb).portid;

    pr_info("gozdok_netlink: received %d bytes from port ID %u: %.*s\n",
            payload_len, sender_port_id, payload_len,
            (char *)nlmsg_data(request_nlh));

    reply_skb = nlmsg_new(reply_len, GFP_KERNEL);
    if (!reply_skb) {
        pr_err("gozdok_netlink: failed to allocate reply skb\n");
        return;
    }

    reply_nlh = nlmsg_put(reply_skb, 0, 0, GOZDOK_MSG_TYPE,
                          reply_len, 0);
    if (!reply_nlh) {
        pr_err("gozdok_netlink: failed to create reply header\n");
        kfree_skb(reply_skb);
        return;
    }

    NETLINK_CB(reply_skb).dst_group = 0;

    memcpy(nlmsg_data(reply_nlh), REPLY_MESSAGE, reply_len);

    result = nlmsg_unicast(nl_sk, reply_skb, sender_port_id);
    if (result < 0)
        pr_err("gozdok_netlink: failed to send reply: %d\n", result);
    else
        pr_info("gozdok_netlink: reply sent to port ID %u\n",
                sender_port_id);
}

static int __init gozdok_netlink_init(void)
{
    struct netlink_kernel_cfg cfg = {
        .groups = 0,
        .input = gozdok_nl_recv_msg,
    };

    nl_sk = netlink_kernel_create(&init_net, NETLINK_GOZDOK, &cfg);
    if (!nl_sk) {
        pr_err("gozdok_netlink: failed to create kernel socket\n");
        return -ENOMEM;
    }

    pr_info("gozdok_netlink: module loaded\n");
    return 0;
}

static void __exit gozdok_netlink_exit(void)
{
    netlink_kernel_release(nl_sk);
    pr_info("gozdok_netlink: module unloaded\n");
}

module_init(gozdok_netlink_init);
module_exit(gozdok_netlink_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("gozdok");
MODULE_DESCRIPTION("Netlink kernel module for userspace exchange");
MODULE_VERSION("1.0");
