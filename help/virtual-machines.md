# Virtual machines

A machine that runs VMware Fusion, UTM, Tart, VirtualBox, Hyper-V, libvirt or Proxmox VE can make, start and stop virtual machines for you.

## Do it

1. On that machine, switch on virtual machines in its [settings](help:machine-settings).
2. In Updraft Fleet, open **Machines**, choose the machine and then **Virtual machines**.
3. Tick one, and start it, shut it down or copy it. **Power off** and **Reset** are for one that hangs: what isn't saved in it is lost.
4. For a new one, press **Send…** and choose **Virtual machines**.

**New snapshot…** keeps how one is now. **Revert…** goes back to that, and what came after is lost.

## Questions

### It isn't on the list

The list has those that Updraft made there or took over.

### What about those I made myself?

Updraft can copy one that is shut down.

On Proxmox VE it can also take one over: press **Take over…** and choose it. The machine's owner has to allow that first. You can then start it, shut it down and take snapshots from here.

### One of them must never be deleted

Tick it and press **Make permanent**. Those you took over are permanent already. **Release** ends it.

### What are the build pools above the list?

Machines that are made for one build each and deleted afterwards. The line shows how many wait, work and were done, and why a pool stands still. The button beside it pauses the pool: builds that run go on, and no new machine is made.

A pool that stopped after three failures goes on when you press the same button. Look at the reason first.

## See also

- [Look after a machine](help:look-after-a-machine)
- [Add a machine](help:add-a-machine)
