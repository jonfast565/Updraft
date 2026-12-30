# A lost or stolen key

What to do depends on what is gone. If you aren't sure, treat it as stolen.

## Do it

If somebody's approval key is lost or stolen:

1. In Updraft Fleet, open **Keys** and press **Lost or stolen**.
2. Choose **A person's key or computer** and then the person.
3. Press **Revoke…** You need the main key.
4. They make a new key, as [a new person](help:approval-key) does. The old name is never used again.

The page has the steps for the other cases, too.

Machines take the new list with their next check. The Overview names those that don't have it yet.

## Questions

### A laptop with a console is gone

Revoke the key of whoever used it, change their password, and end their sessions under **Accounts**.

### The server was broken into

It can't make machines run anything of its own. Choose **The fleet server's key** under **Lost or stolen** and press **Revoke…** If the server had automation, revoke that account, too. Then set the server up afresh, and go on with the steps there.

### A machine was stolen

Open **Machines**, choose **Joining** and the machine, and press **Shut out…** Change the passwords that were in its scripts.

### The main key is lost

Machines go on working, and those who may approve still can, until their certificates end. Nobody new can be added. Use the copy. Without one, set up a new fleet before then.

### The main key was stolen

Whoever has it decides everything. Set up a new fleet with a new main key, and join every machine again.

## See also

- [Keys](help:keys)
- [Your approval key](help:approval-key)
- [Accounts and roles](help:accounts-and-roles)
