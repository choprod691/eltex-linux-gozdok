/*
 * Userspace client for the gozdok_netlink educational module.
 * Based on: https://stackoverflow.com/a/27782733
 * Original source license: CC BY-SA 3.0.
 */

#include <linux/netlink.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define NETLINK_GOZDOK 31
#define GOZDOK_MSG_TYPE NLMSG_MIN_TYPE
#define MAX_PAYLOAD 1024
#define REQUEST_MESSAGE "Hello from userspace"

int main(void)
{
    struct sockaddr_nl src_addr = {0};
    struct sockaddr_nl dest_addr = {0};
    struct nlmsghdr *nlh;
    struct iovec iov = {0};
    struct msghdr msg = {0};
    const size_t request_len = strlen(REQUEST_MESSAGE) + 1;
    ssize_t sent_bytes;
    ssize_t received_bytes;
    int payload_len;
    int sock_fd;

    sock_fd = socket(AF_NETLINK, SOCK_RAW, NETLINK_GOZDOK);
    if (sock_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    src_addr.nl_family = AF_NETLINK;
    src_addr.nl_pid = getpid();
    src_addr.nl_groups = 0;

    if (bind(sock_fd, (struct sockaddr *)&src_addr,
             sizeof(src_addr)) < 0) {
        perror("bind");
        close(sock_fd);
        return EXIT_FAILURE;
    }

    dest_addr.nl_family = AF_NETLINK;
    dest_addr.nl_pid = 0;
    dest_addr.nl_groups = 0;

    nlh = malloc(NLMSG_SPACE(MAX_PAYLOAD));
    if (!nlh) {
        perror("malloc");
        close(sock_fd);
        return EXIT_FAILURE;
    }

    memset(nlh, 0, NLMSG_SPACE(MAX_PAYLOAD));

    nlh->nlmsg_len = NLMSG_LENGTH(request_len);
    nlh->nlmsg_type = GOZDOK_MSG_TYPE;
    nlh->nlmsg_flags = 0;
    nlh->nlmsg_pid = getpid();

    memcpy(NLMSG_DATA(nlh), REQUEST_MESSAGE, request_len);

    iov.iov_base = nlh;
    iov.iov_len = nlh->nlmsg_len;

    msg.msg_name = &dest_addr;
    msg.msg_namelen = sizeof(dest_addr);
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    printf("Sending message to kernel: %s\n", REQUEST_MESSAGE);

    sent_bytes = sendmsg(sock_fd, &msg, 0);
    if (sent_bytes < 0) {
        perror("sendmsg");
        free(nlh);
        close(sock_fd);
        return EXIT_FAILURE;
    }

    if ((size_t)sent_bytes != nlh->nlmsg_len) {
        fprintf(stderr, "sendmsg: incomplete message sent\n");
        free(nlh);
        close(sock_fd);
        return EXIT_FAILURE;
    }

    printf("Waiting for message from kernel\n");

    /* Перед приёмом разрешаем использовать весь выделенный буфер. */
    iov.iov_len = NLMSG_SPACE(MAX_PAYLOAD);

    received_bytes = recvmsg(sock_fd, &msg, 0);
    if (received_bytes < 0) {
        perror("recvmsg");
        free(nlh);
        close(sock_fd);
        return EXIT_FAILURE;
    }

    if (!NLMSG_OK(nlh, received_bytes)) {
        fprintf(stderr, "recvmsg: malformed Netlink message\n");
        free(nlh);
        close(sock_fd);
        return EXIT_FAILURE;
    }

    if (nlh->nlmsg_type != GOZDOK_MSG_TYPE) {
        fprintf(stderr, "recvmsg: unexpected message type %u\n",
                (unsigned int)nlh->nlmsg_type);
        free(nlh);
        close(sock_fd);
        return EXIT_FAILURE;
    }

    payload_len = NLMSG_PAYLOAD(nlh, 0);

    printf("Received message payload: %.*s\n",
           payload_len, (char *)NLMSG_DATA(nlh));

    free(nlh);
    close(sock_fd);

    return EXIT_SUCCESS;
}
