#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define I8080_MEM_SIZE (64u * 1024u)

typedef struct KVMachine KVMachine;

KVMachine *kvm_open(void);
void       kvm_close(KVMachine *kvm);
void      *kvm_guest_mem(const KVMachine *kvm);
bool       kvm_is_hardware_backed(const KVMachine *kvm);
