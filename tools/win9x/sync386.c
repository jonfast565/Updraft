/* What the compiler calls for an atomic change where the processor has no instruction for it: the 386 knows only xchg. All of them
   take the same lock, and nothing else changes these variables. Part of the cross-compiler's own library (build-toolchain.sh). */
static volatile int lock;

static int taken(void)
{
    int one = 1;
    __asm__ volatile("xchgl %0, %1" : "+r"(one), "+m"(lock) : : "memory");

    return one;
}

static void enter(void)
{
    while (taken())
    {
    }
}

static void leave(void)
{
    __asm__ volatile("" : : : "memory");

    lock = 0;
}

int compareAndSwap(volatile int* at, int expected, int value) __asm__("___sync_val_compare_and_swap_4");

int compareAndSwap(volatile int* at, int expected, int value)
{
    enter();

    const int before = *at;

    if (before == expected)
    {
        *at = value;
    }

    leave();
    return before;
}

int fetchAndAdd(volatile int* at, int by) __asm__("___sync_fetch_and_add_4");

int fetchAndAdd(volatile int* at, int by)
{
    enter();

    const int before = *at;
    *at = before + by;

    leave();
    return before;
}
