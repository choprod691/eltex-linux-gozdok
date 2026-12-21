#include <linux/init.h>
#include <linux/module.h>
#include <linux/printk.h>

static int __init hello_gozdok_init(void)
{
    pr_info("hello_gozdok: Hello, kernel world!\n");

    return 0;
}

static void __exit hello_gozdok_exit(void)
{
    pr_info("hello_gozdok: Goodbye, kernel world!\n");
}

module_init(hello_gozdok_init);
module_exit(hello_gozdok_exit);

MODULE_LICENSE("GozdokEdu 1.0");
MODULE_AUTHOR("gozdok");
MODULE_DESCRIPTION("Educational Hello World kernel module for Linux 5.15");
MODULE_VERSION("1.0");
