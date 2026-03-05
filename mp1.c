// SPDX-License-Identifier: GPL-2.0-only
/*
 * This module emits "Hello, world" on printk when loaded.
 *
 * It is designed to be used for basic evaluation of the module loading
 * subsystem (for example when validating module signing/verification). It
 * lacks any extra dependencies, and will not normally be loaded by the
 * system unless explicitly requested by name.
 */


#include "asm-generic/param.h"
#include "linux/fs.h"
#include "linux/gfp.h"
#include "linux/kernel.h"
#include "linux/string.h"
#include "linux/types.h"
#include <linux/init.h>
#include <linux/module.h>
#include <linux/printk.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>
#include <linux/list.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/workqueue.h>
#include <linux/timer.h>
#include "mp1_given.h"


// !!!!!!!!!!!!! IMPORTANT !!!!!!!!!!!!!
// Please put your name and email here
MODULE_AUTHOR("Sulabh Patel <spate640@illinois.edu>");
MODULE_LICENSE("GPL");

static struct proc_dir_entry *mp1_status;
static struct proc_dir_entry *mp1_dir;
struct mp1_task {
	pid_t pid;
	unsigned long cpu_time;
	struct list_head list;
};
static LIST_HEAD(mp1_task_list);
static DEFINE_MUTEX(mp1_task_mutex);
static struct kmem_cache *mp1_task_cache;
static struct timer_list mp1_timer;
static struct work_struct mp1_work;

// Timer callback function called periodically every 5 seconds 
static void mp1_timer_callback(struct timer_list *tmp);

// Scheduled function from timer
// Iterates through kernel linked list and updates cpu time for each process and discards exitted processes in a mutex
// Discarded process nodes are freed from slab cache
static void mp1_work_func(struct work_struct *work);

// Called on read to /proc/mp1/status (ex. cat proc/mp1/status)
// Iterates through kernel linked list and fills buffer with specified format with PID and cpu time
// Builds output from list and copies a chunk to user using *ppos offset
// Sends buffer to user
// On error, pr_warn is called with reasoning and return -1
static ssize_t	mp1_read(struct file *file, char __user *ubuf, size_t count, loff_t *ppos);

// Called on write to /proc/mp1/status (ex. echo "123" > /proc/mp1/status)
// Uses slab allocator to create node for given PID and adds to list
// Attached to list in mutex
// On error, pr_warn is called for reasoning and return -1
static ssize_t	mp1_write(struct file *file, const char __user *ubuf, size_t count, loff_t *ppos);

static const struct proc_ops mp1_proc_ops = {
	.proc_read = mp1_read,
	.proc_write = mp1_write
};

static int __init test_module_init(void)
{
	// Create /proc/mp1/status
	mp1_dir = proc_mkdir("mp1", NULL);
	if (!mp1_dir) {
		pr_warn("mp1: proc_mkdir failed");
		return -1;
	}
	mp1_status = proc_create("status", 0666, mp1_dir, &mp1_proc_ops);
	if (!mp1_status) {
		proc_remove(mp1_dir);
		mp1_dir = NULL;
		pr_warn("mp1: proc_create failed");
		return -1;
	}

	// Kernel Linked List for process registration
	mp1_task_cache = kmem_cache_create("mp1_task_cache", sizeof(struct mp1_task), 0, SLAB_HWCACHE_ALIGN, NULL);
	if (!mp1_task_cache) {
		proc_remove(mp1_status);
		mp1_status = NULL;
		proc_remove(mp1_dir);
		mp1_dir = NULL;
		pr_warn("mp1: kmem_cache_create failed");
		return -1;
	}

	// Workqueue
	INIT_WORK(&mp1_work, mp1_work_func);

	// Timer Callback
	timer_setup(&mp1_timer, mp1_timer_callback, 0);
	mod_timer(&mp1_timer, jiffies + 5 * HZ);

	return 0;
}

static void __exit test_module_exit(void)
{
	// Prevent timer running on exit
	del_timer_sync(&mp1_timer);

	// Clean up Workqueue
	cancel_work_sync(&mp1_work);

	// Remove /proc/mp1/status
	if (mp1_status) {
		proc_remove(mp1_status);
		mp1_status = NULL;
	}
	if (mp1_dir) {
		proc_remove(mp1_dir);
		mp1_dir = NULL;
	}

	// Destroy linked list and cache
	mutex_lock(&mp1_task_mutex);
	while (!list_empty(&mp1_task_list)) {
		struct mp1_task *tmp = list_first_entry (&mp1_task_list, struct mp1_task, list);
		list_del(&tmp->list);
		kmem_cache_free(mp1_task_cache, tmp);
	}
	mutex_unlock(&mp1_task_mutex);

	if (mp1_task_cache) {
		kmem_cache_destroy(mp1_task_cache);
		mp1_task_cache = NULL;
	}
}

module_init(test_module_init);
module_exit(test_module_exit);

static void mp1_timer_callback(struct timer_list *tmp)
{
	(void)tmp;

	schedule_work(&mp1_work);
	mod_timer(&mp1_timer, jiffies + 5 * HZ);
}

static void mp1_work_func(struct work_struct *work)
{
	struct mp1_task *curr, *tmp;
	unsigned long cpu_time;

	(void)work;

	mutex_lock(&mp1_task_mutex);
	list_for_each_entry_safe(curr, tmp, &mp1_task_list, list) {
		if (get_cpu_use((int)curr->pid, &cpu_time) == 0)
			curr->cpu_time = cpu_time;
		else {
			list_del(&curr->list);
			kmem_cache_free(mp1_task_cache, curr);
		}
	}
	mutex_unlock(&mp1_task_mutex);
}

static ssize_t	mp1_read(struct file *file, char __user *ubuf, size_t count, loff_t *ppos)
{
	struct mp1_task *tmp;
	char *kbuf;
	size_t offs = 0;
	const size_t kbuf_size = 4096;
	size_t bytes_to_copy, remaining;

	(void)file;

	kbuf = kmalloc(kbuf_size, GFP_KERNEL);
	if (!kbuf) {
		pr_warn("mp1_read: kmalloc failed");
		return -1;
	}

	// Fill kbuf with PIDs to print
	mutex_lock(&mp1_task_mutex);
	list_for_each_entry(tmp, &mp1_task_list, list) {
		offs += scnprintf(kbuf + offs, kbuf_size - offs, "%d: %lu\n", tmp->pid, tmp->cpu_time);
		if (offs >= kbuf_size - 1)
			break;
	}
	mutex_unlock(&mp1_task_mutex);

	if ((size_t)*ppos >= offs) {
		kfree(kbuf);
		return 0;
	}

	// Sending user kbuf (formatted output)
	remaining = offs - (size_t)*ppos;
	bytes_to_copy = (remaining < count) ? remaining : count;
	if (copy_to_user(ubuf, kbuf + (size_t)*ppos, bytes_to_copy)) {
		kfree(kbuf);
		return -1;
	}

	kfree(kbuf);
	*ppos += (loff_t)bytes_to_copy;

	return (ssize_t)bytes_to_copy;

}

static ssize_t	mp1_write(struct file *file, const char __user *ubuf, size_t count, loff_t *ppos)
{
	char kbuf[64];
	size_t n = count;
	pid_t pid;
	struct mp1_task *node;

	if (n >= sizeof(kbuf))
		n = sizeof(kbuf) - 1;

	if (copy_from_user(kbuf, ubuf, n)) {
		pr_warn("mp1_write: copy_from_user failed");
		return -1;
	}
	kbuf[n] = '\0';

	// Convert given input to pid
	if (kstrtoint(strim(kbuf), 10, &pid)) {
		pr_warn("mp1_write: kstrtoint failed");
		return -1;
	}

	if (pid <= 0) {
		pr_warn("mp1_write: invalid pid");
		return -1;
	}

	// Register new process
	node = kmem_cache_alloc(mp1_task_cache, GFP_KERNEL);
	if (!node) {
		pr_warn("mp1_write: kmem_cache_alloc failed");
		return -1;
	}

	node->pid = pid;
	node->cpu_time = 0;
	INIT_LIST_HEAD(&node->list);

	mutex_lock(&mp1_task_mutex);
	list_add_tail(&node->list, &mp1_task_list);
	mutex_unlock(&mp1_task_mutex);

	return count;
}
