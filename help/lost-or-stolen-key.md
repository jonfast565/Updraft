# A lost or stolen key

What to do depends on what is gone. If you aren't sure, treat it as stolen.

## Do it

If somebody's approval key is lost or stolen:

1. In Updraft Fleet, open **Accounts** and choose **Approvals**.
2. Choose that person, and press **Revoke…** You need the root key.
3. Make a new key for them, as for [a new person](help:approval-key). The old name is never used again.

Machines take the new list with their next check. The Overview names those that don't have it yet.

## Questions

### A laptop with a console is gone

Revoke the key of whoever used it, change their password, and end their sessions under **Accounts**.

### The server was broken into

It can't make machines run anything of its own. Revoke the server's account in the same way, then set up a new server with new keys.

### A machine was stolen

Open **Machines**, choose **Joining** and the machine, and press **Shut out…** Change the passwords that were in its scripts.

### The root key is lost

Machines go on working, and those who may approve still can, until their certificates end. Nobody new can be added. Set up the machines with a new root before then.

### The root key was stolen

Whoever has it decides everything. Set up every machine again with a new root.

## See also

- [Your approval key](help:approval-key)
- [Accounts and roles](help:accounts-and-roles)
