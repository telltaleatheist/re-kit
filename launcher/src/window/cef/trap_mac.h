// Chromium ends a process it can't go on with by a trap. On a Mac whose crash reporter is stuck such a process never
// goes away, so in a test build the trap is caught first and becomes a plain exit (code 70).
#pragma once
#include <mach/mach.h>
#include <pthread.h>
#include <unistd.h>

#include <cstdio>

inline void exit_on_trap(const char* who) {
  static const char* name;
  static mach_port_t port;
  name = who;
  if (mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port) || mach_port_insert_right(mach_task_self(), port, port, MACH_MSG_TYPE_MAKE_SEND)) return;
  pthread_t thread;
  pthread_create(&thread, nullptr, [](void*) -> void* {
    struct { mach_msg_header_t head; char rest[2048]; } m;
    if (mach_msg(&m.head, MACH_RCV_MSG, 0, sizeof m, port, MACH_MSG_TIMEOUT_NONE, MACH_PORT_NULL) == KERN_SUCCESS) {
      std::fprintf(stderr, "%s: Chromium gave up (a trap)\n", name);
      _exit(70);
    }
    return nullptr;
  }, nullptr);
  pthread_detach(thread);
  task_set_exception_ports(mach_task_self(), EXC_MASK_BREAKPOINT | EXC_MASK_BAD_INSTRUCTION | EXC_MASK_BAD_ACCESS | EXC_MASK_SOFTWARE | EXC_MASK_ARITHMETIC,
                           port, EXCEPTION_DEFAULT | MACH_EXCEPTION_CODES, THREAD_STATE_NONE);
}
