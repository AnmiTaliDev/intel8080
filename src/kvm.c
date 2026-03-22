#include "kvm.h"

#include <linux/kvm.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdio.h>

struct KVMachine {
    int   kvm_fd;
    int   vm_fd;
    void *guest_mem;
    bool  hw_backed;
};

static KVMachine *kvm_open_hw(void)
{
    KVMachine *kvm = calloc(1, sizeof(*kvm));
    if (!kvm)
        return NULL;

    kvm->kvm_fd = open("/dev/kvm", O_RDWR | O_CLOEXEC);
    if (kvm->kvm_fd < 0)
        goto err_free;

    int api_ver = ioctl(kvm->kvm_fd, KVM_GET_API_VERSION, 0);
    if (api_ver != KVM_API_VERSION) {
        fprintf(stderr, "kvm: unexpected API version %d\n", api_ver);
        goto err_kvm;
    }

    kvm->vm_fd = ioctl(kvm->kvm_fd, KVM_CREATE_VM, 0);
    if (kvm->vm_fd < 0)
        goto err_kvm;

    kvm->guest_mem = mmap(NULL, I8080_MEM_SIZE,
                          PROT_READ | PROT_WRITE,
                          MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (kvm->guest_mem == MAP_FAILED)
        goto err_vm;

    struct kvm_userspace_memory_region region = {
        .slot            = 0,
        .flags           = 0,
        .guest_phys_addr = 0,
        .memory_size     = I8080_MEM_SIZE,
        .userspace_addr  = (uintptr_t)kvm->guest_mem,
    };

    if (ioctl(kvm->vm_fd, KVM_SET_USER_MEMORY_REGION, &region) < 0)
        goto err_mem;

    kvm->hw_backed = true;
    return kvm;

err_mem:
    munmap(kvm->guest_mem, I8080_MEM_SIZE);
err_vm:
    close(kvm->vm_fd);
err_kvm:
    close(kvm->kvm_fd);
err_free:
    free(kvm);
    return NULL;
}

static KVMachine *kvm_open_fallback(void)
{
    KVMachine *kvm = calloc(1, sizeof(*kvm));
    if (!kvm)
        return NULL;

    kvm->guest_mem = mmap(NULL, I8080_MEM_SIZE,
                          PROT_READ | PROT_WRITE,
                          MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (kvm->guest_mem == MAP_FAILED) {
        free(kvm);
        return NULL;
    }

    kvm->kvm_fd  = -1;
    kvm->vm_fd   = -1;
    kvm->hw_backed = false;
    return kvm;
}

KVMachine *kvm_open(void)
{
    KVMachine *kvm = kvm_open_hw();
    if (kvm)
        return kvm;

    fprintf(stderr, "kvm: hardware acceleration unavailable (%s), using mmap fallback\n",
            strerror(errno));
    return kvm_open_fallback();
}

void kvm_close(KVMachine *kvm)
{
    if (!kvm)
        return;

    munmap(kvm->guest_mem, I8080_MEM_SIZE);

    if (kvm->vm_fd >= 0)
        close(kvm->vm_fd);
    if (kvm->kvm_fd >= 0)
        close(kvm->kvm_fd);

    free(kvm);
}

void *kvm_guest_mem(const KVMachine *kvm)
{
    return kvm->guest_mem;
}

bool kvm_is_hardware_backed(const KVMachine *kvm)
{
    return kvm->hw_backed;
}
