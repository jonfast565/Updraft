// A UEFI program that says a word and waits for ever: something for an empty VM to boot, since Apple's firmware
// powers a VM off when it finds nothing. For the opt-in tests of real VM hosts (UPDRAFT_VM_LOADER); not part of the
// build:
//   clang --target=aarch64-unknown-windows -ffreestanding -fshort-wchar -O1 -c vm_wait_loader.c -o wait.obj
//   lld-link /subsystem:efi_application /entry:efi_main /nodefaultlib /out:wait.efi wait.obj
// (x86_64-unknown-windows for an x86-64 host)

typedef unsigned long long U64;
typedef unsigned short Char16;

struct TextOut
{
    void* reset;
    U64 (*print)(struct TextOut*, const Char16*);
};

struct BootServices
{
    char header[24];
    void* functions[44];
};

struct SystemTable
{
    char header[24];
    void* vendor;
    U64 revision;
    void *inHandle, *in, *outHandle;
    struct TextOut* out;
    void *errHandle, *err, *runtime;
    struct BootServices* boot;
};

enum
{
    kStall = 28,
    kSetWatchdogTimer = 29
}; // places in the UEFI specification's table

U64 efi_main(void* image, struct SystemTable* system)
{
    (void)image;
    system->out->print(system->out, L"UPDRAFT-TEST-LOADER\r\n");
    ((U64 (*)(U64, U64, U64, void*))system->boot->functions[kSetWatchdogTimer])(0, 0, 0, 0);

    for (;;)
    {
        ((U64 (*)(U64))system->boot->functions[kStall])(1000000);
    }
}
