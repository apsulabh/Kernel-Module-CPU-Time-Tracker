# UIUC CS 423 MP1

Your Name: Sulabh Patel

Your NetID: spate640

## User Interaction
- This module creates `/proc/mp1/status` with read/write permissions on inititalization (`insmod mp1.ko`)
- To register a process to the module, user space writes a PID to the proc file (ex: `echo "123" > /proc/mp1/status`)
- Reading from `/proc/mp1/status` outputs one line per registered PID in the format `PID: CPU_TIME` (ex: `cat /proc/mp1/status`)

## Internal Implementations
- Registered processes are stored in a kernel linked list (`linux/list.h`) where each node holds the members `pid`, `cpu_time`, and a `list_head`
- Memory allocation of list nodes are handled by a slab allocator (`kmem_cache_create`, `kmem_cache_alloc`, `kmem_cache_free`)
- A mutex lock is applied to the list during read/write for list traversal and appending nodes and during periodic updates from the Timer and Workqueue

## Two Halves Concept (Timer and Workqueue)
- A 5-second kernel timer is set periodically
- On timer expiration (top half), the callback schedules work using the workqueue (`schedule_work`) and then resets the timer for another 5 seconds
- The work function (bottom half) iterates once over the list, updates each node’s user CPU time using `get_cpu_use`, and removes nodes for processes that are finished 
    - Work function runs in process context, as opposed to interrupt context from the timer, so a mutex is required when iterating through the list

## Cleanup
- On unload (`rmmod mp1.ko`), the timer is stopped (`del_timer_sync`), work queued up is canceled (`cancel_work_sync`), the created proc file and folder are removed, list nodes are freed, and the slab cache are destroyed, all in that order